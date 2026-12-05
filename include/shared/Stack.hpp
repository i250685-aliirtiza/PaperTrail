#pragma once

#include "DynamicArray.hpp"

namespace papertrail {

    template<class T>
    class Stack {
    public:
        //add a copy to the top
        void push(const T& value) {
            values_.pushBack(value);
        }

        //take the top item, false if empty
        bool pop(T& output) {
            return values_.popBack(output);
        }

        //read the top item and leave it there, false if empty
        bool top(T& output) const {
            if (empty()) {
                return false;
            }

            //newest item is at the end of the array
            output = values_[size() - 1];
            return true;
        }

        //number of items on the stack
        int size() const { return values_.size(); }

        //true if theres nothing on the stack
        bool empty() const { return values_.empty(); }

        //clear the items but keep room for more
        void clear() {
            values_.clear();
        }

    private:
        DynamicArray<T> values_;
    };

}
