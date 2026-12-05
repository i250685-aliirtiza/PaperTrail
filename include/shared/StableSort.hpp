#pragma once

#include <cstddef>

namespace papertrail {

    using namespace std;

    template<class T, class Compare>
    class StableSort {
    public:
        //sorts in place, compare(a, b) says if a goes before b
        //buffer needs default construction and copy assignment
        static void sort(T* values, int count, Compare compare) {
            if (count < 2) {
                return;
            }

            //local owner frees the buffer when sorting ends
            struct MergeBuffer {
                T* items;
                ~MergeBuffer() { delete[] items; }
            };

            //one buffer for all merges
            MergeBuffer buffer{new T[count]};
            sortRange(values, buffer.items, 0, count, compare);
        }

    private:
        //begin is included, end is left out
        static void sortRange(T* values, T* buffer, int begin, int end, Compare& compare) {
            if (end - begin < 2) {
                return;
            }

            int middle = begin + (end - begin) / 2;
            sortRange(values, buffer, begin, middle, compare);
            sortRange(values, buffer, middle, end, compare);
            merge(values, buffer, begin, middle, end, compare);
        }

        //merge into buffer then copy back to values
        static void merge(T* values, T* buffer, int begin, int middle,
                          int end, Compare& compare) {
            int left = begin;
            int right = middle;
            int output = begin;

            while (left < middle && right < end) {
                if (compare(values[right], values[left])) {
                    buffer[output++] = values[right++];
                } else {
                    //tie goes to the left item since it was there first
                    buffer[output++] = values[left++];
                }
            }

            //copy whats left on either side
            while (left < middle) {
                buffer[output++] = values[left++];
            }
            while (right < end) {
                buffer[output++] = values[right++];
            }

            for (int index = begin; index < end; ++index) {
                values[index] = buffer[index];
            }
        }
    };

} //namespace papertrail
