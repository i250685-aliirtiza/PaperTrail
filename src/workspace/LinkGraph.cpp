#include "../../include/workspace/LinkGraph.hpp"
#include "../../include/shared/RingQueue.hpp"
#include "ReferenceGraph.hpp"

namespace papertrail {

using namespace std;
using namespace reference_graph;

namespace {

GraphRecord recordFor(FileID source, FileID target, int count) {
    GraphRecord record;
    record.source = source;
    record.target = target;
    record.occurrences = count;
    record.resolved = true;
    return record;
}

} // namespace

LinkGraph::LinkGraph() : graph_(new Graph) {}
LinkGraph::~LinkGraph() { delete graph_; }

StatusCode LinkGraph::onDocumentCreated(FileID file) {
    Graph candidate;
    candidate.copyFrom(*graph_);
    StatusCode status = candidate.create(file);
    if (status == StatusCode::Success) graph_->swapWith(candidate);
    return status;
}

StatusCode LinkGraph::setDocumentPath(FileID file, const char* path) {
    Graph candidate;
    candidate.copyFrom(*graph_);
    StatusCode status = candidate.setPath(file, path);
    if (status == StatusCode::Success) graph_->swapWith(candidate);
    return status;
}

StatusCode LinkGraph::onDocumentBinned(FileID file, bool binned) {
    Graph candidate;
    candidate.copyFrom(*graph_);
    StatusCode status = candidate.setBinned(file, binned);
    if (status == StatusCode::Success) graph_->swapWith(candidate);
    return status;
}

StatusCode LinkGraph::onDocumentDeleted(FileID file) {
    Graph candidate;
    candidate.copyFrom(*graph_);
    StatusCode status = candidate.erase(file);
    if (status == StatusCode::Success) graph_->swapWith(candidate);
    return status;
}

StatusCode LinkGraph::synchronizeSavedLinks(FileID source, const char* folder, const char* text) {
    if (text == nullptr) return StatusCode::InvalidArgument;
    DynamicArray<LineData> lines;
    lines.pushBack({0, text, ""});
    Graph candidate;
    candidate.copyFrom(*graph_);
    StatusCode status = candidate.setText(source, folder, lines, false);
    if (status == StatusCode::Success) graph_->swapWith(candidate);
    return status;
}

StatusCode LinkGraph::synchronizeSavedLinks(FileID source, const DynamicArray<LineData>& lines) {
    Graph candidate;
    candidate.copyFrom(*graph_);
    StatusCode status = candidate.setText(source, nullptr, lines, false);
    if (status == StatusCode::Success) graph_->swapWith(candidate);
    return status;
}

GraphResult LinkGraph::outgoing(FileID source) const {
    GraphResult result;
    int index = graph_->lookup(source);
    if (!graph_->isLive(index)) {
        result.status = StatusCode::NotFound;
        return result;
    }
    const DynamicArray<Edge>& edges = graph_->vertex(index).outgoing;
    for (int edge = 0; edge < edges.size(); ++edge) {
        result.records.pushBack(recordFor(source, graph_->vertex(edges[edge].neighbor).file, edges[edge].count));
    }
    return result;
}

GraphResult LinkGraph::backlinks(FileID target) const {
    GraphResult result;
    int index = graph_->lookup(target);
    if (!graph_->isLive(index)) {
        result.status = StatusCode::NotFound;
        return result;
    }
    const DynamicArray<Edge>& edges = graph_->vertex(index).incoming;
    for (int edge = 0; edge < edges.size(); ++edge) {
        result.records.pushBack(recordFor(graph_->vertex(edges[edge].neighbor).file, target, edges[edge].count));
    }
    return result;
}

GraphResult LinkGraph::related(FileID source, int depth) const {
    GraphResult result;
    if (depth < 0) {
        result.status = StatusCode::InvalidArgument;
        return result;
    }
    int start = graph_->lookup(source);
    if (!graph_->isLive(start)) {
        result.status = StatusCode::NotFound;
        return result;
    }

    bool visited[Graph::limit]{};
    int distance[Graph::limit]{};
    RingQueue<int> pending;
    pending.push(start);
    visited[start] = true;
    int current = 0;
    while (pending.pop(current)) {
        if (distance[current] == depth) continue;
        const DynamicArray<Edge>& edges = graph_->vertex(current).outgoing;
        for (int index = 0; index < edges.size(); ++index) {
            int neighbor = edges[index].neighbor;
            if (visited[neighbor]) continue;
            visited[neighbor] = true;
            distance[neighbor] = distance[current] + 1;
            GraphRecord record = recordFor(source, graph_->vertex(neighbor).file, edges[index].count);
            record.distance = distance[neighbor];
            result.records.pushBack(record);
            pending.push(neighbor);
        }
    }
    return result;
}

GraphResult LinkGraph::broken() const { return graph_->broken(); }

GraphResult LinkGraph::orphans() const {
    GraphResult result;
    int order[Graph::limit];
    int count = graph_->orderedSlots(order);
    for (int index = 0; index < count; ++index) {
        const Vertex& entry = graph_->vertex(order[index]);
        if (entry.live && entry.incoming.empty()) {
            GraphRecord record;
            record.source = entry.file;
            result.records.pushBack(record);
        }
    }
    return result;
}

DiagnosticResult LinkGraph::validate() const { return graph_->validate(); }
bool LinkGraph::matchesLive(const LinkGraph& expected) const { return graph_->matchesLive(*expected.graph_); }
void LinkGraph::cloneFrom(const LinkGraph& source) { graph_->copyFrom(*source.graph_); }
void LinkGraph::swapWith(LinkGraph& other) { graph_->swapWith(*other.graph_); }

} // namespace papertrail
