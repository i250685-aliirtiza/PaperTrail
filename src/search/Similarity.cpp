#include "../../include/search/Similarity.hpp"
#include "../../include/search/Tokenizer.hpp"
#include "../../include/search/MinHeap.hpp"
#include "../../include/shared/HashMap.hpp"
#include "../../include/shared/DynamicArray.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/OrderStatisticAVL.hpp"
#include <string>

using namespace std;

namespace papertrail {

    struct DocumentTokenSet {
        FileID id{ 0 };
        DynamicArray<string> tokens;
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

    static StatusCode extractDocumentUniqueTokens(const Document* doc, DynamicArray<string>& outTokens) {
        outTokens.clear();
        if (doc == nullptr || doc->isBinned()) {
            return StatusCode::NotFound;
        }

        const OrderStatisticAVL& tree = doc->getText();
        size_t count = tree.lineCount();

        DynamicArray<string> lines;
        lines.reserve(count);

        for (size_t pos = 1; pos <= count; ++pos) {
            LineData lineData{};
            if (tree.getByPosition(pos, lineData)) {
                lines.pushBack(lineData.text);
            }
        }

        DynamicArray<string> rawTokens;
        StatusCode status = Tokenizer::tokenizeDocument(lines, rawTokens);
        if (status != StatusCode::Success) {
            return status;
        }

        return Tokenizer::uniqueTokens(rawTokens, outTokens);
    }

    static double computeJaccardFromSets(
        const DynamicArray<string>& tokensA,
        const HashMap<string, bool>& setA,
        const DynamicArray<string>& tokensB
    ) {
        if (tokensA.empty() || tokensB.empty()) {
            return 0.0;
        }

        size_t intersection = 0;
        for (size_t index = 0; index < tokensB.size(); ++index) {
            if (setA.contains(tokensB[index])) {
                ++intersection;
            }
        }

        if (intersection == 0) {
            return 0.0;
        }

        size_t unionCount = tokensA.size() + tokensB.size() - intersection;
        return static_cast<double>(intersection) / static_cast<double>(unionCount);
    }

    Similarity::Similarity(const Workspace& workspace) : workspace_(&workspace) {}

    double Similarity::compare(FileID first, FileID second) const {
        if (workspace_ == nullptr || first == 0 || second == 0) {
            return 0.0;
        }

        const Document* docFirst = workspace_->getDocumentByFileID(first);
        const Document* docSecond = workspace_->getDocumentByFileID(second);
        if (docFirst == nullptr || docSecond == nullptr || docFirst->isBinned() || docSecond->isBinned()) {
            return 0.0;
        }

        if (first == second) {
            return 1.0;
        }

        DynamicArray<string> tokensFirst;
        DynamicArray<string> tokensSecond;
        if (extractDocumentUniqueTokens(docFirst, tokensFirst) != StatusCode::Success ||
            extractDocumentUniqueTokens(docSecond, tokensSecond) != StatusCode::Success) {
            return 0.0;
        }

        if (tokensFirst.empty() || tokensSecond.empty()) {
            return 0.0;
        }

        // Hash the smaller token list so fewer entries are inserted into HashMap
        const DynamicArray<string>* smaller = &tokensFirst;
        const DynamicArray<string>* larger = &tokensSecond;
        if (tokensSecond.size() < tokensFirst.size()) {
            smaller = &tokensSecond;
            larger = &tokensFirst;
        }

        HashMap<string, bool> lookupSet;
        for (size_t index = 0; index < smaller->size(); ++index) {
            lookupSet.insert((*smaller)[index], true);
        }

        return computeJaccardFromSets(*smaller, lookupSet, *larger);
    }

    SimilarityListResult Similarity::findSimilarPairs(std::size_t limit) const {
        SimilarityListResult result{};
        result.status = StatusCode::Success;

        if (workspace_ == nullptr) {
            result.status = StatusCode::InternalError;
            return result;
        }
        if (limit == 0) {
            return result;
        }

        DynamicArray<Document*> liveDocs;
        StatusCode status = workspace_->enumerateLiveDocuments(liveDocs);
        if (status != StatusCode::Success) {
            result.status = status;
            return result;
        }

        DynamicArray<DocumentTokenSet> docSets;
        docSets.reserve(liveDocs.size());

        for (size_t index = 0; index < liveDocs.size(); ++index) {
            const Document* doc = liveDocs[index];
            if (doc == nullptr || doc->isBinned()) {
                continue;
            }

            DocumentTokenSet entry;
            entry.id = doc->getFileID();
            status = extractDocumentUniqueTokens(doc, entry.tokens);
            if (status != StatusCode::Success) {
                result.status = status;
                return result;
            }
            docSets.pushBack(entry);
        }

        MinHeap<SimilarityResult, SimilarityMinCompare> topHeap(limit);

        for (size_t i = 0; i < docSets.size(); ++i) {
            if (docSets[i].tokens.empty()) {
                continue;
            }

            HashMap<string, bool> setI;
            for (size_t t = 0; t < docSets[i].tokens.size(); ++t) {
                setI.insert(docSets[i].tokens[t], true);
            }

            for (size_t j = i + 1; j < docSets.size(); ++j) {
                if (docSets[j].tokens.empty()) {
                    continue;
                }

                double score = computeJaccardFromSets(docSets[i].tokens, setI, docSets[j].tokens);
                if (score <= 0.0) {
                    continue;
                }

                SimilarityResult candidate{};
                if (docSets[i].id < docSets[j].id) {
                    candidate.first = docSets[i].id;
                    candidate.second = docSets[j].id;
                }
                else {
                    candidate.first = docSets[j].id;
                    candidate.second = docSets[i].id;
                }
                candidate.score = score;

                topHeap.offer(candidate, SimilarityMinCompare{});
            }
        }

        DynamicArray<SimilarityResult> ascending;
        ascending.reserve(topHeap.size());
        SimilarityResult popped{};
        while (topHeap.removeMinimum(popped)) {
            ascending.pushBack(popped);
        }

        result.pairs.reserve(ascending.size());
        for (size_t index = ascending.size(); index > 0; --index) {
            result.pairs.pushBack(ascending[index - 1]);
        }

        return result;
    }

} 