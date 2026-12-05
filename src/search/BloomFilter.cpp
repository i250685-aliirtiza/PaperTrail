#include "../../include/search/BloomFilter.hpp"
#include "../../include/shared/Hashing.hpp"
#include <string>

using namespace std;

namespace papertrail {

    static size_t bytesForBits(size_t bits) {
        return (bits + 7) / 8;
    }

    BloomFilter::BloomFilter(size_t bitCount, size_t hashCount)
        : bits_(nullptr), bitCount_(bitCount), hashCount_(hashCount) {
        size_t byteCount = bytesForBits(bitCount_);
        if (byteCount > 0) {
            bits_ = new unsigned char[byteCount];
            for (size_t index = 0; index < byteCount; ++index) {
                bits_[index] = 0;
            }
        }
    }

    BloomFilter::~BloomFilter() {
        delete[] bits_;
        bits_ = nullptr;
        bitCount_ = 0;
        hashCount_ = 0;
    }

    BloomFilter::BloomFilter(const BloomFilter& other)
        : bits_(nullptr), bitCount_(0), hashCount_(0) {
        copyFrom(other);
    }

    BloomFilter& BloomFilter::operator=(const BloomFilter& other) {
        if (this != &other) {
            copyFrom(other);
        }
        return *this;
    }

    BloomFilter::BloomFilter(BloomFilter&& other) noexcept
        : bits_(other.bits_), bitCount_(other.bitCount_), hashCount_(other.hashCount_) {
        other.bits_ = nullptr;
        other.bitCount_ = 0;
        other.hashCount_ = 0;
    }

    BloomFilter& BloomFilter::operator=(BloomFilter&& other) noexcept {
        if (this != &other) {
            delete[] bits_;
            bits_ = other.bits_;
            bitCount_ = other.bitCount_;
            hashCount_ = other.hashCount_;

            other.bits_ = nullptr;
            other.bitCount_ = 0;
            other.hashCount_ = 0;
        }
        return *this;
    }

    void BloomFilter::add(const char* token) {
        if (token == nullptr || bits_ == nullptr || bitCount_ == 0 || hashCount_ == 0) {
            return;
        }

        string key(token);
        uint32_t h1 = fnv1a32(key);
        uint32_t h2 = djb2(key);

        for (size_t index = 0; index < hashCount_; ++index) {
            size_t pos = bloomPosition(h1, h2, index, bitCount_);
            size_t byteIndex = pos / 8;
            unsigned char mask = static_cast<unsigned char>(1u << (pos % 8));
            bits_[byteIndex] |= mask;
        }
    }

    bool BloomFilter::possiblyContains(const char* token) const {
        if (token == nullptr || bits_ == nullptr || bitCount_ == 0 || hashCount_ == 0) {
            return false;
        }

        string key(token);
        uint32_t h1 = fnv1a32(key);
        uint32_t h2 = djb2(key);

        for (size_t index = 0; index < hashCount_; ++index) {
            size_t pos = bloomPosition(h1, h2, index, bitCount_);
            size_t byteIndex = pos / 8;
            unsigned char mask = static_cast<unsigned char>(1u << (pos % 8));
            if ((bits_[byteIndex] & mask) == 0) {
                return false;
            }
        }
        return true;
    }

    void BloomFilter::copyFrom(const BloomFilter& other) {
        size_t newBytes = bytesForBits(other.bitCount_);
        size_t oldBytes = bytesForBits(bitCount_);

        if (newBytes != oldBytes) {
            delete[] bits_;
            bits_ = nullptr;
            if (newBytes > 0) {
                bits_ = new unsigned char[newBytes];
            }
        }

        bitCount_ = other.bitCount_;
        hashCount_ = other.hashCount_;

        for (size_t index = 0; index < newBytes; ++index) {
            bits_[index] = other.bits_[index];
        }
    }

    void BloomFilter::unionWith(const BloomFilter& other) {
        if (bits_ == nullptr || other.bits_ == nullptr || bitCount_ != other.bitCount_) {
            return;
        }

        size_t byteCount = bytesForBits(bitCount_);
        for (size_t index = 0; index < byteCount; ++index) {
            bits_[index] |= other.bits_[index];
        }
    }

    void BloomFilter::clear() {
        if (bits_ == nullptr) {
            return;
        }

        size_t byteCount = bytesForBits(bitCount_);
        for (size_t index = 0; index < byteCount; ++index) {
            bits_[index] = 0;
        }
    }

    size_t BloomFilter::bitCount() const {
        return bitCount_;
    }

    size_t BloomFilter::hashCount() const {
        return hashCount_;
    }

} 