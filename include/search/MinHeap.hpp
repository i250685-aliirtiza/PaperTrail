#pragma once
#include <cstddef>
#include "../shared/Types.hpp"


namespace papertrail {

    template<class T, class Compare>
    class MinHeap {
    private:
        void siftUp(std::size_t index, Compare compare);
        void siftDown(std::size_t index, Compare compare);

        T* values_{};
        std::size_t size_{};
        std::size_t limit_{};
    public:
        // Constructs an empty bounded heap. 
        explicit MinHeap(std::size_t limit = 0);
        // Frees owned heap storage. 
        ~MinHeap();

        MinHeap(const MinHeap&) = delete;
        MinHeap& operator=(const MinHeap&) = delete;
        MinHeap(MinHeap&&) = delete;
        MinHeap& operator=(MinHeap&&) = delete;

        // Offers a value under top-k policy. 
        bool offer(const T& value, Compare compare);
        // Copies minimum value. 
        bool minimum(T& output) const;
        // Removes minimum. 
        bool removeMinimum(T& output);
        // Replaces minimum and restores heap order. 
        bool replaceMinimum(const T& value, Compare compare);
        // Returns count. 
        std::size_t size() const;
        // Reports emptiness. 
        bool empty() const;
        // Clears values. 
        void clear();


    };

    template<class T, class Compare>
    MinHeap<T, Compare>::MinHeap(std::size_t limit) : values_(nullptr), size_(0), limit_(limit) {
        if (limit_ > 0) {
            values_ = new T[limit_];
        }
    }

    template<class T, class Compare>
    MinHeap<T, Compare>::~MinHeap() {
        delete[] values_;
        values_ = nullptr;
        size_ = 0;
        limit_ = 0;
    }

    template<class T, class Compare>
    bool MinHeap<T, Compare>::offer(const T& value, Compare compare) {
        if (limit_ == 0) {
            return false;
        }
        if (size_ < limit_) {
            values_[size_] = value;
            siftUp(size_, compare);
            ++size_;
            return true;
        }
        if (compare(values_[0], value)) {
            return replaceMinimum(value, compare);
        }
        return false;
    }

    template<class T, class Compare>
    bool MinHeap<T, Compare>::minimum(T& output) const {
        if (size_ == 0) {
            return false;
        }
        output = values_[0];
        return true;
    }

    template<class T, class Compare>
    bool MinHeap<T, Compare>::removeMinimum(T& output) {
        if (size_ == 0) {
            return false;
        }
        output = values_[0];
        --size_;
        if (size_ > 0) {
            values_[0] = values_[size_];
            values_[size_] = T{};
            Compare compare{};
            siftDown(0, compare);
        }
        else {
            values_[0] = T{};
        }
        return true;
    }

    template<class T, class Compare>
    bool MinHeap<T, Compare>::replaceMinimum(const T& value, Compare compare) {
        if (size_ == 0) {
            return false;
        }
        values_[0] = value;
        siftDown(0, compare);
        return true;
    }

    template<class T, class Compare>
    std::size_t MinHeap<T, Compare>::size() const {
        return size_;
    }

    template<class T, class Compare>
    bool MinHeap<T, Compare>::empty() const {
        return size_ == 0;
    }

    template<class T, class Compare>
    void MinHeap<T, Compare>::clear() {
        for (std::size_t i = 0; i < size_; ++i) {
            values_[i] = T{};
        }
        size_ = 0;
    }

    template<class T, class Compare>
    void MinHeap<T, Compare>::siftUp(std::size_t index, Compare compare) {
        while (index > 0) {
            std::size_t parent = (index - 1) / 2;
            if (!compare(values_[index], values_[parent])) {
                break;
            }
            T temp = values_[parent];
            values_[parent] = values_[index];
            values_[index] = temp;
            index = parent;
        }
    }

    template<class T, class Compare>
    void MinHeap<T, Compare>::siftDown(std::size_t index, Compare compare) {
        while (true) {
            std::size_t left = 2 * index + 1;
            std::size_t right = 2 * index + 2;
            std::size_t smallest = index;

            if (left < size_ && compare(values_[left], values_[smallest])) {
                smallest = left;
            }
            if (right < size_ && compare(values_[right], values_[smallest])) {
                smallest = right;
            }
            if (smallest == index) {
                break;
            }

            T temp = values_[index];
            values_[index] = values_[smallest];
            values_[smallest] = temp;
            index = smallest;
        }
    }


}

