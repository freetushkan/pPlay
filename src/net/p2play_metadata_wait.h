#pragma once

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <utility>

namespace pplay {
namespace P2PlayMetadataWait {

    constexpr int kOverallWaitSeconds = 60;
    constexpr int kMaximumServerWaitSeconds = 15;
    constexpr int kMinimumClientTimeoutSeconds = 3;
    constexpr int kPollIntervalMilliseconds = 250;

    inline int clientTimeoutSeconds(int configuredTimeout) {
        return std::max(kMinimumClientTimeoutSeconds, configuredTimeout);
    }

    inline int serverWaitSeconds(int clientTimeout) {
        return std::max(1, std::min(kMaximumServerWaitSeconds, clientTimeout - 2));
    }

    // Fetch returns true only after a complete file list was parsed. HTTP 504 is
    // the native API's explicit "metadata not ready yet" response and is retryable;
    // auth, transport and other HTTP failures remain immediate errors.
    template <typename Fetch, typename Now, typename Sleep>
    bool waitForMetadata(Fetch &&fetch, Now &&now, Sleep &&sleep,
                         int configuredTimeout, std::string *error) {
        if (!error) return false;
        const int requestTimeout = clientTimeoutSeconds(configuredTimeout);
        const int serverWait = serverWaitSeconds(requestTimeout);
        const auto deadline = now() + std::chrono::seconds(kOverallWaitSeconds);
        std::string lastError;

        do {
            int httpStatus = 0;
            lastError.clear();
            if (fetch(requestTimeout, serverWait, &httpStatus, &lastError)) {
                error->clear();
                return true;
            }
            if (httpStatus != 504) {
                *error = lastError.empty() ? "P2Play metadata request failed" : lastError;
                return false;
            }
            if (now() >= deadline) break;
            sleep(std::chrono::milliseconds(kPollIntervalMilliseconds));
        } while (now() < deadline);

        *error = "P2Play torrent metadata did not become available within " +
                 std::to_string(kOverallWaitSeconds) + " seconds";
        if (!lastError.empty()) *error += ": " + lastError;
        return false;
    }

    template <typename Fetch>
    bool waitForMetadata(Fetch &&fetch, int configuredTimeout, std::string *error) {
        return waitForMetadata(std::forward<Fetch>(fetch),
            [] { return std::chrono::steady_clock::now(); },
            [](std::chrono::milliseconds delay) { std::this_thread::sleep_for(delay); },
            configuredTimeout, error);
    }

} // namespace P2PlayMetadataWait
} // namespace pplay
