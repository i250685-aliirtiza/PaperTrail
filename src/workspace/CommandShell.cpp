#include "../../include/workspace/CommandShell.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/ContentServices.hpp"
#include "../../include/shared/Diagnostics.hpp"
#include "../../include/version/VersionControl.hpp"
#include "CommandInput.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

namespace papertrail {

using namespace std;
using namespace command_input;

namespace {

void stripCarriageReturn(string& line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
}

const char* usageFor(const string& action) {
    struct Usage { const char* name; const char* syntax; };
    const Usage commands[] = {
        {"pwd", "pwd"}, {"cd", "cd <path>"}, {"ls", "ls [name|modified|size|ext] [asc|desc]"},
        {"mkdir", "mkdir <name>"}, {"new", "new <name>"}, {"open", "open <name>"},
        {"star", "star <name>"}, {"unstar", "unstar <name>"}, {"props", "props <name>"},
        {"rm", "rm <name>"}, {"bin", "bin"}, {"restore", "restore <n>"}, {"emptybin", "emptybin"},
        {"as", "as <author> add|insert|edit|delete|embed ..."}, {"show", "show"},
        {"authors", "authors"}, {"status", "status"},
        {"save", "save"}, {"discard", "discard"}, {"log", "log"}, {"view", "view <commit>"},
        {"fork", "fork <doc> <new-name>"}, {"common", "common <doc1> <doc2>"},
        {"merge", "merge <incoming> into <current>"}, {"search", "search <word> or search <prefix>*"},
        {"backlinks", "backlinks"}, {"related", "related <h>"}, {"broken", "broken"},
        {"orphans", "orphans"}, {"similar", "similar <k> [percent]"}, {"block", "block <word>"},
        {"unblock", "unblock <word>"}, {"blocked", "blocked"},
        {"fptest", "fptest <bloom|counting> <m> <k> <n>"}, {"check", "check on|off"},
        {"fuzz", "fuzz <seed> <count>"}, {"run", "run <file>"}, {"exit", "exit"}
    };
    for (const Usage& command : commands) {
        if (action == command.name) {
            return command.syntax;
        }
    }
    return nullptr;
}

const char* editUsage(const string& action) {
    if (action == "add") return "as <author> add \"text\"";
    if (action == "insert") return "as <author> insert <n> \"text\"";
    if (action == "edit") return "as <author> edit <n> \"text\"";
    if (action == "delete") return "as <author> delete <n>";
    if (action == "embed") return "as <author> embed <name>";
    return usageFor("as");
}

string leafName(const string& path) {
    if (path.find_last_of('/') == string::npos) {
        return path;
    }
    return path.substr(path.find_last_of('/') + 1);
}

string lowerWord(string word) {
    for (char& letter : word) {
        if (letter >= 'A' && letter <= 'Z') {
            letter = static_cast<char>(letter - 'A' + 'a');
        }
    }
    return word;
}

void printRate(double rate) {
    int hundredths = static_cast<int>(rate * 10000 + 0.5);
    cout << hundredths / 100 << '.';
    if (hundredths % 100 < 10) cout << '0';
    cout << hundredths % 100 << '%';
}

bool readSortKey(const string& text, SortKey& key) {
    if (text == "name") {
        key = SortKey::Name;
    } else if (text == "modified") {
        key = SortKey::Modified;
    } else if (text == "size") {
        key = SortKey::Size;
    } else if (text == "ext") {
        key = SortKey::Extension;
    } else {
        return false;
    }
    return true;
}

bool readCount(const string& text, int& count) {
    uint64_t value = 0;
    const unsigned int maxCount = static_cast<unsigned int>(-1) / 2;
    if (!readNumber(text, value) || value > maxCount) {
        return false;
    }
    count = static_cast<int>(value);
    return true;
}

StatusCode search(ContentServices& content, string query) {
    bool prefix = !query.empty() && query.back() == '*';
    if (prefix) {
        query.pop_back();
    }
    if (query.empty()) {
        return StatusCode::InvalidArgument;
    }
    for (char letter : query) {
        if (!((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
              (letter >= '0' && letter <= '9'))) {
            return StatusCode::InvalidArgument;
        }
    }
    SearchResult result = content.search(query.c_str(), prefix);
    if (result.status != StatusCode::Success) {
        return result.status;
    }
    for (int index = 0; index < result.hits.size(); ++index) {
        const SearchHit& hit = result.hits[index];
        cout << hit.documentName << ':' << hit.position << " [" << hit.author << "] " << hit.text << '\n';
    }
    if (result.hits.empty()) {
        cout << "no matches\n";
        return StatusCode::Success;
    }
    cout << result.hits.size() << (result.hits.size() == 1 ? " match in " : " matches in ")
         << result.documentsMatched << (result.documentsMatched == 1 ? " document (bloom: " : " documents (bloom: ");
    if (prefix) {
        cout << "skipped for prefix queries)\n";
    } else {
        cout << result.bloomPassed << " of " << result.bloomTotal << " documents passed)\n";
    }
    return StatusCode::Success;
}

string documentName(const Workspace& workspace, FileID file) {
    const Document* document = workspace.getDocumentByFileID(file);
    if (document == nullptr) {
        return "f" + to_string(file);
    }
    return document->getName();
}

string displayPath(const Workspace& workspace, FileID file) {
    string path = workspace.getDocumentPath(file);
    if (path.empty()) return documentName(workspace, file);

    string folder = workspace.getCurrentPath();
    const Document* current = workspace.getCurrentDocument();
    if (current != nullptr) {
        string currentPath = workspace.getDocumentPath(current->getFileID());
        if (currentPath.find_last_of('/') == 0) {
            folder = "/";
        } else if (!currentPath.empty()) {
            folder = currentPath.substr(0, currentPath.find_last_of('/'));
        }
    }
    string name = leafName(path);
    if (folder == "/" && path == folder + name) return name;
    if (path == folder + '/' + name) return name;
    return path;
}

StatusCode showSimilar(ContentServices& content, const Workspace& workspace, VersionControl& versions, int limit, int threshold) {
    SimilarityListResult result = content.similarDocuments(limit);
    if (result.status != StatusCode::Success) {
        return result.status;
    }
    bool printed = false;
    int rank = 0;
    for (int index = 0; index < result.pairs.size(); ++index) {
        const SimilarityResult& pair = result.pairs[index];
        if (pair.score * 100 >= threshold) {
            if (!printed) cout << "rank A B bloom exact note\n";
            cout << ++rank << ' ' << documentName(workspace, pair.first) << ' '
                 << documentName(workspace, pair.second) << ' '
                 << static_cast<int>(pair.score * 100 + 0.5) << "% "
                 << static_cast<int>(pair.exactScore * 100 + 0.5) << '%';
            const Document* a = workspace.getDocumentByFileID(pair.first);
            const Document* b = workspace.getDocumentByFileID(pair.second);
            if (a && b) {
                CommonAncestorResult common = versions.findCommonAncestor(*a, *b);
                if (common.status == StatusCode::Success) cout << " fork-related (LCA c" << common.commit << ')';
            }
            cout << '\n';
            printed = true;
        }
    }
    if (!printed) {
        cout << "no pairs at or above " << threshold << "%\n";
    }
    return StatusCode::Success;
}

StatusCode showGraph(const Workspace& workspace, const GraphResult& result) {
    if (result.status != StatusCode::Success) {
        return result.status;
    }
    for (int index = 0; index < result.records.size(); ++index) {
        const GraphRecord& record = result.records[index];
        cout << record.distance << ' ' << displayPath(workspace, record.target) << '\n';
    }
    return StatusCode::Success;
}

StatusCode showBacklinks(const Workspace& workspace, FileID file, const GraphResult& result) {
    if (result.status != StatusCode::Success) return result.status;
    for (int index = 0; index < result.records.size(); ++index) {
        const GraphRecord& record = result.records[index];
        FileID neighbor = record.source;
        if (neighbor == file || neighbor == 0) neighbor = record.target;
        cout << displayPath(workspace, neighbor) << '\n';
    }
    return StatusCode::Success;
}

StatusCode showBroken(const Workspace& workspace, const GraphResult& links, const GraphResult& embeds) {
    if (links.status != StatusCode::Success) return links.status;
    if (embeds.status != StatusCode::Success) return embeds.status;

    int link = 0;
    int embed = 0;
    while (link < links.records.size() || embed < embeds.records.size()) {
        if (embed == embeds.records.size() ||
            (link < links.records.size() && links.records[link].source <= embeds.records[embed].source)) {
            const GraphRecord& record = links.records[link++];
            cout << displayPath(workspace, record.source) << " -> " << record.reference << " (link)\n";
        } else {
            const GraphRecord& record = embeds.records[embed++];
            cout << displayPath(workspace, record.source) << " -> " << record.reference << " (embed)\n";
        }
    }
    return StatusCode::Success;
}

StatusCode analysisCommand(ContentServices& content, const Workspace& workspace, VersionControl& versions,
                           const DynamicArray<Argument>& arguments) {
    const string& action = arguments[0].text;
    int count = arguments.size();
    if (action == "search" && count == 2) {
        return search(content, arguments[1].text);
    }
    if (action == "block" && count == 2) {
        StatusCode status = content.blockWord(arguments[1].text.c_str());
        if (status == StatusCode::Success) {
            cout << "blocked " << lowerWord(arguments[1].text) << '\n';
        }
        return status;
    }
    if (action == "unblock" && count == 2) {
        return content.unblockWord(arguments[1].text.c_str());
    }
    if (action == "blocked" && count == 1) {
        WordListResult result = content.blockedWords();
        for (int index = 0; index < result.words.size(); ++index) {
            cout << result.words[index] << '\n';
        }
        if (result.status == StatusCode::Success) {
            BlocklistResult counters = content.checkBlockedLine("");
            if (counters.status == StatusCode::Success) {
                cout << "exact lookups avoided: " << counters.avoidedLookups << '\n';
            }
        }
        return result.status;
    }
    if (action == "similar" && (count == 2 || count == 3)) {
        int limit = 0;
        int threshold = 80;
        if (!readCount(arguments[1].text, limit) || limit == 0 ||
            (count == 3 && (!readCount(arguments[2].text, threshold) || threshold > 100))) {
            return StatusCode::InvalidArgument;
        }
        return showSimilar(content, workspace, versions, limit, threshold);
    }
    if (action == "fptest" && count == 5) {
        int slots = 0;
        int hashes = 0;
        int insertions = 0;
        if (!readCount(arguments[2].text, slots) || slots == 0 ||
            !readCount(arguments[3].text, hashes) || hashes == 0 ||
            !readCount(arguments[4].text, insertions)) {
            return StatusCode::InvalidArgument;
        }
        FilterExperimentResult result;
        if (arguments[1].text == "bloom") {
            result = content.falsePositiveBloom(slots, hashes, insertions, 0);
        } else if (arguments[1].text == "counting") {
            result = content.falsePositiveCounting(slots, hashes, insertions, 0);
        } else {
            return StatusCode::InvalidArgument;
        }
        if (result.status == StatusCode::Success) {
            cout << "fptest " << arguments[1].text << " m=" << slots << " k=" << hashes << " n=" << insertions << '\n';
            cout << "formula : ";
            printRate(result.theoreticalRate);
            cout << " (1 - e^(-kn/m))^k\nmeasured : ";
            printRate(result.measuredRate);
            cout << " (" << static_cast<int>(result.measuredRate * 10000 + 0.5)
                 << " of 10000 queries answered \"probably present\")\n";
            if (arguments[1].text == "counting") cout << "counters saturated: " << result.saturations << '\n';
        }
        return result.status;
    }
    if (action == "orphans" && count == 1) {
        GraphResult result = content.orphanDocuments();
        if (result.status == StatusCode::Success) {
            for (int index = 0; index < result.records.size(); ++index) {
                cout << displayPath(workspace, result.records[index].source) << '\n';
            }
        }
        return result.status;
    }
    if (action == "broken" && count == 1) {
        GraphResult links = content.brokenLinks();
        GraphResult embeds = content.brokenEmbeds();
        return showBroken(workspace, links, embeds);
    }
    int depth = 0;
    if ((action == "backlinks" && count == 1) ||
        (action == "related" && count == 2 && readCount(arguments[1].text, depth))) {
        const Document* document = workspace.getCurrentDocument();
        if (document == nullptr) {
            return StatusCode::NoOpenDocument;
        }
        if (action == "backlinks") {
            return showBacklinks(workspace, document->getFileID(), content.backlinks(document->getFileID()));
        }
        return showGraph(workspace, content.related(document->getFileID(), depth));
    }
    return StatusCode::InvalidArgument;
}

StatusCode list(Workspace& workspace, const DynamicArray<Argument>& arguments) {
    SortKey key = SortKey::Name;
    SortDirection direction = SortDirection::Ascending;
    int index = 1;
    if (index < arguments.size() && readSortKey(arguments[index].text, key)) {
        ++index;
    }
    if (index < arguments.size() && arguments[index].text == "desc") {
        direction = SortDirection::Descending;
        ++index;
    } else if (index < arguments.size() && arguments[index].text == "asc") {
        ++index;
    }
    if (index != arguments.size()) {
        return StatusCode::InvalidArgument;
    }

    ExplorerListResult result = workspace.listDirectory(nullptr, key, direction);
    for (int entry = 0; entry < result.entries.size(); ++entry) {
        const ExplorerEntry& item = result.entries[entry];
        if (item.starred) {
            cout << "* ";
        }
        cout << item.name;
        if (item.type == EntryType::Folder) {
            cout << '/';
        } else {
            cout << ' ' << item.lines << " lines " << item.size << " B t=" << item.modified;
        }
        cout << '\n';
    }
    return result.status;
}

void printLines(const Document& document) {
    int count = document.getLineCount();
    for (int index = 0; index < count; ++index) {
        int position = index + 1;
        LineData line;
        if (document.getText().getByPosition(position, line)) {
            cout << position << " [" << line.author << "] " << line.text << '\n';
        }
    }
}

bool printExpanded(const Document& document, const ExpandResult& result) {
    if (result.status != StatusCode::Success) return false;

    // Expansion returns a depth-zero entry for each working line, followed by its embeds.
    int rootLines = 0;
    for (int index = 0; index < result.lines.size(); ++index) {
        if (result.lines[index].depth == 0) ++rootLines;
    }
    if (rootLines != document.getLineCount()) return false;

    int position = 0;
    for (int index = 0; index < result.lines.size(); ++index) {
        const ExpandedLine& expanded = result.lines[index];
        if (expanded.depth == 0) {
            LineData line;
            ++position;
            if (document.getText().getByPosition(position, line)) {
                cout << position << " [" << line.author << "] " << line.text << '\n';
            }
        } else if (!expanded.unresolved && expanded.depth <= 8) {
            for (int level = 0; level < static_cast<int>(expanded.depth); ++level) cout << "    ";
            if (expanded.cycleSkipped) {
                cout << "[embed cycle skipped]\n";
            } else {
                if (!expanded.author.empty()) cout << '[' << expanded.author << "] ";
                cout << expanded.text << '\n';
            }
        }
    }
    return true;
}

void printAuthors(const Document& document) {
    struct AuthorCount {
        string author;
        int lines;
    };
    DynamicArray<AuthorCount> authors;
    for (int position = 1; position <= document.getLineCount(); ++position) {
        LineData line;
        if (document.getText().getByPosition(position, line)) {
            int index = 0;
            while (index < authors.size() && authors[index].author != line.author) {
                ++index;
            }
            if (index == authors.size()) {
                authors.pushBack({line.author, 1});
            } else {
                ++authors[index].lines;
            }
        }
    }
    for (int index = 0; index < authors.size(); ++index) {
        cout << authors[index].author << ' ' << authors[index].lines
             << (authors[index].lines == 1 ? " line\n" : " lines\n");
    }
}

StatusCode edit(Workspace& workspace, VersionControl& versions, const DynamicArray<Argument>& arguments) {
    int position = 0;
    StatusCode status = readEditArguments(arguments, position);
    if (status != StatusCode::Success) {
        return status;
    }

    Document* document = workspace.getCurrentDocument();
    if (document == nullptr) {
        return StatusCode::NoOpenDocument;
    }
    const char* author = arguments[1].text.c_str();
    const string& action = arguments[2].text;
    const char* value = arguments[arguments.size() - 1].text.c_str();
    EditResult result;
    if (action == "add") {
        result = versions.addLine(*document, author, value);
    } else if (action == "insert") {
        result = versions.insertLine(*document, position, author, value);
    } else if (action == "edit") {
        result = versions.editLine(*document, position, author, value);
    } else if (action == "delete") {
        result = versions.deleteLine(*document, position, author);
    } else {
        result = versions.embedLine(*document, author, value);
    }
    if (result.status == StatusCode::Success) {
        const char* operation = "InsertLine";
        if (action == "edit") operation = "EditLine";
        if (action == "delete") operation = "DeleteLine";
        cout << "staged " << operation << "(L" << result.line << ")\n";
    }
    int changedPosition = position;
    if (action == "add" || action == "embed") {
        changedPosition = document->getLineCount();
    }
    for (int index = 0; index < result.blockedWords.size(); ++index) {
        cout << "warning: line " << changedPosition << " contains blocked word \""
             << result.blockedWords[index] << "\"\n";
    }
    return result.status;
}

StatusCode historyCommand(Workspace& workspace, VersionControl& versions, ContentServices& content, ConflictResolver& resolver,
                          const DynamicArray<Argument>& arguments, Tick tick) {
    const string& action = arguments[0].text;
    int count = arguments.size();
    if (action == "log" || action == "view") {
        if ((action == "log" && count != 1) || (action == "view" && count != 2)) {
            return StatusCode::InvalidArgument;
        }
        const Document* document = workspace.getCurrentDocument();
        if (document == nullptr) {
            return StatusCode::NoOpenDocument;
        }
        if (action == "log") {
            LogResult result = versions.getLog(*document);
            for (int index = 0; index < result.entries.size(); ++index) {
                const HistoryEntry& entry = result.entries[index];
                cout << 'c' << entry.commit << " t=" << entry.tick << " depth " << entry.depth;
                if (entry.isRoot) {
                    cout << " root\n";
                    continue;
                }
                cout << " ops " << entry.operationCount;
                if (entry.mergedParent != 0) cout << " merges c" << entry.mergedParent;
                if (!entry.authors.empty()) cout << " authors " << entry.authors[0];
                for (int author = 1; author < entry.authors.size(); ++author) {
                    cout << ", " << entry.authors[author];
                }
                cout << '\n';
            }
            return result.status;
        }
        CommitID commit = 0;
        const string& reference = arguments[1].text;
        if (reference.empty() || reference[0] != 'c' || !readNumber(reference.substr(1), commit) || commit == 0) {
            return StatusCode::InvalidArgument;
        }
        ViewResult result = versions.viewCommit(*document, commit);
        if (result.status != StatusCode::Success) {
            return result.status;
        }
        cout << "view c" << commit << " (read-only, " << result.lines.size() << " lines)\n";
        for (int index = 0; index < result.lines.size(); ++index) {
            const LineData& line = result.lines[index];
            cout << index + 1 << " [" << line.author << "] " << line.text << '\n';
        }
        return result.status;
    }

    if (action == "merge") {
        if (count != 4 || arguments[2].text != "into") {
            return StatusCode::InvalidArgument;
        }
    } else if (count != 3) {
        return StatusCode::InvalidArgument;
    }
    ExplorerResult first = workspace.findDocument(arguments[1].text.c_str());
    if (first.status != StatusCode::Success) {
        return first.status;
    }
    Document* firstDocument = workspace.getDocumentByFileID(first.file);
    if (action == "fork") {
        const string& name = arguments[2].text;
        ForkResult result = versions.forkDocument(*firstDocument, workspace, name.c_str(), tick);
        if (result.status == StatusCode::Success) {
            cout << "created " << name << " (F" << result.file << ") as a fork of "
                 << firstDocument->getName() << " at c" << result.inheritedHead << '\n';
        }
        return result.status;
    }

    ExplorerResult second = workspace.findDocument(arguments[count - 1].text.c_str());
    if (second.status != StatusCode::Success) {
        return second.status;
    }
    Document* secondDocument = workspace.getDocumentByFileID(second.file);
    if (action == "common") {
        CommonAncestorResult result = versions.findCommonAncestor(*firstDocument, *secondDocument);
        if (result.status == StatusCode::Success) {
            cout << "common ancestor: c" << result.commit << " (depth " << result.depth << ")\n";
            cout << firstDocument->getName() << " is " << result.firstAhead
                 << (result.firstAhead == 1 ? " commit" : " commits") << " ahead (c" << versions.getHead(*firstDocument) << ")\n";
            cout << secondDocument->getName() << " is " << result.secondAhead
                 << (result.secondAhead == 1 ? " commit" : " commits") << " ahead (c" << versions.getHead(*secondDocument) << ")\n";
        }
        return result.status;
    }

    MergeResult result = versions.mergeDocuments(*secondDocument, *firstDocument, resolver, tick);
    if (result.status == StatusCode::Success) {
        for (int i = 0; i < result.notes.size(); ++i) {
            const MissingAnchorNote& note = result.notes[i];
            cout << "note: L" << note.line << " appended at the end because its anchor L" << note.missingAnchor << " no longer exists\n";
        }
        for (int i = 0; i < result.appliedLines.size(); ++i) {
            const MergeAppliedLine& line = result.appliedLines[i];
            BlocklistResult blocked = content.checkBlockedLine(line.text.c_str());
            for (int j = 0; j < blocked.matchedWords.size(); ++j)
                cout << "warning: line " << line.position << " contains blocked word \"" << blocked.matchedWords[j] << "\"\n";
        }
        cout << "merged " << firstDocument->getName() << " into " << secondDocument->getName()
             << " as c" << result.commit << ": " << result.applied << " applied, " << result.skipped
             << " skipped, " << result.kept << " kept, " << result.noted << " noted\n";
    }
    return result.status;
}

} // namespace

struct CommandShell::ScriptInput {
    ScriptInput*& current;
    ScriptInput* previous;
    const char* path;
    istream& input;

