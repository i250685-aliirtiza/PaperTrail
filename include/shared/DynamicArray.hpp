#pragma once

#include <cstddef>
#include <string>
#include <utility>

namespace papertrail {

    using namespace std;

    template<class T>
    class DynamicArray {
    public:
        //start with no buffer
        DynamicArray() {}

        //delete each item first, then the pointer array
        ~DynamicArray() {
            clear();
            delete[] items_;
        }

        //copy each item into its own allocation
        DynamicArray(const DynamicArray& other) : DynamicArray() {
            reserve(other.capacity_);
            for (int index = 0; index < other.size_; ++index) {
                pushBack(other[index]);
            }
        }

        //take the other buffer and leave the other array empty
        DynamicArray(DynamicArray&& other) {
            swapWith(other);
        }

        //deep copy unless its the same array
        DynamicArray& operator=(const DynamicArray& other) {
            if (this != &other) {
                //copy first, then let the temp clean up the old items
                DynamicArray copy(other);
                swapWith(copy);
            }
            return *this;
        }

        //take the other buffer and free the old one
        DynamicArray& operator=(DynamicArray&& other) {
            if (this != &other) {
                DynamicArray moved(move(other));
                swapWith(moved);
            }
            return *this;
        }

        //number of items stored
        int size() const { return size_; }
        //number of slots in the buffer
        int capacity() const { return capacity_; }
        //true when there are no items
        bool empty() const { return size_ == 0; }

        //check the index and give back a writable reference
        T& get(int index) {
            checkIndex(index);
            return (*this)[index];
        }

        //check the index and give back a read only reference
        const T& get(int index) const {
            checkIndex(index);
            return (*this)[index];
        }

        //writable reference, caller checks the index
        T& operator[](int index) { return *items_[index]; }
        //read only reference, caller checks the index
        const T& operator[](int index) const { return *items_[index]; }

        //add a copy at the end, grow if full
        void pushBack(const T& value) {
            //temp owner frees the copy if growing fails
            struct PendingItem {
                T* item;
                ~PendingItem() { delete item; }
            };
            PendingItem pending{new T(value)};

            if (size_ == capacity_) {
                reserve(nextCapacity());
            }

            //array owns the new item now
            items_[size_] = pending.item;
            pending.item = nullptr;
            ++size_;
        }

        //take the last item, false if empty
        bool popBack(T& output) {
            if (empty()) {
                return false;
            }

            //copy first so a failed copy leaves the item alone
            output = *items_[size_ - 1];
            --size_;
            delete items_[size_];
            return true;
        }

        //shift pointers left to fill the gap, then delete the item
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

        //make room without changing item order
        void reserve(int requested) {
            if (requested < 0) {
                throw string("DynamicArray capacity cannot be negative");
            }
            if (requested <= capacity_) {
                return;
            }

            //bigger pointer array, same item addresses
            T** expanded = new T * [requested];
            for (int index = 0; index < size_; ++index) {
                expanded[index] = items_[index];
            }

            delete[] items_;
            items_ = expanded;
            capacity_ = requested;
        }

        //delete the items and keep the buffer
        void clear() {
            while (size_ != 0) {
                --size_;
                delete items_[size_];
            }
        }

        //swap pointers and counts in constant time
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
        //owns the buffer and the items below size_
        T** items_ = nullptr;
        int size_ = 0;
        int capacity_ = 0;

        //start at one slot then double up to the int limit
        int nextCapacity() const {
            if (capacity_ == 0) {
                return 1;
            }
            //get the int limit from half of unsigned max
            const int maxCapacity = static_cast<int>(static_cast<unsigned int>(-1) / 2);
            if (capacity_ == maxCapacity) {
                throw string("DynamicArray capacity exceeded");
            }
            if (capacity_ > maxCapacity / 2) {
                return maxCapacity;
            }
            return capacity_ * 2;
        }

        //check for indexes outside the used slots
        void checkIndex(int index) const {
            if (index < 0 || index >= size_) {
                throw string("DynamicArray index out of range");
            }
        }
    };

} //namespace papertrail
