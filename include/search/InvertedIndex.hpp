#pragma once
#include "BPlusTree.hpp"
namespace papertrail {
class InvertedIndex { public: InvertedIndex(); ~InvertedIndex(); InvertedIndex(const InvertedIndex&) = delete; InvertedIndex& operator=(const InvertedIndex&) = delete;
    StatusCode applyInsertLine(FileID,LineID,const char* text);
    StatusCode applyDeleteLine(FileID,LineID,const char* text);
    StatusCode applyEditLine(FileID,LineID,const char* oldText,const char* newText);
    StatusCode copyDocumentPostings(FileID source,FileID destination);
    StatusCode purgeDocumentPostings(FileID);
    PostingResult searchExact(const char* token) const;
    PostingResult searchPrefix(const char* prefix) const;
    DiagnosticResult validateIndex() const;
    void cloneFrom(const InvertedIndex& source);
    std::size_t postingCount() const;
private: BPlusTree tree_;
};
}
