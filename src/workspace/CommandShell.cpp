#include "../../include/workspace/CommandShell.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/version/VersionControl.hpp"
#include <iostream>

namespace papertrail {

using namespace std;

namespace {

struct Argument {
    string text;
    bool quoted = false;
};

bool isSpace(char character) {
    return character == ' ' || character == '\t' || character == '\r' || character == '\n';
}

const char* skipSpaces(const char* text) {
    while (isSpace(*text)) {
        ++text;
    }
    return text;
}

bool readArguments(const char* text, DynamicArray<Argument>& arguments) {
    text = skipSpaces(text);
    while (*text != '\0') {
        Argument argument;
        if (*text == '"') {
            argument.quoted = true;
            ++text;
            while (*text != '\0' && *text != '"') {
                if (*text == '\\' && text[1] == '"') {
                    ++text;
                }
                argument.text += *text++;
            }
            if (*text != '"') {
                return false;
            }
            ++text;
            if (*text != '\0' && !isSpace(*text)) {
                return false;
            }
        } else {
            while (*text != '\0' && !isSpace(*text)) {
                if (*text == '"') {
                    return false;
                }
                argument.text += *text++;
            }
        }
        arguments.pushBack(argument);
        text = skipSpaces(text);
    }
    return true;
}

bool readNumber(const string& text, uint64_t& result) {
    if (text.empty()) {
        return false;
    }
    const uint64_t limit = static_cast<uint64_t>(-1);
    uint64_t value = 0;
    for (char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        int digit = character - '0';
        if (value > (limit - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    result = value;
    return true;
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
    size_t count = document.getLineCount();
    for (size_t index = 0; index < count; ++index) {
        size_t position = index + 1;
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
    for (size_t position = 1; position <= document.getLineCount(); ++position) {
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
    if (arguments.size() < 4 || arguments[1].quoted || arguments[2].quoted) {
        return StatusCode::InvalidArgument;
    }
    const string& action = arguments[2].text;
    bool usesPosition = action == "insert" || action == "edit" || action == "delete";
    int expected = 4;
    if (action == "insert" || action == "edit") {
        expected = 5;
    }
    if (arguments.size() != expected || (!usesPosition && action != "add" && action != "embed")) {
        return StatusCode::InvalidArgument;
    }
    bool usesText = action == "add" || action == "insert" || action == "edit";
    if (arguments[expected - 1].quoted != usesText) {
        return StatusCode::InvalidArgument;
    }
    uint64_t position = 0;
    if (usesPosition && (arguments[3].quoted || !readNumber(arguments[3].text, position) ||
                         position > static_cast<size_t>(-1))) {
        return StatusCode::InvalidPosition;
    }

    Document* document = workspace.getCurrentDocument();
    if (document == nullptr) {
        return StatusCode::NoOpenDocument;
    }
    const char* author = arguments[1].text.c_str();
    const char* value = arguments[expected - 1].text.c_str();
    EditResult result;
    if (action == "add") {
        result = versions.addLine(*document, author, value);
    } else if (action == "insert") {
        result = versions.insertLine(*document, static_cast<size_t>(position), author, value);
    } else if (action == "edit") {
        result = versions.editLine(*document, static_cast<size_t>(position), author, value);
    } else if (action == "delete") {
        result = versions.deleteLine(*document, static_cast<size_t>(position), author);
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

CommandShell::CommandShell(Workspace& workspace, VersionControl& versions, ContentServices& content,
                           InvariantChecker& checker, Fuzzer& fuzzer)
    : workspace_(&workspace), versionControl_(&versions), content_(&content),
      checker_(&checker), fuzzer_(&fuzzer) {}

CommandShell::~CommandShell() {}

StatusCode CommandShell::runInteractive() {
    string line;
    while (!exiting_) {
        string path = workspace_->getCurrentPath();
        const Document* document = workspace_->getCurrentDocument();
        if (document != nullptr) {
            if (path != "/") {
                path += '/';
            }
            path += document->getName();
        }
        cout << formatBreadcrumb(path) << "> " << flush;
        if (!getline(cin, line)) {
            break;
        }
        executeLine(line.c_str());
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
    return status;
}

StatusCode CommandShell::dispatch(const char* command) {
    DynamicArray<Argument> arguments;
    if (command == nullptr || !readArguments(command, arguments) || arguments.empty() || arguments[0].quoted) {
        return StatusCode::InvalidArgument;
    }
    int count = arguments.size();
    const string& action = arguments[0].text;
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
            size_t dot = props.name.find_last_of('.');
            string extension;
            if (dot != string::npos) {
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
    if (getline(cin, answer)) {
        if (answer == "keep") {
            return ConflictChoice::Keep;
        }
        if (answer == "take") {
            return ConflictChoice::Take;
        }
    }
    return ConflictChoice::Abort;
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

void CommandShell::requestExit() { exiting_ = true; }

StatusCode CommandShell::resetForFuzz() {
    StatusCode status = workspace_->resetForFuzz();
    if (status == StatusCode::Success) {
        tick_ = 0;
        exiting_ = false;
    }
    return status;
}

} // namespace papertrail
