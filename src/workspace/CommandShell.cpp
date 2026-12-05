#include "../../include/workspace/CommandShell.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/ContentServices.hpp"
#include "../../include/shared/Diagnostics.hpp"
#include "../../include/version/VersionControl.hpp"
#include "CommandInput.hpp"
#include <fstream>
#include <iostream>

namespace papertrail {

using namespace std;
using namespace command_input;

namespace {

void stripCarriageReturn(string& line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
}

bool readSortKey(const string& text, SortKey& key) {
    if (text == "name") {
        key = SortKey::Name;
    } else if (text == "modified") {
        key = SortKey::Modified;
    } else if (text == "size") {
        key = SortKey::Size;
    } else if (text == "extension" || text == "ext") {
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
    if (query.empty() || query.find('*') != string::npos) {
        return StatusCode::InvalidArgument;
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
    }
    cout << result.hits.size() << " match(es) in " << result.documentsMatched << " document(s)\n";
    if (prefix) {
        cout << "bloom: skipped for prefix queries\n";
    } else {
        cout << "bloom: " << result.bloomPassed << '/' << result.bloomTotal << " passed\n";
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

StatusCode showSimilar(ContentServices& content, const Workspace& workspace, int limit, int threshold) {
    SimilarityListResult result = content.similarDocuments(limit);
    if (result.status != StatusCode::Success) {
        return result.status;
    }
    bool printed = false;
    for (int index = 0; index < result.pairs.size(); ++index) {
        const SimilarityResult& pair = result.pairs[index];
        double percent = pair.score * 100;
        if (percent >= threshold) {
            cout << documentName(workspace, pair.first) << " / " << documentName(workspace, pair.second)
                 << " | " << percent << "%\n";
            printed = true;
        }
    }
    if (!printed) {
        cout << "no pairs\n";
    }
    return StatusCode::Success;
}

StatusCode showGraph(const Workspace& workspace, const GraphResult& result) {
    if (result.status != StatusCode::Success) {
        return result.status;
    }
    for (int index = 0; index < result.records.size(); ++index) {
        const GraphRecord& record = result.records[index];
        cout << documentName(workspace, record.source);
        if (record.target != 0) {
            cout << " -> " << documentName(workspace, record.target);
        } else if (!record.reference.empty()) {
            cout << " -> " << record.reference;
        }
        cout << '\n';
    }
    return StatusCode::Success;
}

StatusCode analysisCommand(ContentServices& content, const Workspace& workspace,
                           const DynamicArray<Argument>& arguments) {
    const string& action = arguments[0].text;
    int count = arguments.size();
    if (action == "search" && count == 2) {
        return search(content, arguments[1].text);
    }
    if (action == "block" && count == 2) {
        return content.blockWord(arguments[1].text.c_str());
    }
    if (action == "unblock" && count == 2) {
        return content.unblockWord(arguments[1].text.c_str());
    }
    if (action == "blocked" && count == 1) {
        WordListResult result = content.blockedWords();
        for (int index = 0; index < result.words.size(); ++index) {
            cout << result.words[index] << '\n';
        }
        return result.status;
    }
    if (action == "similar" && count == 3) {
        int limit = 0;
        int threshold = 0;
        if (!readCount(arguments[1].text, limit) || limit == 0 ||
            !readCount(arguments[2].text, threshold) || threshold > 100) {
            return StatusCode::InvalidArgument;
        }
        return showSimilar(content, workspace, limit, threshold);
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
            cout << "measured=" << result.measuredRate << " theoretical=" << result.theoreticalRate
                 << " saturations=" << result.saturations << '\n';
        }
        return result.status;
    }
    if (action == "orphans" && count == 1) {
        return showGraph(workspace, content.orphanDocuments());
    }
    if (action == "broken" && count == 1) {
        StatusCode status = showGraph(workspace, content.brokenLinks());
        if (status != StatusCode::Success) {
            return status;
        }
        return showGraph(workspace, content.brokenEmbeds());
    }
    int depth = 0;
    if ((action == "backlinks" && count == 1) ||
        (action == "related" && count == 2 && readCount(arguments[1].text, depth))) {
        const Document* document = workspace.getCurrentDocument();
        if (document == nullptr) {
            return StatusCode::NoOpenDocument;
        }
        if (action == "backlinks") {
            return showGraph(workspace, content.backlinks(document->getFileID()));
        }
        return showGraph(workspace, content.related(document->getFileID(), depth));
    }
    return StatusCode::InvalidArgument;
}

StatusCode list(Workspace& workspace, const DynamicArray<Argument>& arguments) {
    SortKey key = SortKey::Name;
    SortDirection direction = SortDirection::Ascending;
    const char* path = nullptr;
    int index = 1;
    if (index < arguments.size() && !readSortKey(arguments[index].text, key)) {
        path = arguments[index++].text.c_str();
    }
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

    ExplorerListResult result = workspace.listDirectory(path, key, direction);
    for (int entry = 0; entry < result.entries.size(); ++entry) {
        const ExplorerEntry& item = result.entries[entry];
        if (item.starred) {
            cout << "* ";
        }
        cout << item.name;
        if (item.type == EntryType::Folder) {
            cout << '/';
        }
        cout << '\n';
    }
    return result.status;
}

void printLines(const Document& document, bool reverse) {
    int count = document.getLineCount();
    for (int index = 0; index < count; ++index) {
        int position = index + 1;
        if (reverse) {
            position = count - index;
        }
        LineData line;
        if (document.getText().getByPosition(position, line)) {
            cout << position << " [" << line.author << "] " << line.text << '\n';
        }
    }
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
        cout << authors[index].author << ' ' << authors[index].lines << '\n';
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
    for (int index = 0; index < result.blockedWords.size(); ++index) {
        cout << "Warning: blocked word " << result.blockedWords[index] << '\n';
    }
    return result.status;
}

StatusCode historyCommand(Workspace& workspace, VersionControl& versions, ConflictResolver& resolver,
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
                cout << 'c' << entry.commit << " tick=" << entry.tick << " operations=" << entry.operationCount << '\n';
            }
            return result.status;
        }
        CommitID commit = 0;
        const string& reference = arguments[1].text;
        if (reference.empty() || reference[0] != 'c' || !readNumber(reference.substr(1), commit) || commit == 0) {
            return StatusCode::InvalidArgument;
        }
        ViewResult result = versions.viewCommit(*document, commit);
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
        return versions.forkDocument(*firstDocument, workspace, arguments[2].text.c_str(), tick).status;
    }

