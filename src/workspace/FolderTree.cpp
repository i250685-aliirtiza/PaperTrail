#include "../../include/workspace/FolderTree.hpp"
#include "../../include/shared/StableSort.hpp"
#include <string>

namespace papertrail {

using namespace std;

struct FolderTree::Node {
    string name;
    string path;
    EntryType type;
    Node* parent;
    FolderID folder;
    FileID file;
    uint64_t creationOrder;
    DynamicArray<Node*> children;

    struct Owner {
        Node* node;
        ~Owner() { delete node; }
    };

    struct IndexedPath {
        Node* node;
        string path;
    };

    Node(const char* entryName, EntryType entryType, Node* parentNode,
         FolderID folderId, FileID fileId, uint64_t order)
        : name(entryName), type(entryType), parent(parentNode), folder(folderId), file(fileId),
          creationOrder(order) {}

    ~Node() {
        for (int index = 0; index < children.size(); ++index) {
            delete children[index];
        }
    }

    Node* findChild(const string& childName) const {
        for (int index = 0; index < children.size(); ++index) {
            if (children[index]->name == childName) {
                return children[index];
            }
        }
        return nullptr;
    }

    string childPath(const string& childName) const {
        if (path == "/") {
            return path + childName;
        }
        return path + '/' + childName;
    }

    void collectPaths(const string& newPath, DynamicArray<IndexedPath>& paths) {
        paths.pushBack({this, newPath});
        for (int index = 0; index < children.size(); ++index) {
            Node* child = children[index];
            child->collectPaths(newPath + '/' + child->name, paths);
        }
    }

    void removeFromIndex(HashMap<string, Node*>& paths) const {
        paths.erase(path);
        for (int index = 0; index < children.size(); ++index) {
            children[index]->removeFromIndex(paths);
        }
    }

    bool validatePaths(const HashMap<string, Node*>& paths, int& count) const {
        string expected = "/";
        if (parent != nullptr) {
            expected = parent->childPath(name);
        }
        Node* indexed = nullptr;
        if (path != expected || !paths.find(path, indexed) || indexed != this) {
            return false;
        }
        ++count;
        for (int index = 0; index < children.size(); ++index) {
            if (!children[index]->validatePaths(paths, count)) {
                return false;
            }
        }
        return true;
    }

    void collectDocumentIds(DynamicArray<FileID>& output) const {
        if (type == EntryType::Document) {
            output.pushBack(file);
            return;
        }

        for (int index = 0; index < children.size(); ++index) {
            children[index]->collectDocumentIds(output);
        }
    }

    Node* findFolder(FolderID id) {
        if (folder == id) {
            return this;
        }
        for (int index = 0; index < children.size(); ++index) {
            Node* found = children[index]->findFolder(id);
            if (found != nullptr) {
                return found;
            }
        }
        return nullptr;
    }

    const Node* findDocument(FileID id) const {
        if (type == EntryType::Document) {
            if (file == id) {
                return this;
            }
            return nullptr;
        }
        for (int index = 0; index < children.size(); ++index) {
            const Node* found = children[index]->findDocument(id);
            if (found != nullptr) {
                return found;
            }
        }
        return nullptr;
    }

    void detachChild(Node* child) {
        int index = 0;
        while (children[index] != child) {
            ++index;
        }
        children.removeAt(index);
        child->parent = nullptr;
    }

