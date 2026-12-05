#pragma once
#include "../shared/Types.hpp"
#include "../shared/Results.hpp"
namespace papertrail {

namespace reference_graph { class Graph; }

class EmbedGraph {
public:
    EmbedGraph();
    ~EmbedGraph();
    EmbedGraph(const EmbedGraph&) = delete;
    EmbedGraph& operator=(const EmbedGraph&) = delete;

    StatusCode onDocumentCreated(FileID file);
    StatusCode setDocumentPath(FileID file, const char* path);
    StatusCode onDocumentBinned(FileID file, bool binned);
    StatusCode onDocumentDeleted(FileID file);
    StatusCode wouldCreateCycle(FileID source, FileID target) const;
    // A cycle trace starts and ends at the same document.
    DynamicArray<FileID> cycleTrace(FileID source, FileID target) const;
    StatusCode validateProposed(FileID source, const char* text) const;
    StatusCode validateProposed(FileID source, const DynamicArray<LineData>& lines, DynamicArray<FileID>& cycle) const;
    StatusCode applySavedChanges(FileID source, const char* text);
    StatusCode applySavedChanges(FileID source, const DynamicArray<LineData>& lines);

    ExpandResult expand(FileID file) const;
    ExpandResult expandWorking(FileID file, const DynamicArray<LineData>& lines) const;
    GraphResult broken() const;
    DiagnosticResult validate() const;
    bool matchesLive(const EmbedGraph& expected) const;

    void cloneFrom(const EmbedGraph& source);
    void swapWith(EmbedGraph& other);

private:
    reference_graph::Graph* graph_;
};

} // namespace papertrail
