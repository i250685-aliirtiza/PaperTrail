#include "../../include/workspace/ContentServices.hpp"
#include "../../include/workspace/Document.hpp"
#include "../../include/workspace/EmbedGraph.hpp"
#include "../../include/workspace/LinkGraph.hpp"
#include "../../include/workspace/Workspace.hpp"
#include "../../include/search/Blocklist.hpp"
#include "../../include/search/BloomFilter.hpp"
#include "../../include/search/FilterExperiment.hpp"
#include "../../include/search/InvertedIndex.hpp"
#include "../../include/search/Similarity.hpp"
#include "../../include/search/Tokenizer.hpp"

namespace papertrail {

namespace {

StatusCode readLines(const OrderStatisticAVL& text, DynamicArray<LineData>& lines) {
    for (int position = 1; position <= text.lineCount(); ++position) {
        LineData line;
        if (!text.getByPosition(position, line)) return StatusCode::InternalError;
        lines.pushBack(line);
    }
    return StatusCode::Success;
}

struct SavedDocument {
    FileID file;
    bool live = true;
    DynamicArray<LineData> lines;
    BloomFilter bloom;
};

} //namespace

class PreparedContentUpdate {
public:
    LinkGraph links;
    EmbedGraph embeds;
    DynamicArray<SavedDocument> documents;
    InvertedIndex postings;

    void copyDocumentsAndGraphs(const PreparedContentUpdate& source) {
        links.cloneFrom(source.links);
        embeds.cloneFrom(source.embeds);
        documents = source.documents;
    }

    int positionOf(FileID file) const {
        for (int index = 0; index < documents.size(); ++index) {
            if (documents[index].file == file) return index;
        }
        return -1;
    }

    StatusCode registerDocument(FileID file, const string& path) {
        StatusCode status = links.onDocumentCreated(file);
        if (status == StatusCode::Success) status = embeds.onDocumentCreated(file);
        if (status == StatusCode::Success) status = links.setDocumentPath(file, path.c_str());
        if (status == StatusCode::Success) status = embeds.setDocumentPath(file, path.c_str());
        if (status == StatusCode::Success) {
            SavedDocument document{file, true, {}, BloomFilter()};
            documents.pushBack(document);
        }
        return status;
    }

    StatusCode saveLines(int position, const DynamicArray<LineData>& lines) {
        SavedDocument& document = documents[position];
        StatusCode status = embeds.applySavedChanges(document.file, lines);
        if (status != StatusCode::Success) return status;

        status = links.synchronizeSavedLinks(document.file, lines);
        if (status != StatusCode::Success) return status;

        document.bloom.clear();
        for (int index = 0; index < lines.size(); ++index) {
            DynamicArray<string> tokens;
            status = Tokenizer::tokenizeLine(lines[index].text.c_str(), tokens);
            if (status != StatusCode::Success) return status;
            for (int token = 0; token < tokens.size(); ++token) {
                document.bloom.add(tokens[token].c_str());
            }
        }
        document.lines = lines;
        return StatusCode::Success;
    }

    StatusCode setVisibility(FileID file, bool live) {
        int position = positionOf(file);
        if (position < 0) return StatusCode::NotFound;
        StatusCode status = links.onDocumentBinned(file, !live);
        if (status == StatusCode::Success) status = embeds.onDocumentBinned(file, !live);
        if (status == StatusCode::Success) documents[position].live = live;
        return status;
    }

    StatusCode deleteDocument(FileID file) {
        int position = positionOf(file);
        if (position < 0) return StatusCode::NotFound;
        StatusCode status = links.onDocumentDeleted(file);
        if (status == StatusCode::Success) status = embeds.onDocumentDeleted(file);
        if (status == StatusCode::Success) documents.removeAt(position);
        return status;
    }

    StatusCode buildIndex() {
        for (int index = 0; index < documents.size(); ++index) {
            const SavedDocument& document = documents[index];
            if (!document.live) continue;
            for (int position = 0; position < document.lines.size(); ++position) {
                const LineData& line = document.lines[position];
                StatusCode status = postings.applyInsertLine(document.file, line.id, line.text.c_str());
                if (status != StatusCode::Success) return status;
            }
        }
        return StatusCode::Success;
    }
};

namespace {

struct PendingContent {
    PreparedContentUpdate* update = new PreparedContentUpdate;
    ~PendingContent() { delete update; }

    StatusCode finish(PreparedContentUpdate*& prepared) {
        StatusCode status = update->buildIndex();
        if (status != StatusCode::Success) return status;
        prepared = update;
        update = nullptr;
        return StatusCode::Success;
    }
};

} //namespace

struct ContentServices::Impl {
    explicit Impl(Workspace& owner) : workspace(owner), similarity(owner) {}
    ~Impl() { delete published; }

