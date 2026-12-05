#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/FolderTree.hpp"
#include "../../include/workspace/ContentServices.hpp"
#include "../../include/version/VersionControl.hpp"

namespace papertrail {

using namespace std;

namespace {

string parentPath(const string& path) {
    int slash = static_cast<int>(path.find_last_of('/'));
    if (slash == 0) {
        return "/";
    }
    return path.substr(0, slash);
}

bool isInside(const string& path, const string& folder) {
    return path == folder || (path.size() > folder.size() &&
           path.compare(0, folder.size(), folder) == 0 && path[folder.size()] == '/');
}

string sortText(const ExplorerEntry& entry, SortKey key) {
    string value = entry.name;
    if (key == SortKey::Extension) {
        if (value.find_last_of('.') == string::npos) {
            return "";
        }
        int dot = static_cast<int>(value.find_last_of('.'));
        value.erase(0, dot + 1);
    }
    for (char& letter : value) {
        if (letter >= 'A' && letter <= 'Z') {
            letter = static_cast<char>(letter - 'A' + 'a');
        }
    }
    return value;
}

int listingGroup(const ExplorerEntry& entry) {
    if (entry.starred) {
        return 0;
    }
    if (entry.type == EntryType::Folder) {
        return 1;
    }
    return 2;
}

bool comesBefore(const ExplorerEntry& first, const ExplorerEntry& second,
                 SortKey key, SortDirection direction) {
    int firstGroup = listingGroup(first);
    int secondGroup = listingGroup(second);
    if (firstGroup != secondGroup) {
        return firstGroup < secondGroup;
    }
    if (firstGroup == 1) {
        return sortText(first, SortKey::Name) < sortText(second, SortKey::Name);
    }
    if (direction == SortDirection::Descending) {
        return comesBefore(second, first, key, SortDirection::Ascending);
    }
    if (key == SortKey::Size) {
        return first.size < second.size;
    }
    if (key == SortKey::Modified) {
        return first.modified < second.modified;
    }
    return sortText(first, key) < sortText(second, key);
}

struct LifecycleUpdate {
    ContentServices* content;
    PreparedContentUpdate* prepared = nullptr;

    ~LifecycleUpdate() { cancel(); }

    StatusCode prepare(ContentLifecycleKind kind, const DynamicArray<FileID>& ids) {
        if (content == nullptr) {
            return StatusCode::InternalError;
        }
        return content->prepareLifecycle(kind, ids, 0, 0, prepared);
    }

    void publish() {
        content->publishPrepared(prepared);
    }

    void cancel() {
        if (prepared != nullptr) {
            content->cancelPrepared(prepared);
        }
    }
};

} // namespace

struct Workspace::Impl {
    struct Recycled {
        BinEntry entry;
        DynamicArray<FileID> documents;
    };

    FolderTree folders;
    string currentPath = "/";
    FolderID currentFolder = 1;
    FileID currentFile = 0;
    FileID nextFile = 1;
    BinID nextBin = 1;
    static const int documentLimit = 50;
    Document* documents[documentLimit]{};
    int documentCount = 0;
    bool historiesReleased = false;
    DynamicArray<Recycled*> bin;

    ~Impl() {
        for (int index = 0; index < documentCount; ++index) {
            delete documents[index];
        }
        for (int index = 0; index < bin.size(); ++index) {
            delete bin[index];
        }
    }

    string absolutePath(const char* path) const {
        if (path == nullptr || *path == '\0') {
            return "";
        }
        if (*path == '/') {
            return path;
        }
        if (currentPath == "/") {
            return currentPath + path;
        }
        return currentPath + '/' + path;
    }

    int documentIndex(FileID file) const {
        for (int index = 0; index < documentCount; ++index) {
            if (documents[index]->getFileID() == file) {
                return index;
            }
        }
        return -1;
    }

    void deleteDocument(int index) {
        delete documents[index];
        for (int next = index + 1; next < documentCount; ++next) {
            documents[next - 1] = documents[next];
        }
        --documentCount;
        documents[documentCount] = nullptr;
    }