    ScriptInput(ScriptInput*& active, const char* name, istream& stream)
        : current(active), previous(active), path(name), input(stream) {
        current = this;
    }

    ~ScriptInput() { current = previous; }
};

CommandShell::CommandShell(Workspace& workspace, VersionControl& versions, ContentServices& content,
                           InvariantChecker& checker, Fuzzer& fuzzer)
    : workspace_(&workspace), versionControl_(&versions), content_(&content),
      checker_(&checker), fuzzer_(&fuzzer) {}

CommandShell::~CommandShell() {}

string CommandShell::prompt() const {
    string path = workspace_->getCurrentPath();
    const Document* document = workspace_->getCurrentDocument();
    if (document != nullptr) {
        if (path != "/") {
            path += '/';
        }
        path += document->getName();
    }
    return formatBreadcrumb(path) + " $ ";
}

StatusCode CommandShell::runInteractive() {
    string line;
    while (!exiting_) {
        cout << prompt() << flush;
        if (!getline(cin, line)) {
            requestExit();
            if (!cin.eof() || cin.bad()) {
                return StatusCode::InternalError;
            }
            return StatusCode::Success;
        }
        executeLine(line.c_str());
    }
    return StatusCode::Success;
}

StatusCode CommandShell::runScript(const char* path) {
    if (path == nullptr || *path == '\0') {
        return StatusCode::InvalidArgument;
    }
    for (const ScriptInput* active = script_; active != nullptr; active = active->previous) {
        if (string(active->path) == path) {
            return StatusCode::InvalidArgument;
        }
    }
    ifstream file(path);
    if (!file.is_open()) {
        return StatusCode::NotFound;
    }

    ScriptInput active(script_, path, file);
    string line;
    while (!exiting_ && getline(file, line)) {
        stripCarriageReturn(line);
        const char* command = skipSpaces(line.c_str());
        if (*command != '\0' && *command != '#') {
            cout << prompt() << line << '\n';
            executeLine(command);
        }
    }
    if (file.bad() || (file.fail() && !file.eof())) {
        return StatusCode::InternalError;
    }
    return StatusCode::Success;
}

StatusCode CommandShell::executeLine(const char* line) {
    if (line == nullptr) {
        return StatusCode::InvalidArgument;
    }
    line = skipSpaces(line);
    if (*line == '\0' || *line == '#') {
        return StatusCode::NoOp;
    }

    ++tick_;
    bool checkThisCommand = checksEnabled_;
    StatusCode status = dispatch(line);
    string message = commandResult(line, status);
    if (!message.empty()) {
        cout << message << '\n';
    }
    if (checkThisCommand && checksEnabled_ && !exiting_) {
        DiagnosticResult check = checker_->checkAll();
        ++checksRun_;
        if (check.status != StatusCode::Success) {
            ++checksFailed_;
            cout << "INVARIANT FAILED: " << check.details << '\n';
            requestExit();
            return check.status;
        }
    }
    return status;
}

StatusCode CommandShell::dispatch(const char* command) {
    DynamicArray<Argument> arguments;
    if (command == nullptr || !readArguments(command, arguments) || arguments.empty() || arguments[0].quoted) {
        return StatusCode::InvalidArgument;
    }
    int count = arguments.size();
    const string& action = arguments[0].text;
    if (action == "run" && count == 2) {
        return runScript(arguments[1].text.c_str());
    }
    if (action == "check" && count == 2) {
        return setChecks(arguments[1].text);
    }
    if (action == "fuzz" && count == 3) {
        uint64_t seed = 0;
        int commands = 0;
        if (!readNumber(arguments[1].text, seed) || !readCount(arguments[2].text, commands) || commands == 0) {
            return StatusCode::InvalidArgument;
        }
        FuzzResult result = fuzzer_->run(seed, commands, *this, *checker_);
        if (result.status == StatusCode::Success) {
            cout << "fuzz " << seed << ": " << result.commandsRun << " commands run, written to "
                 << result.replayScriptPath << '\n';
            cout << "invariants: all ok (checked after " << result.commandsRun << " commands)\n";
        }
        if (!result.failingCommand.empty()) {
            cout << "Failed command: " << result.failingCommand << '\n';
        }
        return result.status;
    }
    if (action == "search" || action == "block" || action == "unblock" || action == "blocked" ||
        action == "similar" || action == "fptest" || action == "orphans" || action == "broken" ||
        action == "backlinks" || action == "related") {
        return analysisCommand(*content_, *workspace_, *versionControl_, arguments);
    }
    if (action == "ls") {
        return list(*workspace_, arguments);
    }
    if (action == "as") {
        return edit(*workspace_, *versionControl_, arguments);
    }
    if (action == "log" || action == "view" || action == "fork" || action == "common" || action == "merge") {
        return historyCommand(*workspace_, *versionControl_, *content_, *this, arguments, tick_);
    }
    if (action == "exit" && count == 1) {
        requestExit();
        return StatusCode::Success;
    }
    if (action == "pwd" && count == 1) {
        cout << workspace_->getCurrentPath() << '\n';
        return StatusCode::Success;
    }
    if (action == "cd" && count == 2) {
        if (arguments[1].text == ".." && workspace_->getCurrentPath() == "/") {
            return StatusCode::InvalidArgument;
        }
        return workspace_->changeDirectory(arguments[1].text.c_str());
    }
    if (action == "mkdir" && count == 2) {
        return workspace_->createFolder(".", arguments[1].text.c_str());
    }
    if (action == "new" && count == 2) {
        ExplorerResult result = workspace_->createDocument(".", arguments[1].text.c_str(), tick_);
        if (result.status == StatusCode::Success) {
            cout << "created " << arguments[1].text << " (F" << result.file << ")\n";
        }
        return result.status;
    }
    if (action == "rm" && count == 2) {
        bool isFolder = workspace_->findDocument(arguments[1].text.c_str()).status == StatusCode::WrongEntryType;
        BinResult result = workspace_->moveToBin(arguments[1].text.c_str());
        if (result.status == StatusCode::Success) {
            cout << "moved " << leafName(result.resultingPath);
            if (isFolder) cout << '/';
            cout << " to the recycle bin as item " << result.bin << '\n';
        }
        return result.status;
    }
    if (action == "bin" && count == 1) {
        BinListResult result = workspace_->listRecycleBin();
        if (result.status == StatusCode::Success && result.entries.empty()) {
            cout << "the bin is empty\n";
        }
        for (int index = 0; index < result.entries.size(); ++index) {
            const BinEntry& item = result.entries[index];
            cout << item.bin << ' ' << item.name;
            if (item.type == EntryType::Folder) cout << '/';
            cout << " from " << item.originalParentPath;
            if (item.type == EntryType::Folder) {
                cout << " (" << item.documentCount << (item.documentCount == 1 ? " document)" : " documents)");
            }
            cout << '\n';
        }
        return result.status;
    }
    if (action == "restore" && count == 2) {
        BinID bin = 0;
        if (!readNumber(arguments[1].text, bin) || bin == 0) {
            return StatusCode::InvalidArgument;
        }
        BinEntry original;
        BinListResult entries = workspace_->listRecycleBin();
        for (int index = 0; index < entries.entries.size(); ++index) {
            if (entries.entries[index].bin == bin) {
                original = entries.entries[index];
                break;
            }
        }
        BinResult result = workspace_->restoreFromBin(bin, nullptr, nullptr);
        if (result.status == StatusCode::Success) {
            cout << "restored " << result.resultingPath;
            if (result.originalParentMissing && result.nameCollisionResolved) {
                cout << " (its folder is not available; " << original.name << " was taken)";
            } else if (result.originalParentMissing) {
                cout << " (its folder " << original.originalParentPath << " is not available)";
            }
            cout << '\n';
        }
        return result.status;
    }
    if (action == "emptybin" && count == 1) {
        EmptyBinResult result = workspace_->emptyRecycleBin();
        if (result.status == StatusCode::Success) {
            cout << "emptied the bin: " << result.itemsDeleted
                 << (result.itemsDeleted == 1 ? " item" : " items") << " deleted permanently, "
                 << result.documentsFreed << (result.documentsFreed == 1 ? " document" : " documents") << " freed\n";
        }
        return result.status;
    }
    if (count == 2 && (action == "open" || action == "star" || action == "unstar" ||
                       action == "props")) {
        ExplorerResult found = workspace_->findDocument(arguments[1].text.c_str());
        if (found.status != StatusCode::Success) {
            return found.status;
        }
        if (action == "open") {
            return workspace_->openDocument(found.file);
        }
        if (action == "star") {
            return workspace_->starDocument(found.file);
        }
        if (action == "unstar") {
            return workspace_->unstarDocument(found.file);
        }
        PropertiesResult props = workspace_->getProperties(found.file);
        if (props.status == StatusCode::Success) {
            string extension;
            if (props.name.find_last_of('.') != string::npos) {
                int dot = static_cast<int>(props.name.find_last_of('.'));
                extension = props.name.substr(dot);
            }
            cout << "name: " << props.name << "\nextension: " << extension
                 << "\nlines: " << props.lines << "\nsize: " << props.bytes << " bytes\nlast modified: t="
                 << props.modified << "\nstarred: " << (props.starred ? "yes" : "no") << '\n';
        }
        return props.status;
    }
    if (count == 1 && (action == "show" || action == "authors" || action == "status" ||
                       action == "save" || action == "discard")) {
        Document* document = workspace_->getCurrentDocument();
        if (document == nullptr) {
            return StatusCode::NoOpenDocument;
        }
        if (action == "authors") {
            printAuthors(*document);
            return StatusCode::Success;
        }
        if (action == "save") {
            SaveResult result = versionControl_->save(*document, tick_);
            if (result.status == StatusCode::NoOp || (result.status == StatusCode::Success && result.operationCount == 0)) {
                cout << "nothing to save\n";
            } else if (result.status == StatusCode::Success) {
                cout << "saved c" << result.commit << " (" << result.operationCount
                     << (result.operationCount == 1 ? " op)\n" : " ops)\n");
            }
            return result.status;
        }
        if (action == "discard") {
            DiscardResult result = versionControl_->discard(*document);
            if (result.status == StatusCode::NoOp || (result.status == StatusCode::Success && result.operationCount == 0)) {
                cout << "nothing to discard\n";
            } else if (result.status == StatusCode::Success) {
                cout << "discarded " << result.operationCount
                     << (result.operationCount == 1 ? " staged op\n" : " staged ops\n");
            }
            return result.status;
        }
        if (action == "show") {
            if (!printExpanded(*document, content_->expandDocument(document->getFileID()))) {
                printLines(*document);
            }
        }
        StatusResult result = versionControl_->getStatus(*document);
        if (result.status == StatusCode::Success) {
            cout << document->getName() << " | head c" << result.head << " | " << result.lines
                 << " lines | staged " << result.staged << " | links out " << result.linksOut
                 << " | backlinks " << result.backlinks << " | blocked " << result.blockedLines << '\n';
        }
        return result.status;
    }
    return StatusCode::InvalidArgument;
}

string CommandShell::formatBreadcrumb(const string& path) const {
    DynamicArray<string> parts;
    string name;
    for (char letter : path) {
        if (letter == '/') {
            if (!name.empty()) {
                parts.pushBack(name);
                name.clear();
            }
        } else {
            name += letter;
        }
    }
    if (!name.empty()) {
        parts.pushBack(name);
    }

    string breadcrumb = "root";
    for (int index = 0; index < parts.size(); ++index) {
        breadcrumb += " > " + parts[index];
    }
    if (breadcrumb.size() <= 40) {
        return breadcrumb;
    }

    const string prefix = "root > ... > ";
    string tail = parts[parts.size() - 1];
    for (int index = parts.size() - 2; index >= 0; --index) {
        if (prefix.size() + parts[index].size() + 3 + tail.size() > 40) {
            break;
        }
        tail = parts[index] + " > " + tail;
    }
    return prefix + tail;
}

string CommandShell::commandResult(const char* command, StatusCode status) const {
    if (status == StatusCode::Success || status == StatusCode::NoOp) {
        return "";
    }

    DynamicArray<Argument> arguments;
    bool parsed = readArguments(command, arguments);
    if (arguments.empty()) {
        return formatResult(status);
    }
    const string& action = arguments[0].text;
    string value;
    if (arguments.size() > 1) value = arguments[1].text;
    string editAction;
    if (action == "as" && arguments.size() > 2) editAction = arguments[2].text;

    if (status == StatusCode::InvalidArgument) {
        if (action == "cd" && value == ".." && workspace_->getCurrentPath() == "/" && arguments.size() == 2) {
            return "error: already at the root";
        }
        if (action == "search" && arguments.size() == 2) {
            return "error: search takes one word or a prefix ending in *";
        }
        if ((action == "block" || action == "unblock") && arguments.size() == 2) {
            return "error: a blocked word may contain only letters and digits";
        }
        if (editAction == "add" || editAction == "insert" || editAction == "edit") {
            int count = 5;
            if (editAction == "add") count = 4;
            if (!parsed || (arguments.size() == count && !arguments[count - 1].quoted)) {
                return "error: text must be inside double quotes";
            }
        }
        const char* syntax = usageFor(action);
        if (syntax == nullptr) {
            return "error: unknown command \"" + action + "\"";
        }
        if (action == "as") syntax = editUsage(editAction);
        return string("error: usage: ") + syntax;
    }
    if (status == StatusCode::InvalidName) {
        if (action == "fork" && arguments.size() == 3) value = arguments[2].text;
        return "error: invalid name \"" + value + "\"";
    }
    if (status == StatusCode::InvalidAuthor && action == "as") {
        return "error: invalid author \"" + value + "\"";
    }
    if (status == StatusCode::InvalidPosition && arguments.size() > 3) {
        const Document* document = workspace_->getCurrentDocument();
        if (document != nullptr) {
            int lines = document->getLineCount();
            string number = arguments[3].text;
            if (editAction == "insert") {
                return "error: cannot insert at line " + number + " (the document has " +
                       to_string(lines) + " lines; use 1 to " + to_string(lines + 1) + ')';
            }
            return "error: line " + number + " does not exist (the document has " + to_string(lines) + " lines)";
        }
    }
    if (status == StatusCode::NotFound && arguments.size() >= 2) {
        if (action == "restore") return "error: the bin has no item " + value;
        if (action == "unblock") return "error: " + lowerWord(value) + " is not blocked";
        if (action == "unstar" && workspace_->findDocument(value.c_str()).status == StatusCode::Success) {
            return "error: " + value + " is not starred";
        }
        if ((action == "merge" || action == "common") &&
            workspace_->findDocument(value.c_str()).status == StatusCode::Success) {
            value = arguments[arguments.size() - 1].text;
        }
        return "error: " + value + " does not exist";
    }
    if (status == StatusCode::WrongEntryType) {
        if (action == "cd") return "error: " + value + " is not a folder";
        if (action == "open") return "error: " + value + " is a folder, not a document";
        if (action == "props") return "error: only files have properties";
        if (action == "star" || action == "unstar") return "error: only files can be starred";
    }
    if (status == StatusCode::AlreadyExists) {
        if (action == "star") return "error: " + value + " is already starred";
        if (action == "block") return "error: " + lowerWord(value) + " is already blocked";
        if (action == "fork" && arguments.size() == 3) value = arguments[2].text;
        if (action == "mkdir" || action == "new" || action == "fork") {
            return "error: " + value + " already exists in " + workspace_->getCurrentPath();
        }
    }
    if (status == StatusCode::CapacityExceeded) {
        if (action == "new" || action == "fork") return "error: limit of 50 documents reached";
        if (action == "as") return "error: limit of 5000 lines per document reached";
        if (action == "merge") return "error: merge would exceed 5000 lines; nothing changed";
    }
    if (status == StatusCode::StagedChanges) {
        if (action == "merge" && arguments.size() == 4) {
            ExplorerResult incoming = workspace_->findDocument(value.c_str());
            const Document* document = workspace_->getDocumentByFileID(incoming.file);
            if (document != nullptr && !versionControl_->hasStagedChanges(*document)) value = arguments[3].text;
        }
        return "error: " + value + " has staged changes; save or discard first";
    }
    if (status == StatusCode::OutsideHistory && action == "view") {
        const Document* document = workspace_->getCurrentDocument();
        if (document != nullptr) {
            return "error: " + value + " is not in the first-parent history of " + document->getName();
        }
    }
    if (status == StatusCode::UnrelatedHistory && arguments.size() >= 3) {
        return "error: " + value + " and " + arguments[arguments.size() - 1].text + " share no common ancestor";
    }
    if (status == StatusCode::EmbedCycle) {
        if (action == "restore" || action == "fork") {
            return "error: " + action + " rejected, it would create an embed cycle";
        }
        string message = "error: embed rejected, it would create a cycle";
        if (action == "save" || action == "merge") {
            message = "error: " + action + " rejected, it would create an embed cycle";
        }
        const DynamicArray<FileID>& cycle = content_->lastEmbedCycle();
        for (int index = 0; index < cycle.size(); ++index) {
            if (index == 0) message += "\n  ";
            else message += " -> ";
            message += displayPath(*workspace_, cycle[index]);
        }
        return message;
    }
    return formatResult(status);
}

ConflictChoice CommandShell::resolve(const ConflictInfo& conflict) {
    const char* kind = "edit vs edit";
    if (conflict.kind == ConflictKind::EditDelete) kind = "edit vs delete";
    if (conflict.kind == ConflictKind::DeleteEdit) kind = "delete vs edit";
    cout << "conflict on L" << conflict.line << " (" << kind << ")\n";
    cout << "current : ";
    if (conflict.currentDeleted || conflict.currentText == nullptr) {
        cout << "(deleted)\n";
    } else {
        cout << '"' << conflict.currentText << "\"\n";
    }
    cout << "incoming: ";
    if (conflict.incomingDeleted || conflict.incomingText == nullptr) {
        cout << "(deleted)\n";
    } else {
        cout << '"' << conflict.incomingText << "\"\n";
    }
    cout << "choose keep or take (or abort): " << flush;
    string answer;
    istream& input = script_ == nullptr ? cin : script_->input;
    while (getline(input, answer)) {
        stripCarriageReturn(answer);
        if (script_ != nullptr) {
            cout << answer << '\n';
        }
        DynamicArray<Argument> arguments;
        if (readArguments(answer.c_str(), arguments) && arguments.size() == 1 && !arguments[0].quoted) {
            if (arguments[0].text == "keep") return ConflictChoice::Keep;
            if (arguments[0].text == "take") return ConflictChoice::Take;
            if (arguments[0].text == "abort") return ConflictChoice::Abort;
        }
        cout << "choose keep, take or abort: " << flush;
    }
    return ConflictChoice::Abort;
}

StatusCode CommandShell::setChecks(const string& option) {
    if (option == "on") {
        if (!checksEnabled_) {
            checksEnabled_ = true;
            checksRun_ = 0;
            checksFailed_ = 0;
        }
        return StatusCode::Success;
    }
    if (option == "off") {
        if (checksEnabled_) {
            if (checksFailed_ == 0) {
                cout << "invariants: all ok (checked after " << checksRun_ << " commands)\n";
            }
            checksEnabled_ = false;
        }
        return StatusCode::Success;
    }
    return StatusCode::InvalidArgument;
}

string CommandShell::formatResult(StatusCode status) const {
    switch (status) {
        case StatusCode::Success:
        case StatusCode::NoOp: return "";
        case StatusCode::AlreadyUpToDate: return "already up to date";
        case StatusCode::InvalidArgument: return "error: invalid command or arguments";
        case StatusCode::InvalidName: return "error: invalid name";
        case StatusCode::InvalidAuthor: return "error: invalid author";
        case StatusCode::InvalidPosition: return "error: invalid line position";
        case StatusCode::InvalidText: return "error: text must be inside double quotes";
        case StatusCode::TextTooLong: return "error: line text is longer than 200 characters";
        case StatusCode::NotFound: return "error: entry not found";
        case StatusCode::AlreadyExists: return "error: entry already exists";
        case StatusCode::NoOpenDocument: return "error: no document is open";
        case StatusCode::WrongEntryType: return "error: wrong entry type";
        case StatusCode::StagedChanges: return "error: document has staged changes";
        case StatusCode::CapacityExceeded: return "error: capacity exceeded";
        case StatusCode::EmbedCycle: return "error: embed cycle";
        case StatusCode::Aborted: return "merge aborted, nothing changed";
        case StatusCode::SelfMerge: return "error: a document cannot be merged into itself";
        case StatusCode::UnrelatedHistory: return "error: documents have unrelated history";
        case StatusCode::OutsideHistory: return "error: commit is outside history";
        case StatusCode::Conflict: return "error: conflict";
        case StatusCode::InternalError: return "error: internal error";
    }
    return "error: unknown status";
}

Tick CommandShell::currentTick() const { return tick_; }

void CommandShell::requestExit() {
    if (checksEnabled_) {
        setChecks("off");
    }
    exiting_ = true;
}

// Use the same script input path for generated conflict answers.
StatusCode CommandShell::executeFuzzLine(const string& command, const string& answer) {
    istringstream input(answer.empty() ? string() : answer + "\n");
    ScriptInput active(script_, "<fuzzer>", input);
    return executeLine(command.c_str());
}

void CommandShell::finishFuzz() {
    checksEnabled_ = false;
}

StatusCode CommandShell::resetForFuzz() {
    StatusCode status = workspace_->resetForFuzz();
    if (status == StatusCode::Success) {
        tick_ = 0;
        exiting_ = false;
        checksEnabled_ = false;
        checksRun_ = 0;
        checksFailed_ = 0;
    }
    return status;
}

} // namespace papertrail