    Workspace& workspace;
    Similarity similarity;
    Blocklist blocklist;
    FilterExperiment experiment;
    DynamicArray<FileID> embedCycle;
    PreparedContentUpdate* published = new PreparedContentUpdate;
};

ContentServices::ContentServices(Workspace& workspace) : implementation_(new Impl(workspace)) {}
ContentServices::~ContentServices() { delete implementation_; }

StatusCode ContentServices::prepareSavedChanges(FileID file, const OrderStatisticAVL& candidateSavedText,
                                               const RingQueue<Operation>&,
                                               PreparedContentUpdate*& prepared) {
    if (prepared != nullptr) return StatusCode::InvalidArgument;
    const PreparedContentUpdate& published = *implementation_->published;
    int position = published.positionOf(file);
    if (position < 0 || !published.documents[position].live) return StatusCode::NotFound;
    DynamicArray<LineData> lines;
    StatusCode status = readLines(candidateSavedText, lines);
    if (status != StatusCode::Success) return status;
    PendingContent pending;
    //prepare the new text and graphs on a copy first
    pending.update->copyDocumentsAndGraphs(published);
    status = pending.update->saveLines(position, lines);
    if (status == StatusCode::EmbedCycle) {
        published.embeds.validateProposed(file, lines, implementation_->embedCycle);
    }
    if (status != StatusCode::Success) return status;
    return pending.finish(prepared);
}

StatusCode ContentServices::prepareLifecycle(ContentLifecycleKind kind, const DynamicArray<FileID>& files,
                                             FileID forkSource, FileID forkDestination,
                                             PreparedContentUpdate*& prepared) {
    if (prepared != nullptr) return StatusCode::InvalidArgument;
    const PreparedContentUpdate& published = *implementation_->published;
    PendingContent pending;
    PreparedContentUpdate& candidate = *pending.update;
    candidate.copyDocumentsAndGraphs(published);
    if (kind == ContentLifecycleKind::Forked) {
        int source = published.positionOf(forkSource);
        if (source < 0 || !published.documents[source].live) return StatusCode::NotFound;
        StatusCode status = candidate.registerDocument(forkDestination,
            implementation_->workspace.getDocumentPath(forkDestination));
        if (status != StatusCode::Success) return status;
        status = candidate.saveLines(candidate.positionOf(forkDestination), published.documents[source].lines);
        if (status != StatusCode::Success) return status;
    } else {
        for (int index = 0; index < files.size(); ++index) {
            FileID file = files[index];
            StatusCode status;
            switch (kind) {
                case ContentLifecycleKind::Created:
                    status = candidate.registerDocument(file, implementation_->workspace.getDocumentPath(file));
                    break;
                case ContentLifecycleKind::Binned:
                    status = candidate.setVisibility(file, false);
                    break;
                case ContentLifecycleKind::Restored:
                    status = candidate.setVisibility(file, true);
                    break;
                case ContentLifecycleKind::PermanentlyDeleted:
                    status = candidate.deleteDocument(file);
                    break;
                default:
                    return StatusCode::InvalidArgument;
            }
            if (status != StatusCode::Success) return status;
        }
    }
    return pending.finish(prepared);
}

StatusCode ContentServices::prepareRestore(const DynamicArray<FileID>& files,
                                         const DynamicArray<string>& paths, PreparedContentUpdate*& prepared) {
    if (prepared != nullptr || files.size() != paths.size()) return StatusCode::InvalidArgument;
    PendingContent pending;
    PreparedContentUpdate& candidate = *pending.update;
    candidate.copyDocumentsAndGraphs(*implementation_->published);
    for (int index = 0; index < files.size(); ++index) {
        StatusCode status = candidate.links.setDocumentPath(files[index], paths[index].c_str());
        if (status == StatusCode::Success) {
            status = candidate.embeds.setDocumentPath(files[index], paths[index].c_str());
        }
        if (status == StatusCode::Success) status = candidate.setVisibility(files[index], true);
        if (status != StatusCode::Success) return status;
    }
    return pending.finish(prepared);
}

void ContentServices::publishPrepared(PreparedContentUpdate*& prepared) noexcept {
    if (prepared == nullptr) return;
    //point to the new state and delete the old one
    PreparedContentUpdate* previous = implementation_->published;
    implementation_->published = prepared;
    prepared = nullptr;
    delete previous;
}

void ContentServices::cancelPrepared(PreparedContentUpdate*& prepared) noexcept {
    delete prepared;
    prepared = nullptr;
}

StatusCode ContentServices::validateEmbedChanges(FileID file, const OrderStatisticAVL& candidateSavedText) const {
    implementation_->embedCycle.clear();
    DynamicArray<LineData> lines;
    StatusCode status = readLines(candidateSavedText, lines);
    if (status != StatusCode::Success) return status;
    return implementation_->published->embeds.validateProposed(file, lines, implementation_->embedCycle);
}

StatusCode ContentServices::wouldCreateEmbedCycle(FileID source, FileID target) const {
    const EmbedGraph& embeds = implementation_->published->embeds;
    implementation_->embedCycle.clear();
    StatusCode status = embeds.wouldCreateCycle(source, target);
    if (status == StatusCode::EmbedCycle) implementation_->embedCycle = embeds.cycleTrace(source, target);
    return status;
}

const DynamicArray<FileID>& ContentServices::lastEmbedCycle() const {
    return implementation_->embedCycle;
}

GraphResult ContentServices::outgoingLinks(FileID source) const {
    return implementation_->published->links.outgoing(source);
}

GraphResult ContentServices::backlinks(FileID target) const {
    return implementation_->published->links.backlinks(target);
}

GraphResult ContentServices::related(FileID source, std::size_t depth) const {
    if (depth > 50) depth = 50;
    return implementation_->published->links.related(source, static_cast<int>(depth));
}

GraphResult ContentServices::brokenLinks() const { return implementation_->published->links.broken(); }
GraphResult ContentServices::orphanDocuments() const { return implementation_->published->links.orphans(); }
GraphResult ContentServices::brokenEmbeds() const { return implementation_->published->embeds.broken(); }

ExpandResult ContentServices::expandDocument(FileID file) const {
    const Document* document = implementation_->workspace.getDocumentByFileID(file);
    if (document == nullptr || document->isBinned()) return {StatusCode::NotFound, {}};
    DynamicArray<LineData> lines;
    StatusCode status = readLines(document->getText(), lines);
    if (status != StatusCode::Success) return {status, {}};
    //use working text here and saved text for the embeds
    return implementation_->published->embeds.expandWorking(file, lines);
}

SearchResult ContentServices::search(const char* query, bool prefix) const {
    SearchResult result;
    result.prefixQuery = prefix;
    string token;
    if (!Tokenizer::normalize(query, token)) {
        result.status = StatusCode::InvalidArgument;
        return result;
    }
    const PreparedContentUpdate& published = *implementation_->published;
    PostingResult postings = prefix ? published.postings.searchPrefix(token.c_str())
                                   : published.postings.searchExact(token.c_str());
    result.status = postings.status;
    if (result.status != StatusCode::Success) return result;
    for (int index = 0; index < published.documents.size(); ++index) {
        const SavedDocument& saved = published.documents[index];
        if (!saved.live) continue;
        ++result.bloomTotal;
        if (!prefix && !saved.bloom.possiblyContains(token.c_str())) continue;
        if (!prefix) ++result.bloomPassed;
        const Document* document = implementation_->workspace.getDocumentByFileID(saved.file);
        if (document == nullptr) continue;

        bool matched = false;
        for (int position = 0; position < saved.lines.size(); ++position) {
            const LineData& line = saved.lines[position];
            for (int hit = 0; hit < postings.postings.size(); ++hit) {
                const Posting& posting = postings.postings[hit];
                if (posting.file == saved.file && posting.line == line.id) {
                    SearchHit entry{saved.file, line.id, 0, document->getName(), line.author, line.text};
                    entry.position = position + 1;
                    result.hits.pushBack(entry);
                    matched = true;
                    break;
                }
            }
        }
        if (matched) ++result.documentsMatched;
    }
    return result;
}

SimilarityListResult ContentServices::similarDocuments(std::size_t limit) const {
    return implementation_->similarity.findSimilarPairs(limit);
}

StatusCode ContentServices::blockWord(const char* word) { return implementation_->blocklist.blockWord(word); }
StatusCode ContentServices::unblockWord(const char* word) { return implementation_->blocklist.unblockWord(word); }
WordListResult ContentServices::blockedWords() const { return implementation_->blocklist.getBlockedWords(); }
BlocklistResult ContentServices::checkBlockedLine(const char* text) const {
    return implementation_->blocklist.checkLine(text);
}

FilterExperimentResult ContentServices::falsePositiveBloom(std::size_t bits, std::size_t hashes,
                                                          std::size_t insertions, std::uint64_t seed) const {
    return implementation_->experiment.runPlain(bits, hashes, insertions, 10000, seed);
}

FilterExperimentResult ContentServices::falsePositiveCounting(std::size_t counters, std::size_t hashes,
                                                             std::size_t insertions, std::uint64_t seed) const {
    return implementation_->experiment.runCounting(counters, hashes, insertions, 10000, seed);
}

DiagnosticResult ContentServices::validateAll() const {
    const PreparedContentUpdate& published = *implementation_->published;
    DiagnosticResult result = published.links.validate();
    if (result.status == StatusCode::Success) result = published.embeds.validate();
    if (result.status == StatusCode::Success) result = published.postings.validateIndex();
    if (result.status == StatusCode::Success) result = implementation_->blocklist.validate();
    return result;
}

StatusCode ContentServices::resetForFuzz() {
    Impl* fresh = new Impl(implementation_->workspace);
    delete implementation_;
    implementation_ = fresh;
    return StatusCode::Success;
}

} //namespace papertrail
