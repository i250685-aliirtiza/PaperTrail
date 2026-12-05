#include "../../include/search/InvertedIndex.hpp"
#include "../../include/search/Tokenizer.hpp"
#include "../../include/shared/DynamicArray.hpp"
#include "../../include/shared/HashMap.hpp"
#include <string>

using namespace std;

namespace papertrail {

    struct LineTokens {
        LineID line{ 0 };
        DynamicArray<string> tokens;
    };

    struct FileRecord {
        FileID file{ 0 };
        DynamicArray<LineTokens> lines;
    };

    struct IndexTracker {
        const InvertedIndex* owner{ nullptr };
        DynamicArray<FileRecord> files;
    };

    static DynamicArray<IndexTracker*> gTrackers;

    static IndexTracker* getTracker(const InvertedIndex* owner) {
        for (int index = 0; index < gTrackers.size(); ++index) {
            if (gTrackers[index]->owner == owner) {
                return gTrackers[index];
            }
        }
        return nullptr;
    }

    static bool containsToken(const DynamicArray<string>& list, const string& token) {
        for (int index = 0; index < list.size(); ++index) {
            if (list[index] == token) {
                return true;
            }
        }
        return false;
    }

    static bool containsPosting(const DynamicArray<Posting>& list, Posting target) {
        for (int index = 0; index < list.size(); ++index) {
            if (list[index].file == target.file && list[index].line == target.line) {
                return true;
            }
        }
        return false;
    }

    static FileRecord* findOrCreateFile(IndexTracker* tracker, FileID file) {
        for (int index = 0; index < tracker->files.size(); ++index) {
            if (tracker->files[index].file == file) {
                return &tracker->files[index];
            }
        }
        FileRecord created;
        created.file = file;
        tracker->files.pushBack(created);
        return &tracker->files[tracker->files.size() - 1];
    }

    static const FileRecord* findFile(const IndexTracker* tracker, FileID file) {
        for (int index = 0; index < tracker->files.size(); ++index) {
            if (tracker->files[index].file == file) {
                return &tracker->files[index];
            }
        }
        return nullptr;
    }

    static void setTrackedLine(IndexTracker* tracker, FileID file, LineID line, const DynamicArray<string>& tokens) {
        FileRecord* record = findOrCreateFile(tracker, file);
        for (int index = 0; index < record->lines.size(); ++index) {
            if (record->lines[index].line == line) {
                record->lines[index].tokens = tokens;
                return;
            }
        }
        LineTokens entry;
        entry.line = line;
        entry.tokens = tokens;
        record->lines.pushBack(entry);
    }

    static void removeTrackedLine(IndexTracker* tracker, FileID file, LineID line) {
        for (int fileIndex = 0; fileIndex < tracker->files.size(); ++fileIndex) {
            if (tracker->files[fileIndex].file == file) {
                DynamicArray<LineTokens>& lines = tracker->files[fileIndex].lines;
                for (int lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
                    if (lines[lineIndex].line == line) {
                        lines.removeAt(lineIndex);
                        return;
                    }
                }
                return;
            }
        }
    }

    // Creates a tracker for this index.
    InvertedIndex::InvertedIndex() {
        IndexTracker* tracker = new IndexTracker{};
        tracker->owner = this;
        try {
            gTrackers.pushBack(tracker);
        } catch (...) {
            delete tracker;
            throw;
        }
    }

    // Removes this tracker and releases the registry buffer when the last index dies.
    InvertedIndex::~InvertedIndex() {
        for (int index = 0; index < gTrackers.size(); ++index) {
            if (gTrackers[index]->owner == this) {
                delete gTrackers[index];
                gTrackers.removeAt(index);
                break;
            }
        }
        if (gTrackers.empty()) {
            DynamicArray<IndexTracker*> empty;
            gTrackers.swapWith(empty);
        }
    }

    // Preserve the tree shape and tracker while preparing an atomic update.
    void InvertedIndex::cloneFrom(const InvertedIndex& source) {
        if (this == &source) return;
        tree_.cloneFrom(source.tree_);
        getTracker(this)->files = getTracker(&source)->files;
    }

