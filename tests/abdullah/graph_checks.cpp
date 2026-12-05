#include "../../include/workspace/LinkGraph.hpp"
#include "../../include/workspace/EmbedGraph.hpp"
#include <iostream>

using namespace std;
using namespace papertrail;

int failures = 0;

void check(bool passed, const char* name) {
    if (!passed) {
        cout << "FAIL: " << name << '\n';
        ++failures;
    }
}

template<class Graph>
void addDocument(Graph& graph, FileID file, const char* path) {
    check(graph.onDocumentCreated(file) == StatusCode::Success, "register document");
    check(graph.setDocumentPath(file, path) == StatusCode::Success, "register path");
}

void checkLinks() {
    LinkGraph graph;
    addDocument(graph, 1, "/food/menu.txt");
    addDocument(graph, 2, "/food/soup.txt");
    addDocument(graph, 3, "/shopping.txt");
    addDocument(graph, 4, "/market.txt");

    check(graph.synchronizeSavedLinks(1, nullptr,
          "[[soup.txt]] [[/shopping.txt]] [[/food/soup.txt]] [[missing.txt]] [[../invalid]]") == StatusCode::Success,
          "save relative and absolute links");
    GraphResult outgoing = graph.outgoing(1);
    check(outgoing.records.size() == 2 && outgoing.records[0].target == 2 &&
          outgoing.records[0].occurrences == 2 && outgoing.records[1].target == 3, "link multiplicity and order");
    GraphResult broken = graph.broken();
    check(broken.records.size() == 1 && broken.records[0].reference == "missing.txt", "report unresolved links only");
    check(graph.synchronizeSavedLinks(1, "/food", "[[/shopping.txt]] [[soup.txt]] [[missing.txt]]") == StatusCode::Success,
          "edit saved links");
    outgoing = graph.outgoing(1);
    check(outgoing.records.size() == 2 && outgoing.records[0].target == 2 && outgoing.records[0].occurrences == 1,
          "retained edges keep their order");

    check(graph.synchronizeSavedLinks(3, nullptr, "[[market.txt]] [[/food/menu.txt]]") == StatusCode::Success,
          "save another link and a back edge");
    GraphResult nearby = graph.related(1, 2);
    check(nearby.records.size() == 3 && nearby.records[0].target == 2 && nearby.records[0].distance == 1 &&
          nearby.records[1].target == 3 && nearby.records[2].target == 4 && nearby.records[2].distance == 2,
          "BFS order, shortest distances, and no repeat visits");
    check(graph.related(1, 0).records.empty(), "zero-hop traversal");

    addDocument(graph, 5, "/food/missing.txt");
    check(graph.broken().records.empty(), "heal links when a target appears");
    check(graph.onDocumentBinned(2, true) == StatusCode::Success && graph.backlinks(2).status == StatusCode::NotFound,
          "hide backlinks to a binned target");
    broken = graph.broken();
    check(broken.records.size() == 1 && broken.records[0].reference == "soup.txt", "binning makes links unresolved");
    addDocument(graph, 6, "/food/soup.txt");
    check(graph.onDocumentBinned(2, false) == StatusCode::AlreadyExists, "restore rejects an occupied path");
    check(graph.setDocumentPath(2, "/food/soup_restored.txt") == StatusCode::Success &&
          graph.onDocumentBinned(2, false) == StatusCode::Success, "restore under a new path");
    GraphResult backlinks = graph.backlinks(6);
    check(backlinks.records.size() == 1 && backlinks.records[0].source == 1, "reused path keeps its new target");
    check(graph.onDocumentDeleted(6) == StatusCode::Success && graph.broken().records.size() == 1,
          "permanent deletion removes the target");
    LinkGraph copy;
    copy.cloneFrom(graph);
    check(copy.onDocumentDeleted(1) == StatusCode::Success && graph.outgoing(1).status == StatusCode::Success,
          "cloned graphs change independently");
    check(graph.validate().status == StatusCode::Success && copy.validate().status == StatusCode::Success,
          "validate links and backlinks");
}

