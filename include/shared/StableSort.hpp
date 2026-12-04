#pragma once

#include <cstddef>

namespace papertrail {

    using namespace std;

    template<class T, class Compare>
    class StableSort {
    public:
        // Sorts values in place. compare(a, b) is true when a should come before b.
        // The temporary array needs T to be default-constructible and copy-assignable.
        static void sort(T* values, int count, Compare compare) {
            if (count < 2) {
                return;
            }

            // This local object frees the buffer automatically when sort ends.
            struct MergeBuffer {
                T* items;
                ~MergeBuffer() { delete[] items; }
            };

            // Every merge reuses the same buffer.
            MergeBuffer buffer{new T[count]};
            sortRange(values, buffer.items, 0, count, compare);
        }

    private:
        // Sorts the half-open range [begin, end) by splitting it into two halves.
        static void sortRange(T* values, T* buffer, int begin, int end, Compare& compare) {
            if (end - begin < 2) {
                return;
            }

            int middle = begin + (end - begin) / 2;
            sortRange(values, buffer, begin, middle, compare);
            sortRange(values, buffer, middle, end, compare);
            merge(values, buffer, begin, middle, end, compare);
        }

        // Merges the sorted halves into buffer, then copies the result back to values.
        static void merge(T* values, T* buffer, int begin, int middle,
                          int end, Compare& compare) {
            int left = begin;
            int right = middle;
            int output = begin;

            while (left < middle && right < end) {
                if (compare(values[right], values[left])) {
                    buffer[output++] = values[right++];
                } else {
                    // On a tie, take the left item first to preserve its original order.
                    buffer[output++] = values[left++];
                }
            }

            // Copy the remainder of whichever half still has elements.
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

} // namespace papertrail
