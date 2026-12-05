#include "../../include/search/Blocklist.hpp"
#include "../../include/search/Tokenizer.hpp"
#include "../../include/shared/HashMap.hpp"
#include "../../include/shared/Hashing.hpp"
#include <string>

using namespace std;

namespace papertrail {

    static const size_t COUNTER_COUNT = 1024;
    static const size_t HASH_COUNT = 3;
    static const unsigned char MAX_COUNTER = 15;

    static void sortWords(DynamicArray<string>& words) {
        for (size_t i = 1; i < words.size(); ++i) {
            string current = words[i];
            size_t j = i;
            while (j > 0 && current < words[j - 1]) {
                words[j] = words[j - 1];
                --j;
            }
            words[j] = current;
        }
    }

    static bool containsWord(const DynamicArray<string>& list, const string& word) {
        for (size_t index = 0; index < list.size(); ++index) {
            if (list[index] == word) {
                return true;
            }
        }
        return false;
    }

    struct Blocklist::Impl {
        HashMap<string, bool> exactWords;
        unsigned char counters[COUNTER_COUNT]{};
        mutable size_t avoidedLookups{ 0 };

        bool hasZeroCounter(const string& token) const {
            uint32_t h1 = fnv1a32(token);
            uint32_t h2 = djb2(token);
            for (size_t index = 0; index < HASH_COUNT; ++index) {
                size_t pos = bloomPosition(h1, h2, index, COUNTER_COUNT);
                if (counters[pos] == 0) {
                    return true;
                }
            }
            return false;
        }
    };

    Blocklist::Blocklist() : implementation_(new Impl{}) {}

    Blocklist::~Blocklist() {
        delete implementation_;
        implementation_ = nullptr;
    }

    StatusCode Blocklist::blockWord(const char* word) {
        string normalized;
        if (!Tokenizer::normalize(word, normalized)) {
            return StatusCode::InvalidArgument;
        }
        if (implementation_->exactWords.contains(normalized)) {
            return StatusCode::AlreadyExists;
        }

        implementation_->exactWords.insert(normalized, true);

        uint32_t h1 = fnv1a32(normalized);
        uint32_t h2 = djb2(normalized);
        for (size_t index = 0; index < HASH_COUNT; ++index) {
            size_t pos = bloomPosition(h1, h2, index, COUNTER_COUNT);
            if (implementation_->counters[pos] < MAX_COUNTER) {
                ++implementation_->counters[pos];
            }
        }
        return StatusCode::Success;
    }

    StatusCode Blocklist::unblockWord(const char* word) {
        string normalized;
        if (!Tokenizer::normalize(word, normalized)) {
            return StatusCode::InvalidArgument;
        }
        if (!implementation_->exactWords.contains(normalized)) {
            return StatusCode::NotFound;
        }

        implementation_->exactWords.erase(normalized);

        uint32_t h1 = fnv1a32(normalized);
        uint32_t h2 = djb2(normalized);
        for (size_t index = 0; index < HASH_COUNT; ++index) {
            size_t pos = bloomPosition(h1, h2, index, COUNTER_COUNT);
            if (implementation_->counters[pos] > 0 &&
                implementation_->counters[pos] < MAX_COUNTER) {
                --implementation_->counters[pos];
            }
        }
        return StatusCode::Success;
    }

    bool Blocklist::isBlocked(const char* word) const {
        string normalized;
        if (!Tokenizer::normalize(word, normalized)) {
            return false;
        }

        if (implementation_->hasZeroCounter(normalized)) {
            ++implementation_->avoidedLookups;
            return false;
        }
        return implementation_->exactWords.contains(normalized);
    }

    BlocklistResult Blocklist::checkLine(const char* text) const {
        BlocklistResult result{};
        if (text == nullptr) {
            result.status = StatusCode::InvalidArgument;
            result.avoidedLookups = implementation_->avoidedLookups;
            return result;
        }

        DynamicArray<string> tokens;
        StatusCode status = Tokenizer::tokenizeLine(text, tokens);
        if (status != StatusCode::Success) {
            result.status = status;
            result.avoidedLookups = implementation_->avoidedLookups;
            return result;
        }

        for (size_t index = 0; index < tokens.size(); ++index) {
            const string& token = tokens[index];
            if (implementation_->hasZeroCounter(token)) {
                ++implementation_->avoidedLookups;
                continue;
            }
            if (implementation_->exactWords.contains(token) &&
                !containsWord(result.matchedWords, token)) {
                result.matchedWords.pushBack(token);
            }
        }

        result.avoidedLookups = implementation_->avoidedLookups;
        result.status = StatusCode::Success;
        return result;
    }

    WordListResult Blocklist::getBlockedWords() const {
        WordListResult result{};
        result.words.reserve(implementation_->exactWords.size());

        implementation_->exactWords.forEach([&result](const string& word, bool) {
            result.words.pushBack(word);
            });

        sortWords(result.words);
        result.status = StatusCode::Success;
        return result;
    }

    size_t Blocklist::getAvoidedExactLookups() const {
        return implementation_->avoidedLookups;
    }

    DiagnosticResult Blocklist::validate() const {
        DiagnosticResult diag{};

        for (size_t index = 0; index < COUNTER_COUNT; ++index) {
            if (implementation_->counters[index] > MAX_COUNTER) {
                diag.status = StatusCode::InternalError;
                diag.details = "Counting Bloom filter counter exceeded 15.";
                return diag;
            }
        }

        bool allConsistent = true;
        implementation_->exactWords.forEach([this, &allConsistent](const string& word, bool) {
            if (implementation_->hasZeroCounter(word)) {
                allConsistent = false;
            }
            });

        if (!allConsistent) {
            diag.status = StatusCode::InternalError;
            diag.details = "Blocked word has a zero counter in counting Bloom filter.";
            return diag;
        }

        diag.status = StatusCode::Success;
        diag.details = "Blocklist invariants verified.";
        return diag;
    }

} 