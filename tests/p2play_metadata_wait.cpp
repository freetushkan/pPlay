#include "p2play_metadata_wait.h"

#include <cassert>
#include <chrono>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;

int main() {
    using pplay::P2PlayMetadataWait::waitForMetadata;

    assert(pplay::P2PlayMetadataWait::clientTimeoutSeconds(1) == 3);
    assert(pplay::P2PlayMetadataWait::clientTimeoutSeconds(12) == 12);
    assert(pplay::P2PlayMetadataWait::serverWaitSeconds(3) == 1);
    assert(pplay::P2PlayMetadataWait::serverWaitSeconds(12) == 10);
    assert(pplay::P2PlayMetadataWait::serverWaitSeconds(60) == 15);

    // Mobile/slow DHT: metadata is not ready on the first two bounded waits,
    // then a later request returns a complete file list.
    {
        auto current = Clock::time_point{};
        std::vector<int> statuses;
        std::vector<int> requestTimeouts, serverWaits;
        int calls = 0;
        std::string error = "stale";
        const bool ok = waitForMetadata(
            [&](int requestTimeout, int serverWait, int *status, std::string *) {
                ++calls;
                requestTimeouts.push_back(requestTimeout);
                serverWaits.push_back(serverWait);
                *status = calls < 3 ? 504 : 200;
                return calls == 3;
            },
            [&] { return current; },
            [&](std::chrono::milliseconds delay) { current += delay; },
            2, &error);
        assert(ok);
        assert(error.empty());
        assert(calls == 3);
        assert(requestTimeouts == std::vector<int>({3, 3, 3}));
        assert(serverWaits == std::vector<int>({1, 1, 1}));
    }

    // A non-504 HTTP/transport failure must not be hidden by retrying it.
    {
        auto current = Clock::time_point{};
        int calls = 0;
        std::string error;
        const bool ok = waitForMetadata(
            [&](int, int, int *status, std::string *message) {
                ++calls;
                *status = 401;
                *message = "authentication failed";
                return false;
            },
            [&] { return current; },
            [&](std::chrono::milliseconds delay) { current += delay; },
            10, &error);
        assert(!ok);
        assert(calls == 1);
        assert(error == "authentication failed");
    }

    // Repeated "not ready yet" responses stop at the documented overall bound.
    {
        auto current = Clock::time_point{};
        int calls = 0;
        std::string error;
        const bool ok = waitForMetadata(
            [&](int, int, int *status, std::string *message) {
                ++calls;
                *status = 504;
                *message = "metadata not ready";
                return false;
            },
            [&] { return current; },
            [&](std::chrono::milliseconds delay) { current += delay; },
            20, &error);
        assert(!ok);
        assert(calls > 1);
        assert(current <= Clock::time_point{} + std::chrono::seconds(60));
        assert(error.find("within 60 seconds") != std::string::npos);
    }

    return 0;
}
