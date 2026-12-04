#pragma once

#include "DynamicArray.hpp"

namespace papertrail {

    template<class T>
    class Stack {
    public:
        // Pushes a copy of the value onto the top of the stack.
        void push(const T& value) {
            values_.pushBack(value);
        }

        // Removes the top value and copies it to output. Returns false if the stack is empty.
        bool pop(T& output) {
            return values_.popBack(output);
        }

        // Copies the top value to output without removing it. Returns false if the stack is empty.
        bool top(T& output) const {
            if (empty()) {
                return false;
            }

            // The newest value is the last element of the array.
            output = values_[size() - 1];
            return true;
        }

        // Returns the number of values on the stack.
        int size() const { return values_.size(); }

        // Returns true when the stack has no values.
        bool empty() const { return values_.empty(); }

        // Removes all values while keeping the array capacity for future pushes.
        void clear() {
            values_.clear();
        }

    private:
        DynamicArray<T> values_;
    };

} // namespace papertrail
