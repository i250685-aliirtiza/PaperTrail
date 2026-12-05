#include "ReferenceGraph.hpp"

namespace papertrail {
namespace reference_graph {

using namespace std;

namespace {

bool validName(const string& name) {
    if (name.empty() || name.size() > 32 || name == "." || name == "..") return false;
    for (char letter : name) {
        bool alphanumeric = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
                            (letter >= '0' && letter <= '9');
        if (!alphanumeric && letter != '.' && letter != '_' && letter != '-') return false;
    }
    return true;
}

bool validPath(const string& path) {
    if (path.size() < 2 || path[0] != '/') return false;
    string name;
    for (int index = 1; index < static_cast<int>(path.size()); ++index) {
        if (path[index] == '/') {
            if (!validName(name)) return false;
            name.clear();
        } else {
            name += path[index];
        }
    }
    return validName(name);
}

string folderOf(const string& path) {
    int slash = static_cast<int>(path.find_last_of('/'));
    if (slash == 0) return "/";
    return path.substr(0, slash);
}

int edgeIndex(const DynamicArray<Edge>& edges, int neighbor) {
    for (int index = 0; index < edges.size(); ++index) {
        if (edges[index].neighbor == neighbor) return index;
    }
    return -1;
}

void setEdge(DynamicArray<Edge>& edges, int neighbor, int count) {
    int index = edgeIndex(edges, neighbor);
    if (index >= 0) {
        if (count == 0) {
            edges.removeAt(index);
        } else {
            edges[index].count = count;
        }
    } else if (count > 0) {
        edges.pushBack({neighbor, count});
    }
}

} // namespace

DynamicArray<string> targets(const string& text, bool embeds) {
    string opening = "[[";
    string closing = "]]";
    if (embeds) {
        opening = "{{embed:";
        closing = "}}";
    }
    DynamicArray<string> result;
    int position = 0;
    while (text.find(opening, position) != string::npos) {
        int start = static_cast<int>(text.find(opening, position)) + static_cast<int>(opening.size());
        if (text.find(closing, start) == string::npos) break;
        int stop = static_cast<int>(text.find(closing, start));
        string name = text.substr(start, stop - start);
        if (validName(name) || validPath(name)) {
            result.pushBack(name);
            position = stop + static_cast<int>(closing.size());
        } else {
            position = start;
        }
    }
    return result;
}

DynamicArray<LineData> splitLines(const char* text) {
    DynamicArray<LineData> lines;
    LineData line;
    for (const char* character = text; *character != '\0'; ++character) {
        if (*character == '\n') {
            if (!line.text.empty() && line.text.back() == '\r') line.text.pop_back();
            lines.pushBack(line);
            line.text.clear();
        } else {
            line.text += *character;
        }
    }
    if (!line.text.empty()) lines.pushBack(line);
    return lines;
}

int Graph::lookup(FileID file) const {
    int index = -1;
    byId_.find(file, index);
    return index;
}

bool Graph::isLive(int index) const {
    return index >= 0 && index < vertices_.size() && vertices_[index].live;
}

const Vertex& Graph::vertex(int index) const { return vertices_[index]; }

int Graph::orderedSlots(int order[]) const {
    int count = 0;
    for (int index = 0; index < vertices_.size(); ++index) {
        if (vertices_[index].file == 0) continue;
        int position = count;
        while (position > 0 && vertices_[order[position - 1]].file > vertices_[index].file) {
            order[position] = order[position - 1];
            --position;
        }
        order[position] = index;
        ++count;
    }
    return count;
}

int Graph::resolve(const Vertex& from, const string& reference) const {
    string path = reference;
    if (path[0] != '/') {
        path = from.folder;
        if (path != "/") path += '/';
        path += reference;
    }
    int index = -1;
    byPath_.find(path, index);
    return index;
}

void Graph::copyFrom(const Graph& source) {
    Graph copy;
    copy.vertices_ = source.vertices_;
    for (int index = 0; index < copy.vertices_.size(); ++index) {
        const Vertex& entry = copy.vertices_[index];
        if (entry.file == 0) continue;
        copy.byId_.insert(entry.file, index);
        if (entry.live && !entry.path.empty()) copy.byPath_.insert(entry.path, index);
    }
    swapWith(copy);
}

void Graph::swapWith(Graph& other) {
    vertices_.swapWith(other.vertices_);
    byId_.swapWith(other.byId_);
    byPath_.swapWith(other.byPath_);
}

StatusCode Graph::create(FileID file) {
    if (file == 0) return StatusCode::InvalidArgument;
    if (lookup(file) >= 0) return StatusCode::AlreadyExists;
    int index = 0;
    while (index < vertices_.size() && vertices_[index].file != 0) ++index;
    if (index == limit) return StatusCode::CapacityExceeded;
    if (index == vertices_.size()) vertices_.pushBack(Vertex{});
    vertices_[index].file = file;
    vertices_[index].live = true;
    byId_.insert(file, index);
    return StatusCode::Success;
}

StatusCode Graph::setPath(FileID file, const char* path) {
    if (path == nullptr || !validPath(path)) return StatusCode::InvalidArgument;
    int index = lookup(file);
    if (index < 0) return StatusCode::NotFound;
    Vertex& entry = vertices_[index];
    if (entry.path == path) return StatusCode::Success;
    if (entry.live && byPath_.contains(path)) return StatusCode::AlreadyExists;

    if (entry.live && !entry.path.empty()) byPath_.erase(entry.path);
    entry.path = path;
    entry.folder = folderOf(entry.path);
    if (entry.live) byPath_.insert(entry.path, index);
    refreshAll();
    return StatusCode::Success;
}

StatusCode Graph::setBinned(FileID file, bool binned) {
    int index = lookup(file);
    if (index < 0) return StatusCode::NotFound;
    Vertex& entry = vertices_[index];
    if (entry.live != binned) return StatusCode::Success;
    if (!entry.path.empty()) {
        if (binned) {
            byPath_.erase(entry.path);
        } else {
            if (byPath_.contains(entry.path)) return StatusCode::AlreadyExists;
            byPath_.insert(entry.path, index);
        }
    }
    entry.live = !binned;
    refreshAll();
    return StatusCode::Success;
}

StatusCode Graph::erase(FileID file) {
    StatusCode status = setBinned(file, true);
    if (status != StatusCode::Success) return status;
    int index = lookup(file);
    vertices_[index] = Vertex{};
    byId_.erase(file);
    return StatusCode::Success;
}

StatusCode Graph::setText(FileID file, const char* folder, const DynamicArray<LineData>& lines, bool embeds) {
    int index = lookup(file);
    if (!isLive(index)) return StatusCode::NotFound;
    if (folder != nullptr && string(folder) != "/" && !validPath(folder)) return StatusCode::InvalidArgument;

    Vertex& entry = vertices_[index];
    if (folder != nullptr) entry.folder = folder;
    HashMap<string, int> positions;
    DynamicArray<Reference> references;
    for (int line = 0; line < lines.size(); ++line) {
        DynamicArray<string> names = targets(lines[line].text, embeds);
        for (int name = 0; name < names.size(); ++name) {
            int found = 0;
            if (positions.find(names[name], found)) {
                ++references[found].count;
            } else {
                positions.insert(names[name], references.size());
                references.pushBack({names[name], 1});
            }
        }
    }
    entry.references.swapWith(references);
    if (embeds) entry.lines = lines;
    refresh(index);
    return StatusCode::Success;
}

void Graph::desiredEdges(int source, int counts[], int order[], int& length) const {
    const Vertex& entry = vertices_[source];
    if (!entry.live) return;
    for (int index = 0; index < entry.references.size(); ++index) {
        const Reference& reference = entry.references[index];
        int target = resolve(entry, reference.name);
        if (target < 0) continue;
        if (counts[target] == 0) order[length++] = target;
        counts[target] += reference.count;
    }
}

void Graph::refresh(int source) {
    int counts[limit]{};
    int order[limit];
    int length = 0;
    desiredEdges(source, counts, order, length);

    // Keep existing edge positions until the last reference to that destination disappears.
    DynamicArray<Edge>& outgoing = vertices_[source].outgoing;
    for (int index = 0; index < outgoing.size();) {
        Edge& edge = outgoing[index];
        int target = edge.neighbor;
        int count = counts[target];
        setEdge(vertices_[target].incoming, source, count);
        if (count == 0) {
            outgoing.removeAt(index);
        } else {
            edge.count = count;
            counts[target] = 0;
            ++index;
        }
    }
    for (int index = 0; index < length; ++index) {
        int target = order[index];
        if (counts[target] == 0) continue;
        outgoing.pushBack({target, counts[target]});
        setEdge(vertices_[target].incoming, source, counts[target]);
    }
}

void Graph::refreshAll() {
    int order[limit];
    int count = orderedSlots(order);
    for (int index = 0; index < count; ++index) refresh(order[index]);
}

GraphResult Graph::broken() const {
    GraphResult result;
    int order[limit];
    int count = orderedSlots(order);
    for (int index = 0; index < count; ++index) {
        const Vertex& entry = vertices_[order[index]];
        if (!entry.live) continue;
        for (int link = 0; link < entry.references.size(); ++link) {
            const Reference& reference = entry.references[link];
            if (resolve(entry, reference.name) < 0) {
                GraphRecord record;
                record.source = entry.file;
                record.reference = reference.name;
                record.occurrences = reference.count;
                result.records.pushBack(record);
            }
        }
    }
    return result;
}

// Compare live references and resolved edges independently of insertion order.
bool Graph::matchesLive(const Graph& expected) const {
    int actualCount = 0, expectedCount = 0;
    for (int i = 0; i < expected.vertices_.size(); ++i) if (expected.vertices_[i].live) ++expectedCount;
    for (int i = 0; i < vertices_.size(); ++i) {
        const Vertex& a = vertices_[i];
        if (!a.live) continue;
        ++actualCount;
        int slot = expected.lookup(a.file);
        if (!expected.isLive(slot)) return false;
        const Vertex& b = expected.vertices_[slot];
        if (a.path != b.path || a.folder != b.folder || a.references.size() != b.references.size() ||
            a.outgoing.size() != b.outgoing.size() || a.incoming.size() != b.incoming.size() || a.lines.size() != b.lines.size()) return false;
        for (int r = 0; r < a.references.size(); ++r) {
            bool found = false;
            for (int j = 0; j < b.references.size(); ++j)
                if (a.references[r].name == b.references[j].name && a.references[r].count == b.references[j].count) found = true;
            if (!found) return false;
        }
        for (int j = 0; j < a.lines.size(); ++j)
            if (a.lines[j].id != b.lines[j].id || a.lines[j].text != b.lines[j].text || a.lines[j].author != b.lines[j].author) return false;
        for (int j = 0; j < a.outgoing.size(); ++j) {
            int neighbor = expected.lookup(vertices_[a.outgoing[j].neighbor].file);
            int edge = edgeIndex(b.outgoing, neighbor);
            if (edge < 0 || b.outgoing[edge].count != a.outgoing[j].count) return false;
        }
        for (int j = 0; j < a.incoming.size(); ++j) {
            int neighbor = expected.lookup(vertices_[a.incoming[j].neighbor].file);
            int edge = edgeIndex(b.incoming, neighbor);
            if (edge < 0 || b.incoming[edge].count != a.incoming[j].count) return false;
        }
    }
    return actualCount == expectedCount;
}

DiagnosticResult Graph::validate() const {
    int files = 0;
    int paths = 0;
    for (int index = 0; index < vertices_.size(); ++index) {
        const Vertex& entry = vertices_[index];
        if (entry.file == 0) continue;
        ++files;
        if (lookup(entry.file) != index) return {StatusCode::InternalError, "graph FileID index"};
        if (entry.live && !entry.path.empty()) {
            int found = -1;
            if (!byPath_.find(entry.path, found) || found != index) return {StatusCode::InternalError, "graph path index"};
            ++paths;
        }
        int expected[limit]{};
        int order[limit];
        int count = 0;
        desiredEdges(index, expected, order, count);
        if (entry.outgoing.size() != count) return {StatusCode::InternalError, "graph outgoing edge count"};
        for (int edge = 0; edge < entry.outgoing.size(); ++edge) {
            const Edge& outgoing = entry.outgoing[edge];
            if (!isLive(outgoing.neighbor) || outgoing.count <= 0 || expected[outgoing.neighbor] != outgoing.count) {
                return {StatusCode::InternalError, "graph outgoing multiplicity"};
            }
            expected[outgoing.neighbor] = 0;
            int reverse = edgeIndex(vertices_[outgoing.neighbor].incoming, index);
            if (reverse < 0 || vertices_[outgoing.neighbor].incoming[reverse].count != outgoing.count) {
                return {StatusCode::InternalError, "graph missing backlink"};
            }
        }
        bool incomingSources[limit]{};
        for (int edge = 0; edge < entry.incoming.size(); ++edge) {
            const Edge& incoming = entry.incoming[edge];
            if (!entry.live || !isLive(incoming.neighbor) || incomingSources[incoming.neighbor]) {
                return {StatusCode::InternalError, "graph invalid backlink"};
            }
            incomingSources[incoming.neighbor] = true;
            int reverse = edgeIndex(vertices_[incoming.neighbor].outgoing, index);
            if (reverse < 0 || vertices_[incoming.neighbor].outgoing[reverse].count != incoming.count) {
                return {StatusCode::InternalError, "graph backlink multiplicity"};
            }
        }
    }
    if (byId_.size() != static_cast<unsigned int>(files) || byPath_.size() != static_cast<unsigned int>(paths)) {
        return {StatusCode::InternalError, "graph index size"};
    }
    return {StatusCode::Success, ""};
}

} // namespace reference_graph
} // namespace papertrail
