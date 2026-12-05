#pragma once

#include <cstddef>
#include <string>
#include <utility>

namespace papertrail {

    using namespace std;

    template<class T>
    class DynamicArray {
    public:
        // Starts empty with no allocated storage.
        DynamicArray() {}

        // Deletes the stored elements first, then frees the buffer that held their pointers.
        ~DynamicArray() {
            clear();
            delete[] items_;
        }

        // Copies each element into a separate allocation so the two arrays own independent values.
        DynamicArray(const DynamicArray& other) : DynamicArray() {
            reserve(other.capacity_);
            for (int index = 0; index < other.size_; ++index) {
                pushBack(other[index]);
            }
        }

        // Takes ownership of the other array's buffer and leaves it empty.
        DynamicArray(DynamicArray&& other) {
            swapWith(other);
        }

        // Replaces this array with a deep copy and handles assignment to itself.
        DynamicArray& operator=(const DynamicArray& other) {
            if (this != &other) {
                // Make the copy first. If copying succeeds, the temporary takes and frees the old contents.
                DynamicArray copy(other);
                swapWith(copy);
            }
            return *this;
        }

        // Takes the other array's buffer, leaves it empty, and frees the old contents.
        DynamicArray& operator=(DynamicArray&& other) {
            if (this != &other) {
                DynamicArray moved(move(other));
                swapWith(moved);
            }
            return *this;
        }

        // Returns the number of stored elements.
        int size() const { return size_; }
        // Returns how many elements the current pointer buffer can hold.
        int capacity() const { return capacity_; }
        // Returns true when there are no stored elements.
        bool empty() const { return size_ == 0; }

        // Checks the index and returns a reference that can be used to modify the element.
        T& get(int index) {
            checkIndex(index);
            return (*this)[index];
        }

        // Checks the index and returns a read-only reference for a const array.
        const T& get(int index) const {
            checkIndex(index);
            return (*this)[index];
        }

        // Returns a writable reference without checking the index. The index must be in range.
        T& operator[](int index) { return *items_[index]; }
        // Returns a read-only reference without checking the index. The index must be in range.
        const T& operator[](int index) const { return *items_[index]; }

        // Appends a copy of value and grows the pointer buffer when it is full.
        void pushBack(const T& value) {
            // The local owner deletes the copied item if growing the buffer fails.
            struct PendingItem {
                T* item;
                ~PendingItem() { delete item; }
            };
            PendingItem pending{new T(value)};

            if (size_ == capacity_) {
                reserve(nextCapacity());
            }

            // Transfer ownership to the array so the local owner leaves the item alive.
            items_[size_] = pending.item;
            pending.item = nullptr;
            ++size_;
        }

        // Copies the last element to output and deletes it. Returns false if the array is empty.
        bool popBack(T& output) {
            if (empty()) {
                return false;
            }

            // Copy first so a failed assignment leaves the element in the array.
            output = *items_[size_ - 1];
            --size_;
            delete items_[size_];
            return true;
        }

        /** Removes the element at index, shifts remaining elements left, and reports failure when out of bounds. */
        bool removeAt(int index) {
            if (index < 0 || index >= size_) {
                return false;
            }

            T* removed = items_[index];
            for (int next = index + 1; next < size_; ++next) {
                items_[next - 1] = items_[next];
            }
            --size_;
            items_[size_] = nullptr;
            delete removed;
            return true;
        }

        // Ensures the requested capacity while keeping the existing elements and their order.
        void reserve(int requested) {
            if (requested < 0) {
                throw string("DynamicArray capacity cannot be negative");
            }
            if (requested <= capacity_) {
                return;
            }

            // Move the pointers to the new buffer. The elements stay where they are.
            T** expanded = new T * [requested];
            for (int index = 0; index < size_; ++index) {
                expanded[index] = items_[index];
            }

            delete[] items_;
            items_ = expanded;
            capacity_ = requested;
        }

        // Deletes every stored element and keeps the pointer buffer for reuse.
        void clear() {
            while (size_ != 0) {
                --size_;
                delete items_[size_];
            }
        }

        // Exchanges buffer ownership, size, and capacity in constant time.
        void swapWith(DynamicArray& other) {
            T** oldItems = items_;
            int oldSize = size_;
            int oldCapacity = capacity_;

            items_ = other.items_;
            size_ = other.size_;
            capacity_ = other.capacity_;
            other.items_ = oldItems;
            other.size_ = oldSize;
            other.capacity_ = oldCapacity;
        }

    private:
        // The array owns this pointer buffer and the elements at indexes below size_.
        T** items_ = nullptr;
        int size_ = 0;
        int capacity_ = 0;

        // Starts with one slot, then doubles capacity up to the largest int value.
        int nextCapacity() const {
            if (capacity_ == 0) {
                return 1;
            }
            // The largest unsigned int divided by two gives the largest signed int.
            const int maxCapacity = static_cast<int>(static_cast<unsigned int>(-1) / 2);
            if (capacity_ == maxCapacity) {
                throw string("DynamicArray capacity exceeded");
            }
            if (capacity_ > maxCapacity / 2) {
                return maxCapacity;
            }
            return capacity_ * 2;
        }

        // Rejects negative indexes and indexes past the last stored element.
        void checkIndex(int index) const {
            if (index < 0 || index >= size_) {
                throw string("DynamicArray index out of range");
            }
        }
    };

} // namespace papertrail