    ExplorerResult addDocument(const string& parent, const char* name, Tick tick) {
        if (documentCount == documentLimit) {
            return {StatusCode::CapacityExceeded, 0};
        }
        if (name == nullptr) {
            return {StatusCode::InvalidName, 0};
        }

        struct PendingDocument {
            Document* document;
            ~PendingDocument() { delete document; }
        } pending{new Document(nextFile, name, tick)};

        StatusCode status = folders.insertDocument(parent.c_str(), nextFile, name);
        if (status != StatusCode::Success) {
            return {status, 0};
        }
        documents[documentCount++] = pending.document;
        pending.document = nullptr;
        return {StatusCode::Success, nextFile++};
    }

    int binIndex(BinID id) const {
        for (int index = 0; index < bin.size(); ++index) {
            if (bin[index]->entry.bin == id) {
                return index;
            }
        }
        return -1;
    }

    void deleteBinRecord(int index) {
        delete bin[index];
        for (int next = index + 1; next < bin.size(); ++next) {
            bin[next - 1] = bin[next];
        }
        Recycled* unused = nullptr;
        bin.popBack(unused);
    }
};

Workspace::Workspace(VersionControl& versionControl)
    : implementation_(new Impl), versionControl_(&versionControl) {}

Workspace::~Workspace() {
    releaseDocumentHistories();
    delete implementation_;
}

void Workspace::bindContentServices(ContentServices& content) { content_ = &content; }

StatusCode Workspace::releaseDocumentHistories() {
    Impl& data = *implementation_;
    if (data.historiesReleased) {
        return StatusCode::Success;
    }

    StatusCode result = StatusCode::Success;
    for (int index = 0; index < data.documentCount; ++index) {
        StatusCode status = versionControl_->releaseHistory(*data.documents[index]);
        if (result == StatusCode::Success && status != StatusCode::Success) {
            result = status;
        }
    }
    data.historiesReleased = true;
    return result;
}

ExplorerResult Workspace::createDocument(const char* parent, const char* name, Tick tick) {
    Impl& data = *implementation_;
    if (content_ == nullptr) {
        return {StatusCode::InternalError, 0};
    }
    DynamicArray<FileID> ids;
    ids.pushBack(data.nextFile);
    ExplorerResult result = data.addDocument(data.absolutePath(parent), name, tick);
    if (result.status != StatusCode::Success) {
        return result;
    }

    Document* document = getDocumentByFileID(result.file);
    StatusCode status = versionControl_->initializeHistory(*document, tick);
    if (status != StatusCode::Success) {
        rollbackForkDestination(result.file);
        return {status, 0};
    }

    LifecycleUpdate update{content_};
    status = update.prepare(ContentLifecycleKind::Created, ids);
    if (status != StatusCode::Success) {
        update.cancel();
        versionControl_->releaseHistory(*document);
        rollbackForkDestination(result.file);
        return {status, 0};
    }
    update.publish();
    return result;
}

StatusCode Workspace::createFolder(const char* parent, const char* name) {
    Impl& data = *implementation_;
    return data.folders.createFolder(data.absolutePath(parent).c_str(), name);
}

ExplorerResult Workspace::findDocument(const char* path) const {
    const Impl& data = *implementation_;
    PathLookupResult result = data.folders.findPath(data.absolutePath(path).c_str());
    if (result.status != StatusCode::Success) {
        return {result.status, 0};
    }
    if (result.type != EntryType::Document) {
        return {StatusCode::WrongEntryType, 0};
    }
    return {StatusCode::Success, result.file};
}

string Workspace::getDocumentPath(FileID file) const {
    return implementation_->folders.documentPath(file);
}

StatusCode Workspace::openDocument(FileID file) {
    const Document* document = getDocumentByFileID(file);
    if (document == nullptr || document->isBinned()) {
        return StatusCode::NotFound;
    }
    implementation_->currentFile = file;
    return StatusCode::Success;
}

Document* Workspace::getCurrentDocument() {
    return getDocumentByFileID(implementation_->currentFile);
}

const Document* Workspace::getCurrentDocument() const {
    return getDocumentByFileID(implementation_->currentFile);
}

StatusCode Workspace::changeDirectory(const char* path) {
    Impl& data = *implementation_;
    PathLookupResult result = data.folders.findPath(data.absolutePath(path).c_str());
    if (result.status != StatusCode::Success) {
        return result.status;
    }
    if (result.type != EntryType::Folder) {
        return StatusCode::WrongEntryType;
    }
    data.currentPath.swap(result.resolvedPath);
    data.currentFolder = result.folder;
    data.currentFile = 0;
    return StatusCode::Success;
}

FolderID Workspace::getCurrentDirectory() const { return implementation_->currentFolder; }

string Workspace::getCurrentPath() const { return implementation_->currentPath; }

ExplorerListResult Workspace::listDirectory(const char* path, SortKey key, SortDirection direction) const {
    const Impl& data = *implementation_;
    string fullPath = data.currentPath;
    if (path != nullptr) {
        fullPath = data.absolutePath(path);
    }
    // FolderTree returns documents in creation order when their metadata keys tie.
    ExplorerListResult result = data.folders.listChildren(fullPath.c_str(), SortKey::Modified);
    if (result.status != StatusCode::Success) {
        return result;
    }

    for (int index = 0; index < result.entries.size(); ++index) {
        ExplorerEntry& entry = result.entries[index];
        if (entry.type == EntryType::Document) {
            const Document* document = getDocumentByFileID(entry.file);
            if (document == nullptr) {
                return {StatusCode::InternalError, {}};
            }
            entry.lines = document->getLineCount();
            entry.size = document->getSizeBytes();
            entry.modified = document->getModifiedTick();
            entry.starred = document->isStarred();
        }
    }

    // Shift only entries that come strictly after the current one, preserving ties.
    for (int index = 1; index < result.entries.size(); ++index) {
        ExplorerEntry current = result.entries[index];
        int target = index;
        while (target > 0 && comesBefore(current, result.entries[target - 1], key, direction)) {
            result.entries[target] = result.entries[target - 1];
            --target;
        }
        result.entries[target] = current;
    }
    return result;
}

PropertiesResult Workspace::getProperties(FileID file) const {
    PropertiesResult result;
    const Document* document = getDocumentByFileID(file);
    if (document == nullptr) {
        result.status = StatusCode::NotFound;
        return result;
    }
    result.file = file;
    result.name = document->getName();
    result.bytes = document->getSizeBytes();
    result.lines = document->getLineCount();
    result.created = document->getCreatedTick();
    result.modified = document->getModifiedTick();
    result.starred = document->isStarred();
    result.binned = document->isBinned();
    return result;
}

StatusCode Workspace::starDocument(FileID file) {
    Document* document = getDocumentByFileID(file);
    if (document == nullptr || document->isBinned()) {
        return StatusCode::NotFound;
    }
    if (document->isStarred()) {
        return StatusCode::AlreadyExists;
    }
    document->setStarred(true);
    return StatusCode::Success;
}

StatusCode Workspace::unstarDocument(FileID file) {
    Document* document = getDocumentByFileID(file);
    if (document == nullptr || document->isBinned() || !document->isStarred()) {
        return StatusCode::NotFound;
    }
    document->setStarred(false);
    return StatusCode::Success;
}

BinResult Workspace::moveToBin(const char* path) {
    Impl& data = *implementation_;
    PathLookupResult found = data.folders.findPath(data.absolutePath(path).c_str());
    BinResult result;
    result.status = found.status;
    if (found.status != StatusCode::Success) {
        return result;
    }
    if (found.resolvedPath == "/") {
        result.status = StatusCode::InvalidArgument;
        return result;
    }
    struct PendingBin {
        Impl::Recycled* item;
        DynamicArray<Impl::Recycled*>& bin;
        bool registered = false;

        ~PendingBin() {
            if (item != nullptr) {
                if (registered) {
                    Impl::Recycled* unused = nullptr;
                    bin.popBack(unused);
                }
                delete item;
            }
        }
    } pending{new Impl::Recycled, data.bin};

    Impl::Recycled& item = *pending.item;
    result.status = data.folders.enumerateDocumentsInSubtree(found.resolvedPath.c_str(), item.documents);
    if (result.status != StatusCode::Success) {
        return result;
    }
    for (int index = 0; index < item.documents.size(); ++index) {
        const Document* document = getDocumentByFileID(item.documents[index]);
        if (document == nullptr) {
            result.status = StatusCode::InternalError;
            return result;
        }
        if (versionControl_->hasStagedChanges(*document)) {
            result.status = StatusCode::StagedChanges;
            return result;
        }
    }
    item.entry.bin = data.nextBin;
    item.entry.type = found.type;
    item.entry.originalParentPath = parentPath(found.resolvedPath);
    item.entry.name = found.resolvedPath.substr(found.resolvedPath.find_last_of('/') + 1);
    item.entry.documentCount = item.documents.size();
    bool movingCurrentFolder = isInside(data.currentPath, found.resolvedPath);
    FolderID parentFolder = 0;
    string survivingPath;
    if (movingCurrentFolder) {
        survivingPath = item.entry.originalParentPath;
        result.status = data.folders.getParent(found.resolvedPath.c_str(), parentFolder);
        if (result.status != StatusCode::Success) {
            return result;
        }
    }

    LifecycleUpdate update{content_};
    result.status = update.prepare(ContentLifecycleKind::Binned, item.documents);
    if (result.status != StatusCode::Success) {
        return result;
    }
    data.bin.pushBack(pending.item);
    pending.registered = true;
    result = data.folders.moveToBin(found.resolvedPath.c_str(), data.nextBin);
    if (result.status != StatusCode::Success) {
        return result;
    }

    pending.item = nullptr;
    ++data.nextBin;
    for (int index = 0; index < item.documents.size(); ++index) {
        FileID file = item.documents[index];
        getDocumentByFileID(file)->setBinned(true);
        if (data.currentFile == file) {
            data.currentFile = 0;
        }
    }
    if (movingCurrentFolder) {
        data.currentPath.swap(survivingPath);
        data.currentFolder = parentFolder;
        data.currentFile = 0;
    }
    update.publish();
    return result;
}

BinListResult Workspace::listRecycleBin() const {
    BinListResult result;
    const Impl& data = *implementation_;
    for (int index = 0; index < data.bin.size(); ++index) {
        result.entries.pushBack(data.bin[index]->entry);
    }
    return result;
}

BinResult Workspace::restoreFromBin(BinID bin, const char* destination, const char* name) {
    Impl& data = *implementation_;
    int index = data.binIndex(bin);
    BinResult result;
    result.bin = bin;
    if (index < 0) {
        result.status = StatusCode::NotFound;
        return result;
    }

    const Impl::Recycled& item = *data.bin[index];
    string fullPath = data.absolutePath(destination);
    DynamicArray<string> restoredPaths;
    result = data.folders.restoreBinItem(bin, fullPath.c_str(), name, &restoredPaths);
    if (result.status != StatusCode::Success) {
        return result;
    }
    LifecycleUpdate update{content_};
    if (content_ == nullptr) {
        result.status = StatusCode::InternalError;
        return result;
    }
    result.status = content_->prepareRestore(item.documents, restoredPaths, update.prepared);
    if (result.status != StatusCode::Success) {
        return result;
    }
    result = data.folders.restoreFromBin(bin, fullPath.c_str(), name);
    if (result.status != StatusCode::Success) {
        return result;
    }
    if (item.entry.type == EntryType::Document) {
        Document* document = getDocumentByFileID(item.documents[0]);
        document->setName(result.resultingPath.substr(result.resultingPath.find_last_of('/') + 1));
    }
    for (int itemIndex = 0; itemIndex < item.documents.size(); ++itemIndex) {
        getDocumentByFileID(item.documents[itemIndex])->setBinned(false);
    }
    data.deleteBinRecord(index);
    update.publish();
    return result;
}

EmptyBinResult Workspace::emptyRecycleBin() {
    Impl& data = *implementation_;
    EmptyBinResult result;
    while (!data.bin.empty()) {
        const Impl::Recycled& item = *data.bin[0];
        LifecycleUpdate update{content_};
        result.status = update.prepare(ContentLifecycleKind::PermanentlyDeleted, item.documents);
        if (result.status != StatusCode::Success) {
            break;
        }
        DynamicArray<FileID> ids;
        result.status = data.folders.permanentlyDeleteBinItem(item.entry.bin, ids);
        if (result.status != StatusCode::Success) {
            break;
        }
        for (int index = 0; index < ids.size(); ++index) {
            int documentIndex = data.documentIndex(ids[index]);
            StatusCode released = versionControl_->releaseHistory(*data.documents[documentIndex]);
            if (released != StatusCode::Success) {
                result.status = released;
            }
            data.deleteDocument(documentIndex);
            ++result.documentsFreed;
        }
        update.publish();
        data.deleteBinRecord(0);
        ++result.itemsDeleted;
        if (result.status != StatusCode::Success) {
            break;
        }
    }
    return result;
}

ExplorerResult Workspace::createForkDestination(FileID source, const char* name, Tick tick) {
    Impl& data = *implementation_;
    string sourcePath = data.folders.documentPath(source);
    if (sourcePath.empty()) {
        return {StatusCode::NotFound, 0};
    }
    return data.addDocument(parentPath(sourcePath), name, tick);
}

StatusCode Workspace::rollbackForkDestination(FileID file) {
    Impl& data = *implementation_;
    int index = data.documentIndex(file);
    if (index < 0) {
        return StatusCode::NotFound;
    }
    string path = data.folders.documentPath(file);
    StatusCode status = data.folders.removeEntry(path.c_str());
    if (status != StatusCode::Success) {
        return status;
    }
    if (data.currentFile == file) {
        data.currentFile = 0;
    }
    data.deleteDocument(index);
    return StatusCode::Success;
}

StatusCode Workspace::enumerateLiveDocuments(DynamicArray<Document*>& output) const {
    const Impl& data = *implementation_;
    DynamicArray<Document*> live;
    for (int index = 0; index < data.documentCount; ++index) {
        if (!data.documents[index]->isBinned()) {
            live.pushBack(data.documents[index]);
        }
    }
    output.swapWith(live);
    return StatusCode::Success;
}

Document* Workspace::getDocumentByFileID(FileID file) {
    int index = implementation_->documentIndex(file);
    if (index < 0) {
        return nullptr;
    }
    return implementation_->documents[index];
}

const Document* Workspace::getDocumentByFileID(FileID file) const {
    int index = implementation_->documentIndex(file);
    if (index < 0) {
        return nullptr;
    }
    return implementation_->documents[index];
}

bool Workspace::headMayContain(FileID file,const char* token) const {
    const Document* document = getDocumentByFileID(file);
    return document && versionControl_->headMayContain(*document,token);
}

StatusCode Workspace::resetForFuzz() {
    if (content_ == nullptr) {
        return StatusCode::InternalError;
    }
    struct PendingWorkspace {
        Impl* data;
        ~PendingWorkspace() { delete data; }
    } fresh{new Impl};

    StatusCode status = content_->resetForFuzz();
    if (status != StatusCode::Success) {
        return status;
    }
    status = versionControl_->resetForFuzz();
    if (status != StatusCode::Success) {
        return status;
    }
    delete implementation_;
    implementation_ = fresh.data;
    fresh.data = nullptr;
    return StatusCode::Success;
}

} // namespace papertrail
