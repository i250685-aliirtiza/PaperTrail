#include "../../include/search/Similarity.hpp"
#include "../../include/search/Tokenizer.hpp"
#include "../../include/search/BloomFilter.hpp"
#include "../../include/search/MinHeap.hpp"
#include "../../include/shared/HashMap.hpp"
#include "../../include/shared/DynamicArray.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/OrderStatisticAVL.hpp"
#include <string>

using namespace std;

namespace papertrail {

    struct DocumentShingles {
        FileID id{0};
        DynamicArray<string> shingles;
        HashMap<string, bool> exact;
        BloomFilter bloom{0, 7};
    };

    struct SimilarityMinCompare {
        bool operator()(const SimilarityResult& a, const SimilarityResult& b) const {
            if (a.score != b.score) {
                return a.score < b.score;
            }
            if (a.first != b.first) {
                return a.first > b.first;
            }
            return a.second > b.second;
        }
    };

    // Collect distinct three-token shingles across line boundaries.
    static StatusCode extractShingles(const Document* doc, DocumentShingles& entry) {
        if (!doc || doc->isBinned()) return StatusCode::NotFound;
        entry.id = doc->getFileID();
        DynamicArray<string> lines, tokens;
        for (int pos = 1; pos <= doc->getLineCount(); ++pos) {
            LineData line;
            if (!doc->getText().getByPosition(pos, line)) return StatusCode::InternalError;
            lines.pushBack(line.text);
        }
        StatusCode status = Tokenizer::tokenizeDocument(lines, tokens);
        if (status != StatusCode::Success) return status;
        for (int i = 0; i + 2 < tokens.size(); ++i) {
            string shingle = tokens[i] + " " + tokens[i + 1] + " " + tokens[i + 2];
            if (entry.exact.insert(shingle, true)) entry.shingles.pushBack(shingle);
        }
        entry.bloom = BloomFilter(static_cast<size_t>(entry.shingles.size()) * 10, 7);
        for (int i = 0; i < entry.shingles.size(); ++i)
            entry.bloom.add(entry.shingles[i].c_str());
        return StatusCode::Success;
    }

    // Count the fraction of A's distinct shingles found in B.
    static double containment(const DocumentShingles& a, const DocumentShingles& b, bool exact) {
        if (a.shingles.empty() || b.shingles.empty()) return 0.0;
        size_t matches = 0;
        for (int i = 0; i < a.shingles.size(); ++i) {
            const string& shingle = a.shingles[i];
            if (exact ? b.exact.contains(shingle) : b.bloom.possiblyContains(shingle.c_str())) ++matches;
        }
        return static_cast<double>(matches) / a.shingles.size();
    }

    static double pairScore(const DocumentShingles& a, const DocumentShingles& b, bool exact) {
        double ab = containment(a, b, exact);
        double ba = containment(b, a, exact);
        return ab > ba ? ab : ba;
    }

    Similarity::Similarity(const Workspace& workspace) : workspace_(&workspace) {}

    double Similarity::compare(FileID first, FileID second) const {
        if (!workspace_) return 0.0;
        DocumentShingles a, b;
        if (extractShingles(workspace_->getDocumentByFileID(first), a) != StatusCode::Success ||
            extractShingles(workspace_->getDocumentByFileID(second), b) != StatusCode::Success) return 0.0;
        return pairScore(a, b, false);
    }

    SimilarityListResult Similarity::findSimilarPairs(size_t limit) const {
        SimilarityListResult result{};
        if (!workspace_) { result.status = StatusCode::InternalError; return result; }
        if (limit == 0) return result;
        DynamicArray<Document*> liveDocs;
        result.status = workspace_->enumerateLiveDocuments(liveDocs);
        if (result.status != StatusCode::Success) return result;
        // The workspace limit is 50 documents. Sort pointers by FileID for stable ties.
        for (int i = 1; i < liveDocs.size(); ++i) {
            Document* item = liveDocs[i];
            int j = i;
            while (j > 0 && liveDocs[j-1]->getFileID() > item->getFileID()) {
                liveDocs[j] = liveDocs[j-1]; --j;
            }
            liveDocs[j] = item;
        }
        DocumentShingles entries[50];
        int count = 0;
        for (int i = 0; i < liveDocs.size(); ++i) {
            result.status = extractShingles(liveDocs[i], entries[count]);
            if (result.status != StatusCode::Success) return result;
            ++count;
        }
        if (limit > 1225) limit = 1225;
        MinHeap<SimilarityResult, SimilarityMinCompare> heap(limit);
        for (int i = 0; i < count; ++i) {
            if (entries[i].shingles.empty()) continue;
            for (int j = i + 1; j < count; ++j) {
                if (entries[j].shingles.empty()) continue;
                SimilarityResult candidate{};
                candidate.first = entries[i].id;
                candidate.second = entries[j].id;
                candidate.score = pairScore(entries[i], entries[j], false);
                candidate.exactScore = pairScore(entries[i], entries[j], true);
                heap.offer(candidate, SimilarityMinCompare{});
            }
        }
        DynamicArray<SimilarityResult> ascending;
        SimilarityResult item;
        while (heap.removeMinimum(item)) ascending.pushBack(item);
        for (int i = ascending.size(); i > 0; --i) result.pairs.pushBack(ascending[i-1]);
        return result;
    }
}