void checkEmbeds() {
    EmbedGraph graph;
    addDocument(graph, 10, "/food/menu.txt");
    addDocument(graph, 20, "/food/soup.txt");
    addDocument(graph, 30, "/food/stock.txt");
    DynamicArray<LineData> lines;
    lines.pushBack({1, "{{embed:soup.txt}}", "ann"});
    check(graph.applySavedChanges(10, lines) == StatusCode::Success, "save menu embed");
    lines.clear();
    lines.pushBack({2, "Soup", "bob"});
    lines.pushBack({3, "{{embed:stock.txt}}", "bob"});
    check(graph.applySavedChanges(20, lines) == StatusCode::Success, "save nested embed");
    lines.clear();
    lines.pushBack({4, "Stock", "carol"});
    check(graph.applySavedChanges(30, lines) == StatusCode::Success, "save embedded text");

    ExpandResult expanded = graph.expand(10);
    check(expanded.lines.size() == 4 && expanded.lines[0].depth == 0 &&
          expanded.lines[1].depth == 1 && expanded.lines[3].depth == 2 &&
          expanded.lines[3].text == "Stock" && expanded.lines[3].author == "carol", "nested output keeps authors and depth");
    check(graph.wouldCreateCycle(30, 10) == StatusCode::EmbedCycle &&
          graph.wouldCreateCycle(10, 10) == StatusCode::EmbedCycle, "detect indirect and self cycles");
    DynamicArray<FileID> cycle = graph.cycleTrace(30, 10);
    check(cycle.size() == 4 && cycle[0] == 10 && cycle[1] == 20 && cycle[2] == 30 && cycle[3] == 10,
          "report a closed cycle path");
    check(graph.applySavedChanges(30, "{{embed:menu.txt}}") == StatusCode::EmbedCycle,
          "reject a saved cycle");
    check(graph.expand(30).lines.size() == 1 && graph.expand(30).lines[0].text == "Stock",
          "cycle rejection leaves old text intact");

    check(graph.onDocumentBinned(20, true) == StatusCode::Success && graph.broken().records.size() == 1,
          "binning unresolves embeds");
    check(graph.onDocumentBinned(20, false) == StatusCode::Success && graph.broken().records.empty(),
          "restoring heals embeds");
    check(graph.applySavedChanges(30, "{{embed:ghost.txt}}") == StatusCode::Success,
          "save an unresolved embed");
    addDocument(graph, 40, "/food/other.txt");
    check(graph.applySavedChanges(40, "{{embed:menu.txt}}") == StatusCode::Success,
          "save an embed to the menu");
    check(graph.setDocumentPath(40, "/food/ghost.txt") == StatusCode::EmbedCycle &&
          graph.broken().records.size() == 1, "reject a cycle created by resolving a path");
    check(graph.validate().status == StatusCode::Success, "validate embed graph");
}

void checkEmbedDepth() {
    EmbedGraph graph;
    for (int index = 1; index <= 10; ++index) {
        string path = "/doc" + to_string(index);
        addDocument(graph, static_cast<FileID>(index), path.c_str());
    }
    for (int index = 1; index < 10; ++index) {
        string line = "{{embed:doc" + to_string(index + 1) + "}}";
        check(graph.applySavedChanges(static_cast<FileID>(index), line.c_str()) == StatusCode::Success,
              "save depth-test embed");
    }
    check(graph.applySavedChanges(10, "too deep") == StatusCode::Success, "save depth-test text");
    ExpandResult expanded = graph.expand(1);
    check(expanded.lines.size() == 9 && expanded.lines[8].depth == 8 && expanded.lines[8].text == "{{embed:doc10}}",
          "stop expansion after eight nested levels");

    DynamicArray<LineData> working;
    working.pushBack({1, "{{embed:doc1}}", "ann"});
    expanded = graph.expandWorking(1, working);
    check(expanded.lines.size() == 2 && expanded.lines[1].cycleSkipped,
          "working text expansion safely skips an unsaved cycle");
}

int main() {
    checkLinks();
    checkEmbeds();
    checkEmbedDepth();
    if (failures != 0) return 1;
    cout << "Link and embed graph checks passed.\n";
    return 0;
}