    StatusCode InvertedIndex::applyInsertLine(FileID file, LineID line, const char* text) {
        if (file == 0 || line == 0 || text == nullptr) {
            return StatusCode::InvalidArgument;
        }

        DynamicArray<string> rawTokens;
        StatusCode status = Tokenizer::tokenizeLine(text, rawTokens);
        if (status != StatusCode::Success) {
            return status;
        }

        DynamicArray<string> uniqueLineTokens;
        status = Tokenizer::uniqueTokens(rawTokens, uniqueLineTokens);
        if (status != StatusCode::Success) {
            return status;
        }

        Posting posting{ file, line };
        for (int index = 0; index < uniqueLineTokens.size(); ++index) {
            status = tree_.insert(uniqueLineTokens[index].c_str(), posting);
            if (status != StatusCode::Success && status != StatusCode::AlreadyExists) {
                return status;
            }
        }

        IndexTracker* tracker = getTracker(this);
        if (tracker != nullptr) {
            setTrackedLine(tracker, file, line, uniqueLineTokens);
        }
        return StatusCode::Success;
    }

    StatusCode InvertedIndex::applyDeleteLine(FileID file, LineID line, const char* text) {
        if (file == 0 || line == 0 || text == nullptr) {
            return StatusCode::InvalidArgument;
        }

        DynamicArray<string> rawTokens;
        StatusCode status = Tokenizer::tokenizeLine(text, rawTokens);
        if (status != StatusCode::Success) {
            return status;
        }

        DynamicArray<string> uniqueLineTokens;
        status = Tokenizer::uniqueTokens(rawTokens, uniqueLineTokens);
        if (status != StatusCode::Success) {
            return status;
        }

        Posting posting{ file, line };
        for (int index = 0; index < uniqueLineTokens.size(); ++index) {
            status = tree_.remove(uniqueLineTokens[index].c_str(), posting);
            if (status != StatusCode::Success && status != StatusCode::NotFound) {
                return status;
            }
        }

        IndexTracker* tracker = getTracker(this);
        if (tracker != nullptr) {
            removeTrackedLine(tracker, file, line);
        }
        return StatusCode::Success;
    }

    StatusCode InvertedIndex::applyEditLine(FileID file, LineID line, const char* oldText, const char* newText) {
        if (file == 0 || line == 0 || oldText == nullptr || newText == nullptr) {
            return StatusCode::InvalidArgument;
        }

        DynamicArray<string> oldRaw;
        StatusCode status = Tokenizer::tokenizeLine(oldText, oldRaw);
        if (status != StatusCode::Success) {
            return status;
        }

        DynamicArray<string> newRaw;
        status = Tokenizer::tokenizeLine(newText, newRaw);
        if (status != StatusCode::Success) {
            return status;
        }

        DynamicArray<string> oldTokens;
        DynamicArray<string> newTokens;
        Tokenizer::uniqueTokens(oldRaw, oldTokens);
        Tokenizer::uniqueTokens(newRaw, newTokens);

        Posting posting{ file, line };

        for (int index = 0; index < oldTokens.size(); ++index) {
            if (!containsToken(newTokens, oldTokens[index])) {
                status = tree_.remove(oldTokens[index].c_str(), posting);
                if (status != StatusCode::Success && status != StatusCode::NotFound) {
                    return status;
                }
            }
        }

        for (int index = 0; index < newTokens.size(); ++index) {
            if (!containsToken(oldTokens, newTokens[index])) {
                status = tree_.insert(newTokens[index].c_str(), posting);
                if (status != StatusCode::Success && status != StatusCode::AlreadyExists) {
                    return status;
                }
            }
        }

        IndexTracker* tracker = getTracker(this);
        if (tracker != nullptr) {
            setTrackedLine(tracker, file, line, newTokens);
        }
        return StatusCode::Success;
    }