    ExplorerResult second = workspace.findDocument(arguments[count - 1].text.c_str());
    if (second.status != StatusCode::Success) {
        return second.status;
    }
    Document* secondDocument = workspace.getDocumentByFileID(second.file);
    if (action == "common") {
        CommonAncestorResult result = versions.findCommonAncestor(*firstDocument, *secondDocument);
        if (result.status == StatusCode::Success) {
            cout << 'c' << result.commit << '\n';
        }
        return result.status;
    }

    MergeResult result = versions.mergeDocuments(*secondDocument, *firstDocument, resolver, tick);
    if (result.status == StatusCode::Success) {
        cout << "Merged c" << result.commit << " | applied=" << result.applied
             << " skipped=" << result.skipped << " kept=" << result.kept << '\n';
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
    return formatBreadcrumb(path) + "> ";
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
    StatusCode status = dispatch(line);
    string message = formatResult(status);
    if (!message.empty()) {
        cout << message << '\n';
    }
    if (checksEnabled_ && !exiting_) {
        DiagnosticResult check = checker_->checkAll();
        ++checksRun_;
        if (check.status != StatusCode::Success) {
            ++checksFailed_;
            cout << "Invariant check failed: " << check.details << '\n';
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
        cout << "Fuzz commands: " << result.commandsRun << '\n';
        if (!result.replayScriptPath.empty()) {
            cout << "Replay: " << result.replayScriptPath << '\n';
        }
        if (!result.failingCommand.empty()) {
            cout << "Failed command: " << result.failingCommand << '\n';
        }
        return result.status;
    }
    if (action == "search" || action == "block" || action == "unblock" || action == "blocked" ||
        action == "similar" || action == "fptest" || action == "orphans" || action == "broken" ||
        action == "backlinks" || action == "related") {
        return analysisCommand(*content_, *workspace_, arguments);
    }
    if (action == "ls") {
        return list(*workspace_, arguments);
    }
    if (action == "as") {
        return edit(*workspace_, *versionControl_, arguments);
    }
    if (action == "log" || action == "view" || action == "fork" || action == "common" || action == "merge") {
        return historyCommand(*workspace_, *versionControl_, *this, arguments, tick_);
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
        return workspace_->changeDirectory(arguments[1].text.c_str());
    }
    if (action == "mkdir" && count == 2) {
        return workspace_->createFolder(".", arguments[1].text.c_str());
    }
    if (action == "new" && count == 2) {
        return workspace_->createDocument(".", arguments[1].text.c_str(), tick_).status;
    }
    if (action == "rm" && count == 2) {
        BinResult result = workspace_->moveToBin(arguments[1].text.c_str());
        if (result.status == StatusCode::Success) {
            cout << result.resultingPath << " moved to bin " << result.bin << '\n';
        }
        return result.status;
    }
    if (action == "bin" && count == 1) {
        BinListResult result = workspace_->listRecycleBin();
        for (int index = 0; index < result.entries.size(); ++index) {
            const BinEntry& item = result.entries[index];
            cout << item.bin << ' ' << item.name << " (from " << item.originalParentPath << ")\n";
        }
        return result.status;
    }
    if (action == "restore" && count == 2) {
        BinID bin = 0;
        if (!readNumber(arguments[1].text, bin) || bin == 0) {
            return StatusCode::InvalidArgument;
        }
        BinResult result = workspace_->restoreFromBin(bin, nullptr, nullptr);
        if (result.status == StatusCode::Success) {
            cout << "Restored " << result.resultingPath << '\n';
        }
        return result.status;
    }
    if (action == "emptybin" && count == 1) {
        EmptyBinResult result = workspace_->emptyRecycleBin();
        if (result.status == StatusCode::Success) {
            cout << "Deleted " << result.itemsDeleted << " bin item(s), " << result.documentsFreed
                 << " document(s)\n";
        }
        return result.status;
    }
    if (count == 2 && (action == "open" || action == "star" || action == "unstar" ||
                       action == "props" || action == "tac")) {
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
        if (action == "tac") {
            printLines(*workspace_->getDocumentByFileID(found.file), true);
            return StatusCode::Success;
        }
        PropertiesResult props = workspace_->getProperties(found.file);
        if (props.status == StatusCode::Success) {
            string extension;
            if (props.name.find_last_of('.') != string::npos) {
                int dot = static_cast<int>(props.name.find_last_of('.'));
                extension = props.name.substr(dot + 1);
            }
            cout << props.name << " | extension=" << extension << " lines=" << props.lines
                 << " bytes=" << props.bytes << " modified=" << props.modified << '\n';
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
            if (result.status == StatusCode::Success) {
                cout << "Saved c" << result.commit << '\n';
            }
            return result.status;
        }
        if (action == "discard") {
            return versionControl_->discard(*document).status;
        }
        if (action == "show") {
            printLines(*document, false);
        }
        StatusResult result = versionControl_->getStatus(*document);
        if (result.status == StatusCode::Success) {
            cout << document->getName() << " | head=c" << result.head << " lines=" << result.lines
                 << " staged=" << result.staged << " links=" << result.linksOut
                 << " backlinks=" << result.backlinks << " blocked=" << result.blockedLines << '\n';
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
    if (prefix.size() + tail.size() > 40) {
        return "... > " + tail;
    }
    for (int index = parts.size() - 2; index >= 0; --index) {
        if (prefix.size() + parts[index].size() + 3 + tail.size() > 40) {
            break;
        }
        tail = parts[index] + " > " + tail;
    }
    return prefix + tail;
}

ConflictChoice CommandShell::resolve(const ConflictInfo& conflict) {
    cout << "Conflict on L" << conflict.line << " (keep/take/abort): " << flush;
    string answer;
    istream& input = script_ == nullptr ? cin : script_->input;
    if (getline(input, answer)) {
        stripCarriageReturn(answer);
        if (script_ != nullptr) {
            cout << answer << '\n';
        }
        DynamicArray<Argument> arguments;
        if (!readArguments(answer.c_str(), arguments) || arguments.size() != 1 || arguments[0].quoted) {
            return ConflictChoice::Abort;
        }
        if (arguments[0].text == "keep") {
            return ConflictChoice::Keep;
        }
        if (arguments[0].text == "take") {
            return ConflictChoice::Take;
        }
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
            cout << "Checks: " << checksRun_ << " run, " << checksFailed_ << " failed\n";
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
        case StatusCode::AlreadyUpToDate: return "Already up to date";
        case StatusCode::InvalidArgument: return "Error: invalid command or arguments";
        case StatusCode::InvalidName: return "Error: invalid name";
        case StatusCode::InvalidAuthor: return "Error: invalid author";
        case StatusCode::InvalidPosition: return "Error: invalid line position";
        case StatusCode::InvalidText: return "Error: invalid text";
        case StatusCode::TextTooLong: return "Error: line text is too long";
        case StatusCode::NotFound: return "Error: entry not found";
        case StatusCode::AlreadyExists: return "Error: entry already exists";
        case StatusCode::NoOpenDocument: return "Error: no open document";
        case StatusCode::WrongEntryType: return "Error: wrong entry type";
        case StatusCode::StagedChanges: return "Error: document has staged changes";
        case StatusCode::CapacityExceeded: return "Error: capacity exceeded";
        case StatusCode::EmbedCycle: return "Error: embed cycle";
        case StatusCode::Aborted: return "Aborted";
        case StatusCode::SelfMerge: return "Error: cannot merge a document into itself";
        case StatusCode::UnrelatedHistory: return "Error: documents have unrelated history";
        case StatusCode::OutsideHistory: return "Error: commit is outside history";
        case StatusCode::Conflict: return "Error: conflict";
        case StatusCode::InternalError: return "Error: internal error";
    }
    return "Error: unknown status";
}

Tick CommandShell::currentTick() const { return tick_; }

void CommandShell::requestExit() {
    if (checksEnabled_) {
        setChecks("off");
    }
    exiting_ = true;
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