    const char* validateSubtree(const Node* expectedParent) const;
};

struct FolderTree::BinItem {
    BinID id;
    FolderID originalParent;
    Node* node;
    BinItem* next;
};

namespace {

bool validName(const string& name) {
    if (name.empty() || name.size() > 32 || name == "." || name == "..") {
        return false;
    }
    for (char character : name) {
        bool letter = (character >= 'A' && character <= 'Z') ||
                      (character >= 'a' && character <= 'z');
        bool digit = character >= '0' && character <= '9';
        if (!letter && !digit && character != '.' && character != '_' && character != '-') {
            return false;
        }
    }
    return true;
}

char lowerAscii(char character) {
    if (character >= 'A' && character <= 'Z') {
        return static_cast<char>(character - 'A' + 'a');
    }
    return character;
}

int compareNames(const char* first, const char* second) {
    while (*first != '\0' && lowerAscii(*first) == lowerAscii(*second)) {
        ++first;
        ++second;
    }
    return lowerAscii(*first) - lowerAscii(*second);
}

const char* extension(const string& name) {
    if (name.find_last_of('.') == string::npos) {
        return "";
    }
    int dot = static_cast<int>(name.find_last_of('.'));
    return name.c_str() + dot + 1;
}

string restoredName(const string& name, int attempt) {
    string suffix;
    if (attempt <= 3) {
        for (int count = 0; count < attempt; ++count) {
            suffix += "_restored";
        }
    } else {
        suffix = "_restored" + to_string(attempt);
    }

    int room = 32 - static_cast<int>(suffix.size());
    string base = name;
    string ending;
    if (name.find_last_of('.') != string::npos) {
        int dot = static_cast<int>(name.find_last_of('.'));
        base = name.substr(0, dot);
        ending = name.substr(dot, room);
    }
    return base.substr(0, room - static_cast<int>(ending.size())) + suffix + ending;
}

} //namespace

const char* FolderTree::Node::validateSubtree(const Node* expectedParent) const {
    if (parent != expectedParent) {
        return "Incorrect parent pointer";
    }
    if (creationOrder != 0 && !validName(name)) {
        return "Invalid entry name";
    }
    if (type == EntryType::Document) {
        if (file == 0 || folder != 0 || !children.empty()) {
            return "Invalid document node";
        }
        return nullptr;
    }
    if (type != EntryType::Folder || folder == 0 || file != 0) {
        return "Invalid folder node";
    }

    uint64_t previousOrder = 0;
    for (int index = 0; index < children.size(); ++index) {
        const Node* child = children[index];
        if (child == nullptr || child->creationOrder <= previousOrder) {
            return "Invalid child or creation order";
        }
        if (findChild(child->name) != child) {
            return "Duplicate child name";
        }
        const char* problem = child->validateSubtree(this);
        if (problem != nullptr) {
            return problem;
        }
        previousOrder = child->creationOrder;
    }
    return nullptr;
}

FolderTree::FolderTree() {
    Node::Owner root{new Node("", EntryType::Folder, nullptr, 1, 0, 0)};
    root.node->path = "/";
    pathLookup_.insert(root.node->path, root.node);
    root_ = root.node;
    root.node = nullptr;
}

FolderTree::~FolderTree() {
    delete root_;
    while (binHead_ != nullptr) {
        BinItem* item = binHead_;
        binHead_ = item->next;
        delete item->node;
        delete item;
    }
}

FolderTree::Node* FolderTree::resolvePath(const char* path, StatusCode& status) const {
    if (path == nullptr || *path == '\0') {
        status = StatusCode::InvalidArgument;
        return nullptr;
    }

    Node* indexed = nullptr;
    //try the full path first, walk it for things like . and ..
    if (*path == '/' && pathLookup_.find(path, indexed)) {
        status = StatusCode::Success;
        return indexed;
    }

    //workspace already added the current folder so start at root
    Node* current = root_;
    while (*path != '\0') {
        if (current->type != EntryType::Folder) {
            status = StatusCode::WrongEntryType;
            return nullptr;
        }
        if (*path == '/') {
            ++path;
            continue;
        }

        string name;
        while (*path != '\0' && *path != '/') {
            name += *path;
            ++path;
        }

        if (name == "..") {
            if (current->parent != nullptr) {
                current = current->parent;
            }
        } else if (name != ".") {
            if (!pathLookup_.find(current->childPath(name), indexed)) {
                status = StatusCode::NotFound;
                return nullptr;
            }
            current = indexed;
        }
    }
    status = StatusCode::Success;
    return current;
}

PathLookupResult FolderTree::findPath(const char* path) const {
    PathLookupResult result;
    const Node* node = resolvePath(path, result.status);
    if (node != nullptr) {
        result.type = node->type;
        result.file = node->file;
        result.folder = node->folder;
        result.resolvedPath = node->path;
    }
    return result;
}

string FolderTree::documentPath(FileID file) const {
    const Node* node = root_->findDocument(file);
    if (node == nullptr) {
        return "";
    }
    return node->path;
}

bool FolderTree::attachSubtree(Node* node, Node* parent, const string& path) {
    DynamicArray<Node::IndexedPath> entries;
    node->collectPaths(path, entries);

    //if attach fails, remove the paths we just added
    struct PendingPaths {
        HashMap<string, Node*>& lookup;
        const DynamicArray<Node::IndexedPath>& entries;
        int count = 0;

        ~PendingPaths() {
            for (int index = 0; index < count; ++index) {
                lookup.erase(entries[index].path);
            }
        }
    } pending{pathLookup_, entries};

    for (int index = 0; index < entries.size(); ++index) {
        const Node::IndexedPath& entry = entries[index];
        if (pathLookup_.contains(entry.path)) {
            return false;
        }
        ++pending.count;
        pathLookup_.insert(entry.path, entry.node);
    }

    parent->children.pushBack(node);
    int index = parent->children.size() - 1;
    while (index > 0 && parent->children[index - 1]->creationOrder > node->creationOrder) {
        parent->children[index] = parent->children[index - 1];
        --index;
    }
    parent->children[index] = node;
    node->parent = parent;

    pending.count = 0;
    for (int pathIndex = 0; pathIndex < entries.size(); ++pathIndex) {
        Node::IndexedPath& entry = entries[pathIndex];
        entry.node->path.swap(entry.path);
    }
    return true;
}

StatusCode FolderTree::addEntry(const char* parentPath, const char* name,
                                EntryType type, FileID file) {
    if (name == nullptr || !validName(name)) {
        return StatusCode::InvalidName;
    }

    StatusCode status;
    Node* parent = resolvePath(parentPath, status);
    if (parent == nullptr) {
        return status;
    }
    if (parent->type != EntryType::Folder) {
        return StatusCode::WrongEntryType;
    }
    string path = parent->childPath(name);
    if (pathLookup_.contains(path)) {
        return StatusCode::AlreadyExists;
    }

    FolderID folder = 0;
    if (type == EntryType::Folder) {
        folder = nextFolder_;
    }
    //keep the new node here until its added to the parent
    Node::Owner pending{new Node(name, type, nullptr, folder, file, nextCreationOrder_)};
    if (!attachSubtree(pending.node, parent, path)) {
        return StatusCode::AlreadyExists;
    }
    pending.node = nullptr;
    ++nextCreationOrder_;
    if (type == EntryType::Folder) {
        ++nextFolder_;
    }
    return StatusCode::Success;
}

StatusCode FolderTree::createFolder(const char* parent, const char* name) {
    return addEntry(parent, name, EntryType::Folder, 0);
}

StatusCode FolderTree::insertDocument(const char* parent, FileID file, const char* name) {
    if (file == 0) {
        return StatusCode::InvalidArgument;
    }
    return addEntry(parent, name, EntryType::Document, file);
}

StatusCode FolderTree::removeEntry(const char* path) {
    StatusCode status;
    Node* node = resolvePath(path, status);
    if (node == nullptr) {
        return status;
    }
    if (node == root_) {
        return StatusCode::InvalidArgument;
    }

    node->removeFromIndex(pathLookup_);
    node->parent->detachChild(node);
    delete node;
    return StatusCode::Success;
}

StatusCode FolderTree::enumerateDocumentsInSubtree(const char* path, DynamicArray<FileID>& output) const {
    StatusCode status;
    const Node* start = resolvePath(path, status);
    if (start == nullptr) {
        return status;
    }

    DynamicArray<FileID> documentIds;
    start->collectDocumentIds(documentIds);
    output.swapWith(documentIds);
    return StatusCode::Success;
}

StatusCode FolderTree::getParent(const char* path, FolderID& output) const {
    StatusCode status;
    const Node* node = resolvePath(path, status);
    if (node == nullptr) {
        return status;
    }
    if (node->parent == nullptr) {
        return StatusCode::NotFound;
    }
    output = node->parent->folder;
    return StatusCode::Success;
}

ExplorerListResult FolderTree::listChildren(const char* path, SortKey key,
                                            SortDirection direction) const {
    ExplorerListResult result;
    const Node* folder = resolvePath(path, result.status);
    if (folder == nullptr) {
        return result;
    }
    if (folder->type != EntryType::Folder) {
        result.status = StatusCode::WrongEntryType;
        return result;
    }

    int count = folder->children.size();
    if (count == 0) {
        return result;
    }
    //sort the copy so the children stay in creation order
    struct Listing {
        Node** nodes;
        ~Listing() { delete[] nodes; }
    } listing{new Node*[count]};
    for (int index = 0; index < count; ++index) {
        listing.nodes[index] = folder->children[index];
    }

    struct ChildComparator {
        SortKey key;
        SortDirection direction;

        bool operator()(const Node* first, const Node* second) const {
            if (first->type != second->type) {
                return first->type == EntryType::Folder;
            }
            if (first->type == EntryType::Folder) {
                return compareNames(first->name.c_str(), second->name.c_str()) < 0;
            }

            //workspace fills in size and modified time later
            int order = 0;
            if (key == SortKey::Name) {
                order = compareNames(first->name.c_str(), second->name.c_str());
            } else if (key == SortKey::Extension) {
                order = compareNames(extension(first->name), extension(second->name));
            }

            if (direction == SortDirection::Descending) {
                return order > 0;
            }
            return order < 0;
        }
    };

    ChildComparator comesBefore{key, direction};
    StableSort<Node*, ChildComparator>::sort(listing.nodes, count, comesBefore);

    result.entries.reserve(count);
    for (int index = 0; index < count; ++index) {
        const Node* child = listing.nodes[index];
        ExplorerEntry entry;
        entry.type = child->type;
        entry.folder = child->folder;
        entry.file = child->file;
        entry.name = child->name;
        result.entries.pushBack(entry);
    }
    return result;
}

FolderTree::BinItem** FolderTree::findBinItem(BinID bin) {
    //get the slot to change when unlinking, head or previous next
    BinItem** link = &binHead_;
    while (*link != nullptr && (*link)->id != bin) {
        link = &(*link)->next;
    }
    return link;
}

BinResult FolderTree::moveToBin(const char* path, BinID bin) {
    BinResult result;
    result.bin = bin;
    if (bin == 0 || bin <= lastBinId_) {
        result.status = StatusCode::InvalidArgument;
        return result;
    }

    Node* node = resolvePath(path, result.status);
    if (node == nullptr) {
        return result;
    }
    if (node == root_) {
        result.status = StatusCode::InvalidArgument;
        return result;
    }

    result.resultingPath = node->path;
    Node* parent = node->parent;
    BinItem* item = new BinItem{bin, parent->folder, node, binHead_};
    node->removeFromIndex(pathLookup_);
    parent->detachChild(node);
    binHead_ = item;
    lastBinId_ = bin;
    return result;
}

BinResult FolderTree::restoreFromBin(BinID bin, const char* destination, const char* name) {
    return restoreBinItem(bin, destination, name, nullptr);
}

BinResult FolderTree::restoreBinItem(BinID bin, const char* destination, const char* name,
                                    DynamicArray<string>* previewPaths) {
    BinResult result;
    result.bin = bin;
    BinItem** link = findBinItem(bin);
    BinItem* item = *link;
    if (item == nullptr) {
        result.status = StatusCode::NotFound;
        return result;
    }

    Node* parent = nullptr;
    if (destination == nullptr || *destination == '\0') {
        parent = root_->findFolder(item->originalParent);
        if (parent == nullptr) {
            parent = root_;
            result.originalParentMissing = true;
        }
    } else {
        parent = resolvePath(destination, result.status);
        if (parent == nullptr) {
            return result;
        }
        if (parent->type != EntryType::Folder) {
            result.status = StatusCode::WrongEntryType;
            return result;
        }
    }

    Node* node = item->node;
    string requestedName = node->name;
    if (name != nullptr && *name != '\0') {
        requestedName = name;
        if (!validName(requestedName)) {
            result.status = StatusCode::InvalidName;
            return result;
        }
    }

    string newName = requestedName;
    string newPath = parent->childPath(newName);
    int attempt = 1;
    while (pathLookup_.contains(newPath)) {
        result.nameCollisionResolved = true;
        newName = restoredName(requestedName, attempt);
        newPath = parent->childPath(newName);
        ++attempt;
    }

    result.resultingPath = newPath;
    if (previewPaths != nullptr) {
        //get the new paths for the graphs before restoring the folder
        DynamicArray<Node::IndexedPath> paths;
        node->collectPaths(newPath, paths);
        for (int index = 0; index < paths.size(); ++index) {
            if (paths[index].node->type == EntryType::Document) {
                previewPaths->pushBack(paths[index].path);
            }
        }
        return result;
    }
    if (!attachSubtree(node, parent, newPath)) {
        result.status = StatusCode::AlreadyExists;
        result.resultingPath.clear();
        return result;
    }
    node->name.swap(newName);
    *link = item->next;
    delete item;
    return result;
}

StatusCode FolderTree::permanentlyDeleteBinItem(BinID bin, DynamicArray<FileID>& deletedDocuments) {
    BinItem** link = findBinItem(bin);
    BinItem* item = *link;
    if (item == nullptr) {
        return StatusCode::NotFound;
    }

    DynamicArray<FileID> documentIds;
    item->node->collectDocumentIds(documentIds);
    deletedDocuments.swapWith(documentIds);
    *link = item->next;
    delete item->node;
    delete item;
    return StatusCode::Success;
}

DiagnosticResult FolderTree::validate() const {
    if (root_ == nullptr || root_->type != EntryType::Folder || root_->folder != 1 ||
        !root_->name.empty() || root_->creationOrder != 0) {
        return {StatusCode::InternalError, "Invalid root folder"};
    }
    const char* problem = root_->validateSubtree(nullptr);
    if (problem != nullptr) {
        return {StatusCode::InternalError, problem};
    }
    int indexedCount = 0;
    if (!root_->validatePaths(pathLookup_, indexedCount) ||
        pathLookup_.size() != static_cast<unsigned int>(indexedCount)) {
        return {StatusCode::InternalError, "Invalid folder path index"};
    }

    BinID previousId = 0;
    for (const BinItem* item = binHead_; item != nullptr; item = item->next) {
        if (item->id == 0 || item->id > lastBinId_ ||
            (previousId != 0 && item->id >= previousId) || item->originalParent == 0 ||
            item->node == nullptr || item->node->creationOrder == 0) {
            return {StatusCode::InternalError, "Invalid recycle bin record"};
        }
        problem = item->node->validateSubtree(nullptr);
        if (problem != nullptr) {
            return {StatusCode::InternalError, problem};
        }
        previousId = item->id;
    }
    return {StatusCode::Success, ""};
}

} //namespace papertrail