    StatusCode InvertedIndex::copyDocumentPostings(FileID source, FileID destination) {
        if (source == 0 || destination == 0) {
            return StatusCode::InvalidArgument;
        }
        if (source == destination) {
            return StatusCode::Success;
        }

        IndexTracker* tracker = getTracker(this);
        if (tracker == nullptr) {
            return StatusCode::InternalError;
        }

        const FileRecord* sourceRecord = findFile(tracker, source);
        if (sourceRecord == nullptr) {
            return StatusCode::Success;
        }

        DynamicArray<LineTokens> copiedLines = sourceRecord->lines;
        for (int lineIndex = 0; lineIndex < copiedLines.size(); ++lineIndex) {
            LineID line = copiedLines[lineIndex].line;
            const DynamicArray<string>& tokens = copiedLines[lineIndex].tokens;
            Posting destPosting{ destination, line };

            for (int tokenIndex = 0; tokenIndex < tokens.size(); ++tokenIndex) {
                StatusCode status = tree_.insert(tokens[tokenIndex].c_str(), destPosting);
                if (status != StatusCode::Success && status != StatusCode::AlreadyExists) {
                    return status;
                }
            }
            setTrackedLine(tracker, destination, line, tokens);
        }

        return StatusCode::Success;
    }

    StatusCode InvertedIndex::purgeDocumentPostings(FileID file) {
        if (file == 0) {
            return StatusCode::InvalidArgument;
        }

        IndexTracker* tracker = getTracker(this);
        if (tracker == nullptr) {
            return StatusCode::InternalError;
        }

        for (int fileIndex = 0; fileIndex < tracker->files.size(); ++fileIndex) {
            if (tracker->files[fileIndex].file == file) {
                const DynamicArray<LineTokens>& lines = tracker->files[fileIndex].lines;
                for (int lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
                    LineID line = lines[lineIndex].line;
                    const DynamicArray<string>& tokens = lines[lineIndex].tokens;
                    Posting posting{ file, line };

                    for (int tokenIndex = 0; tokenIndex < tokens.size(); ++tokenIndex) {
                        StatusCode status = tree_.remove(tokens[tokenIndex].c_str(), posting);
                        if (status != StatusCode::Success && status != StatusCode::NotFound) {
                            return status;
                        }
                    }
                }
                tracker->files.removeAt(fileIndex);
                return StatusCode::Success;
            }
        }

        return StatusCode::Success;
    }

    PostingResult InvertedIndex::searchExact(const char* token) const {
        PostingResult result{};
        string normalized;
        if (!Tokenizer::normalize(token, normalized)) {
            result.status = StatusCode::InvalidArgument;
            return result;
        }
        return tree_.findExact(normalized.c_str());
    }

    PostingResult InvertedIndex::searchPrefix(const char* prefix) const {
        PostingResult result{};
        string normalized;
        if (!Tokenizer::normalize(prefix, normalized)) {
            result.status = StatusCode::InvalidArgument;
            return result;
        }
        return tree_.scanPrefix(normalized.c_str());
    }

    size_t InvertedIndex::postingCount() const { return tree_.postingCount(); }

    DiagnosticResult InvertedIndex::validateIndex() const {
        DiagnosticResult diag = tree_.validate();
        if (diag.status != StatusCode::Success) {
            return diag;
        }

        const IndexTracker* tracker = getTracker(this);
        if (tracker != nullptr) {
            for (int f = 0; f < tracker->files.size(); ++f) {
                FileID file = tracker->files[f].file;
                const DynamicArray<LineTokens>& lines = tracker->files[f].lines;
                for (int l = 0; l < lines.size(); ++l) {
                    Posting expected{ file, lines[l].line };
                    const DynamicArray<string>& tokens = lines[l].tokens;
                    for (int t = 0; t < tokens.size(); ++t) {
                        PostingResult found = tree_.findExact(tokens[t].c_str());
                        if (found.status != StatusCode::Success || !containsPosting(found.postings, expected)) {
                            diag.status = StatusCode::InternalError;
                            diag.details = "InvertedIndex tracker out of sync with BPlusTree postings.";
                            return diag;
                        }
                    }
                }
            }
        }

        diag.status = StatusCode::Success;
        diag.details = "InvertedIndex invariants verified.";
        return diag;
    }

} 
