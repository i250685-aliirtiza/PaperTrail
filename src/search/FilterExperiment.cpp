#include "../../include/search/FilterExperiment.hpp"
#include "../../include/search/BloomFilter.hpp"
#include "../../include/shared/Hashing.hpp"
#include <cmath>
#include <string>

using namespace std;

namespace papertrail {

    static const unsigned char MAX_COUNTER = 15;

    static string makeKey(char prefix, uint64_t seed, size_t index) {
        string key;
        key += prefix;
        if (seed != 0) {
            key += to_string(seed);
            key += '_';
        }
        key += to_string(index);
        return key;
    }

    static double theoreticalFalsePositiveRate(size_t slots, size_t hashes, size_t inserts) {
        double m = static_cast<double>(slots);
        double k = static_cast<double>(hashes);
        double n = static_cast<double>(inserts);
        double exponent = -(k * n) / m;
        return pow(1.0 - exp(exponent), k);
    }

    FilterExperimentResult FilterExperiment::runPlain(
        size_t bits,
        size_t hashes,
        size_t inserts,
        size_t probes,
        uint64_t seed
    ) const {
        FilterExperimentResult result{};
        if (bits == 0 || hashes == 0 || probes == 0) {
            result.status = StatusCode::InvalidArgument;
            return result;
        }

        BloomFilter filter(bits, hashes);
        for (size_t index = 0; index < inserts; ++index) {
            string key = makeKey('w', seed, index);
            filter.add(key.c_str());
        }

        size_t falsePositives = 0;
        for (size_t index = 0; index < probes; ++index) {
            string probeKey = makeKey('x', seed, index);
            if (filter.possiblyContains(probeKey.c_str())) {
                ++falsePositives;
            }
        }

        result.status = StatusCode::Success;
        result.measuredRate = static_cast<double>(falsePositives) / static_cast<double>(probes);
        result.theoreticalRate = theoreticalFalsePositiveRate(bits, hashes, inserts);
        result.saturations = 0;
        return result;
    }

    FilterExperimentResult FilterExperiment::runCounting(
        size_t counters,
        size_t hashes,
        size_t inserts,
        size_t probes,
        uint64_t seed
    ) const {
        FilterExperimentResult result{};
        if (counters == 0 || hashes == 0 || probes == 0) {
            result.status = StatusCode::InvalidArgument;
            return result;
        }

        unsigned char* counts = new unsigned char[counters];
        for (size_t index = 0; index < counters; ++index) {
            counts[index] = 0;
        }

        for (size_t index = 0; index < inserts; ++index) {
            string key = makeKey('w', seed, index);
            uint32_t h1 = fnv1a32(key);
            uint32_t h2 = djb2(key);
            for (size_t h = 0; h < hashes; ++h) {
                size_t pos = bloomPosition(h1, h2, h, counters);
                if (counts[pos] < MAX_COUNTER) {
                    ++counts[pos];
                }
            }
        }

        size_t saturations = 0;
        for (size_t index = 0; index < counters; ++index) {
            if (counts[index] == MAX_COUNTER) {
                ++saturations;
            }
        }

        size_t falsePositives = 0;
        for (size_t index = 0; index < probes; ++index) {
            string probeKey = makeKey('x', seed, index);
            uint32_t h1 = fnv1a32(probeKey);
            uint32_t h2 = djb2(probeKey);
            bool allNonZero = true;
            for (size_t h = 0; h < hashes; ++h) {
                size_t pos = bloomPosition(h1, h2, h, counters);
                if (counts[pos] == 0) {
                    allNonZero = false;
                    break;
                }
            }
            if (allNonZero) {
                ++falsePositives;
            }
        }

        delete[] counts;

        result.status = StatusCode::Success;
        result.measuredRate = static_cast<double>(falsePositives) / static_cast<double>(probes);
        result.theoreticalRate = theoreticalFalsePositiveRate(counters, hashes, inserts);
        result.saturations = saturations;
        return result;
    }

}