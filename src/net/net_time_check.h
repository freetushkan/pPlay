// Ordered HTTP Date fail-over; time_t is UTC epoch seconds.
#ifndef PPLAY_NET_TIME_CHECK_H
#define PPLAY_NET_TIME_CHECK_H

#include <cstdlib>
#include <vector>

namespace pplay::NetTimeCheck {
    struct Sample { long long local = 0; long long network = 0; };
    struct Result {
        bool consensus = false; // first usable endpoint returned a Date
        bool warning = false;
        long long offset = 0; // local - network
        long long local = 0;
        long long network = 0;
        size_t agreeing = 0; // one selected source
    };

    // Samples are in fail-over order. Use the first valid Date response only;
    // a later endpoint with a stale/intercepted Date must not change the result.
    inline Result evaluate(const std::vector<Sample> &input,
                           long long maxDriftSeconds = 3600) {
        for (const auto &sample : input) {
            if (sample.local <= 0 || sample.network <= 0) continue;
            Result result;
            result.consensus = true;
            result.offset = sample.local - sample.network;
            result.local = sample.local;
            result.network = sample.network;
            result.agreeing = 1;
            result.warning = std::llabs(result.offset) > maxDriftSeconds;
            return result;
        }
        return {};
    }
} // namespace pplay::NetTimeCheck

#endif // PPLAY_NET_TIME_CHECK_H
