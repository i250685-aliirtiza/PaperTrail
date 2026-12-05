#include "../../include/workspace/EmbedGraph.hpp"
#include "../../include/shared/Stack.hpp"
#include "ReferenceGraph.hpp"

namespace papertrail {

using namespace std;
using namespace reference_graph;

namespace {

struct Frame {
    int slot;
    int nextEdge;
};

void appendRoute(const Graph& graph, int start, int end, const int parents[], DynamicArray<FileID>& route) {
    Stack<FileID> reverse;
    int current = end;
    while (current != start) {
        reverse.push(graph.vertex(current).file);
        current = parents[current];
    }
    route.pushBack(graph.vertex(start).file);
    FileID file = 0;
    while (reverse.pop(file)) route.pushBack(file);
}

DynamicArray<FileID> findCycle(const Graph& graph) {
    DynamicArray<FileID> cycle;
    int order[Graph::limit];
    int count = graph.orderedSlots(order);
    bool visited[Graph::limit]{};
    bool active[Graph::limit]{};
    int parents[Graph::limit];
    Stack<Frame> stack;
    for (int index = 0; index < count; ++index) {
        int start = order[index];
        if (!graph.isLive(start) || visited[start]) continue;
        visited[start] = true;
        active[start] = true;
        stack.push({start, 0});

        Frame frame;
        while (stack.pop(frame)) {
            const DynamicArray<Edge>& edges = graph.vertex(frame.slot).outgoing;
            if (frame.nextEdge == edges.size()) {
                active[frame.slot] = false;
                continue;
            }
            int next = edges[frame.nextEdge].neighbor;
            if (active[next]) {
                //back to a doc already on this path means theres a cycle
                appendRoute(graph, next, frame.slot, parents, cycle);
                cycle.pushBack(graph.vertex(next).file);
                return cycle;
            }
            ++frame.nextEdge;
            stack.push(frame); //come back to check the next edge after the child
            if (!visited[next]) {
                parents[next] = frame.slot;
                visited[next] = true;
                active[next] = true;
                stack.push({next, 0});
            }
        }
    }
    return cycle;
}

template<class Change>
StatusCode updateEmbeds(Graph& graph, Change change) {
    return update(graph, [&](Graph& candidate) {
        StatusCode status = change(candidate);
        if (status != StatusCode::Success) return status;
        if (!findCycle(candidate).empty()) return StatusCode::EmbedCycle;
        return StatusCode::Success;
    });
}

void appendExpansion(const Graph& graph, int index, const DynamicArray<LineData>& lines,
                     int depth, bool active[], ExpandResult& result) {
    active[index] = true;
    const Vertex& document = graph.vertex(index);
    for (int lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
        const LineData& line = lines[lineIndex];
        ExpandedLine expanded;
        expanded.text = line.text;
        expanded.author = line.author;
        expanded.depth = depth;
        result.lines.pushBack(expanded);
        if (depth == 8) continue;

        DynamicArray<string> names = targets(line.text, true);
        for (int name = 0; name < names.size(); ++name) {
            int next = graph.resolve(document, names[name]);
            //stop here if the target is missing or already on this path
            if (next < 0 || active[next]) {
                ExpandedLine marker;
                marker.depth = depth + 1;
                marker.unresolved = next < 0;
                marker.cycleSkipped = next >= 0;
                result.lines.pushBack(marker);
            } else {
                appendExpansion(graph, next, graph.vertex(next).lines, depth + 1, active, result);
            }
        }
    }
    active[index] = false;
}

} //namespace

EmbedGraph::EmbedGraph() : graph_(new Graph) {}
EmbedGraph::~EmbedGraph() { delete graph_; }

StatusCode EmbedGraph::onDocumentCreated(FileID file) {
    return update(*graph_, [file](Graph& graph) { return graph.create(file); });
}

StatusCode EmbedGraph::setDocumentPath(FileID file, const char* path) {
    return updateEmbeds(*graph_, [file, path](Graph& graph) { return graph.setPath(file, path); });
}

StatusCode EmbedGraph::onDocumentBinned(FileID file, bool binned) {
    return updateEmbeds(*graph_, [file, binned](Graph& graph) { return graph.setBinned(file, binned); });
}

StatusCode EmbedGraph::onDocumentDeleted(FileID file) {
    return update(*graph_, [file](Graph& graph) { return graph.erase(file); });
}

DynamicArray<FileID> EmbedGraph::cycleTrace(FileID source, FileID target) const {
    DynamicArray<FileID> cycle;
    int start = graph_->lookup(target);
    int end = graph_->lookup(source);
    if (!graph_->isLive(start) || !graph_->isLive(end)) return cycle;

    bool visited[Graph::limit]{};
    int parents[Graph::limit];
    Stack<int> stack;
    stack.push(start);
    visited[start] = true;
    int current = 0;
    while (stack.pop(current)) {
        if (current == end) {
            appendRoute(*graph_, start, end, parents, cycle);
            cycle.pushBack(target);
            return cycle;
        }
        const DynamicArray<Edge>& edges = graph_->vertex(current).outgoing;
        for (int index = edges.size() - 1; index >= 0; --index) {
            int next = edges[index].neighbor;
            if (visited[next]) continue;
            parents[next] = current;
            visited[next] = true;
            stack.push(next);
        }
    }
    return cycle;
}

StatusCode EmbedGraph::wouldCreateCycle(FileID source, FileID target) const {
    if (!graph_->isLive(graph_->lookup(source)) || !graph_->isLive(graph_->lookup(target))) {
        return StatusCode::NotFound;
    }
    if (!cycleTrace(source, target).empty()) return StatusCode::EmbedCycle;
    return StatusCode::Success;
}

StatusCode EmbedGraph::validateProposed(FileID source, const char* text) const {
    if (text == nullptr) return StatusCode::InvalidArgument;
    DynamicArray<FileID> cycle;
    return validateProposed(source, splitLines(text), cycle);
}

StatusCode EmbedGraph::validateProposed(FileID source, const DynamicArray<LineData>& lines,
                                        DynamicArray<FileID>& cycle) const {
    if (!graph_->isLive(graph_->lookup(source))) return StatusCode::NotFound;
    //test new text on a copy in case it makes a cycle
    Graph candidate;
    candidate.copyFrom(*graph_);
    StatusCode status = candidate.setText(source, nullptr, lines, true);
    if (status != StatusCode::Success) return status;
    DynamicArray<FileID> found = findCycle(candidate);
    found.swapWith(cycle);
    if (!cycle.empty()) return StatusCode::EmbedCycle;
    return StatusCode::Success;
}

StatusCode EmbedGraph::applySavedChanges(FileID source, const char* text) {
    if (text == nullptr) return StatusCode::InvalidArgument;
    return applySavedChanges(source, splitLines(text));
}

StatusCode EmbedGraph::applySavedChanges(FileID source, const DynamicArray<LineData>& lines) {
    if (!graph_->isLive(graph_->lookup(source))) return StatusCode::NotFound;
    return updateEmbeds(*graph_, [&](Graph& graph) { return graph.setText(source, nullptr, lines, true); });
}

ExpandResult EmbedGraph::expand(FileID file) const {
    int index = graph_->lookup(file);
    if (!graph_->isLive(index)) return {StatusCode::NotFound, {}};
    return expandWorking(file, graph_->vertex(index).lines);
}

ExpandResult EmbedGraph::expandWorking(FileID file, const DynamicArray<LineData>& lines) const {
    int index = graph_->lookup(file);
    if (!graph_->isLive(index)) return {StatusCode::NotFound, {}};
    ExpandResult result;
    bool active[Graph::limit]{};
    appendExpansion(*graph_, index, lines, 0, active, result);
    return result;
}

GraphResult EmbedGraph::broken() const { return graph_->broken(); }

DiagnosticResult EmbedGraph::validate() const {
    DiagnosticResult result = graph_->validate();
    if (result.status != StatusCode::Success) return result;
    if (!findCycle(*graph_).empty()) return {StatusCode::EmbedCycle, "embed graph contains a cycle"};
    return result;
}

void EmbedGraph::cloneFrom(const EmbedGraph& source) { graph_->copyFrom(*source.graph_); }
void EmbedGraph::swapWith(EmbedGraph& other) { graph_->swapWith(*other.graph_); }

} //namespace papertrail
