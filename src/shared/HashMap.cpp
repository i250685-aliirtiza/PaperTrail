#include"../../include/shared/HashMap.hpp"
#include"../../include/shared/DynamicArray.hpp"
#include"../../include/shared/Hashing.hpp"


using namespace std;

namespace papertrail {
    inline size_t computeBucket(uint64_t key, size_t bucketCount) {
        return static_cast<size_t>(hashId(key)) % bucketCount;
    }

    inline size_t computeBucket(const string& key, size_t bucketCount) {
        return static_cast<size_t>(fnv1a32(key)) % bucketCount;
    }


    template<class K, class V>
    struct HashMap<K, V>::Entry {
        K key;
        V value;
        Entry* next;
    };

    template<class K, class V>
    HashMap<K, V>::HashMap(size_t buckets)
        : buckets_(nullptr), bucketCount_(buckets == 0 ? 8 : buckets), size_(0) {
        buckets_ = new Entry * [bucketCount_];
        for (size_t i = 0; i < bucketCount_; ++i) {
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
        size_t idx = computeBucket(key, bucketCount_);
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
        size_t idx = computeBucket(key, bucketCount_);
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
    bool HashMap<K, V>::erase(const K& key) {
        size_t idx = computeBucket(key, bucketCount_);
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
    size_t HashMap<K, V>::size() const {
        return size_;
    }

    template<class K, class V>
    bool HashMap<K, V>::empty() const {
        return size_ == 0;
    }
    template<class K, class V>
    void HashMap<K, V>::clear() {
        for (size_t i = 0; i < bucketCount_; ++i) {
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
    void HashMap<K, V>::rehash(size_t buckets) {
        if (buckets == 0) {
            buckets = 1;
        }

        Entry** newBuckets = new Entry * [buckets];
        Entry** tails = new Entry * [buckets];
        for (size_t i = 0; i < buckets; ++i) {
            newBuckets[i] = nullptr;
            tails[i] = nullptr;
        }

        for (size_t i = 0; i < bucketCount_; ++i) {
            Entry* curr = buckets_[i];
            while (curr != nullptr) {
                Entry* next = curr->next;
                curr->next = nullptr;

                size_t newIdx = computeBucket(curr->key, buckets);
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

        size_t tmpCount = bucketCount_;
        bucketCount_ = other.bucketCount_;
        other.bucketCount_ = tmpCount;

        size_t tmpSize = size_;
        size_ = other.size_;
        other.size_ = tmpSize;
    }

    template<class K, class V>
    template<class Visitor>
    void HashMap<K, V>::forEach(Visitor visitor) const {
        for (size_t i = 0; i < bucketCount_; ++i) {
            Entry* curr = buckets_[i];
            while (curr != nullptr) {
                visitor(curr->key, curr->value);
                curr = curr->next;
            }
        }
    }


}