#pragma once
#include "../shared/Results.hpp"
#include "../shared/HashMap.hpp"

namespace papertrail {

class FolderTree {
public:
    FolderTree();
    ~FolderTree();
    FolderTree(const FolderTree&) = delete;
    FolderTree& operator=(const FolderTree&) = delete;
    FolderTree(FolderTree&&) = delete;
    FolderTree& operator=(FolderTree&&) = delete;

    // Returns the entry type, its stable ID, and its canonical path.
    PathLookupResult findPath(const char* path) const;
    StatusCode createFolder(const char* parent, const char* name);
    StatusCode insertDocument(const char* parent, FileID file, const char* name);
    StatusCode removeEntry(const char* path);
    // Replaces output with document IDs in depth-first order on success.
    StatusCode enumerateDocumentsInSubtree(const char* path, DynamicArray<FileID>& output) const;
    StatusCode getParent(const char* path, FolderID& output) const;
    ExplorerListResult listChildren(const char* path, SortKey key = SortKey::Name,
                                    SortDirection direction = SortDirection::Ascending) const;
    BinResult moveToBin(const char* path, BinID bin);
    // A null or empty destination/name uses the original parent/name.
    BinResult restoreFromBin(BinID bin, const char* destination, const char* name);
    // Deletes a bin item and reports its document IDs before Workspace frees them.
    StatusCode permanentlyDeleteBinItem(BinID bin, DynamicArray<FileID>& deletedDocuments);
    DiagnosticResult validate() const;

private:
    friend class Workspace;
    struct Node;
    struct BinItem;
    Node* resolvePath(const char* path, StatusCode& status) const;
    StatusCode addEntry(const char* parent, const char* name, EntryType type, FileID file);
    bool attachSubtree(Node* node, Node* parent, const std::string& path);
    BinItem** findBinItem(BinID bin);
    std::string documentPath(FileID file) const;
    BinResult restoreBinItem(BinID bin, const char* destination, const char* name,
                             DynamicArray<std::string>* previewPaths);

    Node* root_ = nullptr;
    HashMap<std::string, Node*> pathLookup_;
    FolderID nextFolder_ = 2;
    std::uint64_t nextCreationOrder_ = 1;
    BinItem* binHead_ = nullptr;
    BinID lastBinId_ = 0;
};

} // namespace papertrail
