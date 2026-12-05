#pragma once

#include "../../include/shared/HashMap.hpp"
#include "../../include/shared/Results.hpp"

namespace papertrail {
namespace reference_graph {

struct Reference {
    std::string name;
    int count;
};

struct Edge {
    int neighbor;
    int count;
};

struct Vertex {
    FileID file = 0;
    bool live = false;
    std::string path;
    std::string folder = "/";
    DynamicArray<LineData> lines;
    DynamicArray<Reference> references;
    DynamicArray<Edge> outgoing;
    DynamicArray<Edge> incoming;
};

DynamicArray<std::string> targets(const std::string& text, bool embeds);
DynamicArray<LineData> splitLines(const char* text);

class Graph {
public:
    static const int limit = 50;

    int lookup(FileID file) const;
    bool isLive(int index) const;
    const Vertex& vertex(int index) const;
    int orderedSlots(int order[]) const;
    int resolve(const Vertex& from, const std::string& reference) const;

    void copyFrom(const Graph& source);
    void swapWith(Graph& other);
    StatusCode create(FileID file);
    StatusCode setPath(FileID file, const char* path);
    StatusCode setBinned(FileID file, bool binned);
    StatusCode erase(FileID file);
    StatusCode setText(FileID file, const char* folder, const DynamicArray<LineData>& lines, bool embeds);
    GraphResult broken() const;
    DiagnosticResult validate() const;
    bool matchesLive(const Graph& expected) const;

private:
    void refreshAll();
    void refresh(int source);
    void desiredEdges(int source, int counts[], int order[], int& length) const;

    DynamicArray<Vertex> vertices_;
    HashMap<FileID, int> byId_;
    HashMap<std::string, int> byPath_;
};

template<class Change>
StatusCode update(Graph& graph, Change change) {
    Graph candidate;
    candidate.copyFrom(graph);
    StatusCode status = change(candidate);
    if (status == StatusCode::Success) graph.swapWith(candidate);
    return status;
}

} // namespace reference_graph
} // namespace papertrail
