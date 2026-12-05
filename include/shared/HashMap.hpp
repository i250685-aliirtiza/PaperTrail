#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include "Hashing.hpp"

namespace papertrail {

    template<class K, class V>
    class HashMap {
    public:
        // Constructs a map with implementation-defined bucket count. 
        explicit HashMap(std::size_t buckets = 8);
        // Releases owned entries.
        ~HashMap();

        HashMap(const HashMap&) = delete;
        HashMap& operator=(const HashMap&) = delete;
        HashMap(HashMap&&) = delete;
        HashMap& operator=(HashMap&&) = delete;

        // Inserts or replaces a key.
        bool insert(const K& key, const V& value);
        // Finds a key and copies its value. 
        bool find(const K& key, V& output) const;
        // Tests key membership. 
        bool contains(const K& key) const;
        // Erases a key. 
        bool erase(const K& key);
        // Returns entry count.
        std::size_t size() const;
        // Reports emptiness. 
        bool empty() const;
        // Removes all entries. 
        void clear();
        // Rehashes into the requested bucket count. 
        void rehash(std::size_t buckets);
        // Exchanges bucket/chain ownership in O(1) without allocation; required by AVL::swapWith. 
        void swapWith(HashMap& other) noexcept;
        // Visits entries for diagnostics and cleanup
        template<class Visitor>
        void forEach(Visitor visitor) const;

    private:
        struct Entry;
        Entry** buckets_{};
        std::size_t bucketCount_{};
        std::size_t size_{};
    };

    template<class K>
    inline std::size_t computeBucket(const K& key, std::size_t bucketCount) {
        return static_cast<std::size_t>(hashKey(key)) % bucketCount;
    }

    template<class K, class V>
    struct HashMap<K, V>::Entry {
        K key;
        V value;
        Entry* next;
    };

    template<class K, class V>
    HashMap<K, V>::HashMap(std::size_t buckets)
        : buckets_(nullptr), bucketCount_(buckets == 0 ? 8 : buckets), size_(0) {
        buckets_ = new Entry * [bucketCount_];
        for (std::size_t i = 0; i < bucketCount_; ++i) {
            buckets_[i] = nullptr;
        }
    }

    template<class K, class V>
    HashMap<K, V>::~HashMap() {
        clear();
        delete[] buckets_;
        buckets_ = nullptr;
        bucketCount_ = 0;
    }

    template<class K, class V>
    bool HashMap<K, V>::insert(const K& key, const V& value) {
        std::size_t idx = computeBucket(key, bucketCount_);
        Entry* curr = buckets_[idx];
        Entry* prev = nullptr;

        while (curr != nullptr) {
            if (curr->key == key) {
                curr->value = value;
                return false;
            }
            prev = curr;
            curr = curr->next;
        }

        Entry* node = new Entry{ key, value, nullptr };
        if (prev == nullptr) {
            buckets_[idx] = node;
        }
        else {
            prev->next = node;
        }
        ++size_;

        if (size_ * 4 > bucketCount_ * 3) {
            rehash(bucketCount_ * 2);
        }
        return true;
    }

    template<class K, class V>
    bool HashMap<K, V>::find(const K& key, V& output) const {
        std::size_t idx = computeBucket(key, bucketCount_);
        Entry* curr = buckets_[idx];
        while (curr != nullptr) {
            if (curr->key == key) {
                output = curr->value;
                return true;
            }
            curr = curr->next;
        }
        return false;
    }

    template<class K, class V>
    bool HashMap<K, V>::contains(const K& key) const {
        std::size_t idx = computeBucket(key, bucketCount_);
        Entry* curr = buckets_[idx];
        while (curr != nullptr) {
            if (curr->key == key) {
                return true;
            }
            curr = curr->next;
        }
        return false;
    }

    template<class K, class V>
    bool HashMap<K, V>::erase(const K& key) {
        std::size_t idx = computeBucket(key, bucketCount_);
        Entry* curr = buckets_[idx];
        Entry* prev = nullptr;

        while (curr != nullptr) {
            if (curr->key == key) {
                if (prev == nullptr) {
                    buckets_[idx] = curr->next;
                }
                else {
                    prev->next = curr->next;
                }
                delete curr;
                --size_;
                return true;
            }
            prev = curr;
            curr = curr->next;
        }
        return false;
    }

    template<class K, class V>
    std::size_t HashMap<K, V>::size() const {
        return size_;
    }

    template<class K, class V>
    bool HashMap<K, V>::empty() const {
        return size_ == 0;
    }

    template<class K, class V>
    void HashMap<K, V>::clear() {
        for (std::size_t i = 0; i < bucketCount_; ++i) {
            Entry* curr = buckets_[i];
            while (curr != nullptr) {
                Entry* next = curr->next;
                delete curr;
                curr = next;
            }
            buckets_[i] = nullptr;
        }
        size_ = 0;
    }

    template<class K, class V>
    void HashMap<K, V>::rehash(std::size_t buckets) {
        if (buckets == 0) {
            buckets = 1;
        }

        Entry** newBuckets = new Entry * [buckets];
        Entry** tails = new Entry * [buckets];
        for (std::size_t i = 0; i < buckets; ++i) {
            newBuckets[i] = nullptr;
            tails[i] = nullptr;
        }

        for (std::size_t i = 0; i < bucketCount_; ++i) {
            Entry* curr = buckets_[i];
            while (curr != nullptr) {
                Entry* next = curr->next;
                curr->next = nullptr;

                std::size_t newIdx = computeBucket(curr->key, buckets);
                if (tails[newIdx] == nullptr) {
                    newBuckets[newIdx] = curr;
                    tails[newIdx] = curr;
                }
                else {
                    tails[newIdx]->next = curr;
                    tails[newIdx] = curr;
                }
                curr = next;
            }
        }

        delete[] tails;
        delete[] buckets_;
        buckets_ = newBuckets;
        bucketCount_ = buckets;
    }

    template<class K, class V>
    void HashMap<K, V>::swapWith(HashMap& other) noexcept {
        Entry** tmpBuckets = buckets_;
        buckets_ = other.buckets_;
        other.buckets_ = tmpBuckets;

        std::size_t tmpCount = bucketCount_;
        bucketCount_ = other.bucketCount_;
        other.bucketCount_ = tmpCount;

        std::size_t tmpSize = size_;
        size_ = other.size_;
        other.size_ = tmpSize;
    }

    template<class K, class V>
    template<class Visitor>
    void HashMap<K, V>::forEach(Visitor visitor) const {
        for (std::size_t i = 0; i < bucketCount_; ++i) {
            Entry* curr = buckets_[i];
            while (curr != nullptr) {
                visitor(curr->key, curr->value);
                curr = curr->next;
            }
        }
    }

} 