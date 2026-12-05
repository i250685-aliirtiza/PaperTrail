#pragma once
#include "../shared/Types.hpp"
#include "../shared/Results.hpp"
namespace papertrail {

namespace reference_graph { class Graph; }

class LinkGraph {
public:
    LinkGraph();
    ~LinkGraph();
    LinkGraph(const LinkGraph&) = delete;
    LinkGraph& operator=(const LinkGraph&) = delete;

    StatusCode onDocumentCreated(FileID file);
    // Supply the canonical path when a document is created, moved, or renamed.
    StatusCode setDocumentPath(FileID file, const char* path);
    StatusCode onDocumentBinned(FileID file, bool binned);
    StatusCode onDocumentDeleted(FileID file);
    // A null folder uses the folder from the registered path.
    StatusCode synchronizeSavedLinks(FileID source, const char* folder, const char* text);
    StatusCode synchronizeSavedLinks(FileID source, const DynamicArray<LineData>& lines);

    GraphResult outgoing(FileID source) const;
    GraphResult backlinks(FileID target) const;
    GraphResult related(FileID source, int depth) const;
    GraphResult broken() const;
    GraphResult orphans() const;
    DiagnosticResult validate() const;
    bool matchesLive(const LinkGraph& expected) const;

    void cloneFrom(const LinkGraph& source);
    void swapWith(LinkGraph& other);

private:
    reference_graph::Graph* graph_;
};

} // namespace papertrail


