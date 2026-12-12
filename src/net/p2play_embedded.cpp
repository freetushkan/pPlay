//
// Embedded P2Play core lifecycle. No TorrServer adapter or state is used here.
//
#include "p2play_embedded.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include "net_http.h"
#include <mutex>
#include <thread>
#include <utility>

#include "../../third_party/P2Play/src/core/p2play.h"
#include "utility.h"

namespace pplay::P2PlayEmbedded {
    namespace {
        enum class WorkerMode { None, Starting, Stopping };

        std::mutex g_mutex;
        std::thread g_worker;
        WorkerMode g_workerMode = WorkerMode::None;
        bool g_workerDone = false;
        bool g_workerSuccess = false;
        bool g_running = false;
        bool g_wanted = false;
        bool g_draining = false;
        bool g_failed = false;
        bool g_shuttingDown = false;
        std::string g_dataDir;
        std::string g_ownerPassword;
        std::string g_ownerToken;
        std::atomic<int> g_httpPort{8660};
        bool g_loopbackOnly = true;

        int fetchPoster(const char *url, const char *resolve, char *body, size_t capacity, size_t *written,
                        char *contentType, size_t contentTypeCapacity, char *location, size_t locationCapacity,
                        char *error, size_t errorCapacity, void *) {
            if (written) *written = 0;
            auto copy = [](char *out, size_t cap, const std::string &value) {
                if (!out || cap == 0) return;
                const size_t n = std::min(cap - 1, value.size());
                std::memcpy(out, value.data(), n);
                out[n] = '\0';
            };
            pplay::Http::Request request;
            request.url = url ? url : "";
            request.context = "http://127.0.0.1:" + std::to_string(g_httpPort.load());
            request.resolve = resolve ? resolve : "";
            request.timeout = 20;
            request.maxSize = capacity;
            request.useNetworkCredentials = false;
            request.followRedirects = false;
            request.useProxy = false;
            request.headers = {"Accept: */*"};
            const std::string origin = pplay::Http::origin(request.url);
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "P2Play: external fetch begin origin=" + origin +
                                " capacity=" + std::to_string(capacity));
            pplay::Http::Response response = pplay::Http::perform(request);
            if (response.body.size() > capacity) {
                pplay::Utility::log(pplay::Utility::LogLevel::Error,
                                    "P2Play: external fetch exceeded callback buffer origin=" + origin +
                                    " bytes=" + std::to_string(response.body.size()) +
                                    " capacity=" + std::to_string(capacity));
                copy(error, errorCapacity, "poster response exceeds configured limit");
                return 0;
            }
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "P2Play: external fetch end origin=" + origin +
                                " status=" + std::to_string(response.status) +
                                " bytes=" + std::to_string(response.body.size()) +
                                " transport_error=" + (response.error.empty() ? "0" : "1"));
            if (!response.body.empty() && body) {
                std::memcpy(body, response.body.data(), response.body.size());
                if (written) *written = response.body.size();
            }
            copy(contentType, contentTypeCapacity, "");
            copy(location, locationCapacity, response.location);
            copy(error, errorCapacity, response.error);
            return static_cast<int>(response.status);
        }

        void logLine(const char *line, void *) {
            Utility::log(Utility::LogLevel::Info, std::string("P2Play: ") + (line != nullptr ? line : ""));
        }

        const char *platformName() {
#if defined(__SWITCH__)
            return "Nintendo Switch";
#elif defined(__PS4__)
            return "PlayStation 4";
#elif defined(__PS5__)
            return "PlayStation 5";
#elif defined(__ANDROID__)
            return "Android";
#elif defined(__LINUX__)
            return "Linux";
#else
            return "pPlay";
#endif
        }

        bool consoleBuild() {
#if defined(__SWITCH__) || defined(__PS4__) || defined(__PS5__)
            return true;
#else
            return false;
#endif
        }

        void startWorkerLocked() {
            const std::string dataDir = g_dataDir;
            const std::string password = g_ownerPassword;
            const std::string ownerToken = g_ownerToken;
            const int httpPort = g_httpPort.load();
            const bool loopbackOnly = g_loopbackOnly;
            g_workerMode = WorkerMode::Starting;
            g_workerDone = false;
            g_workerSuccess = false;
            g_worker = std::thread([dataDir, password, ownerToken, httpPort, loopbackOnly]() {
                const std::string platform = platformName();
                p2play_config config{};
                config.data_dir = dataDir.c_str();
                config.embedded_host = 1;
                config.http_port = httpPort;
                config.loopback_only = loopbackOnly ? 1 : 0;
                config.console = consoleBuild() ? 1 : 0;
                config.platform = platform.c_str();
                config.log = logLine;
                const std::string logPath = Utility::getLogPath();
                config.log_path = logPath.c_str();
                config.owner_password = password.c_str();
                config.owner_token = ownerToken.c_str();
                config.http_get = fetchPoster;
                const auto startedAt = std::chrono::steady_clock::now();
                Utility::log(Utility::LogLevel::Info, "P2Play: embedded core start requested");
                const int result = p2play_start(&config);
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - startedAt).count();
                Utility::log(Utility::LogLevel::Info, "P2Play: embedded core start completed in " +
                        std::to_string(elapsed) + " ms, result=" + std::to_string(result));
                std::lock_guard<std::mutex> lock(g_mutex);
                g_workerSuccess = result == 0;
                g_workerDone = true;
            });
        }

        void stopWorkerLocked() {
            g_workerMode = WorkerMode::Stopping;
            g_workerDone = false;
            g_workerSuccess = false;
            g_worker = std::thread([]() {
                const auto stoppedAt = std::chrono::steady_clock::now();
                Utility::log(Utility::LogLevel::Info, "P2Play: embedded core stop requested after drain");
                p2play_stop();
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - stoppedAt).count();
                Utility::log(Utility::LogLevel::Info, "P2Play: embedded core stop completed in " +
                        std::to_string(elapsed) + " ms");
                std::lock_guard<std::mutex> lock(g_mutex);
                g_workerSuccess = true;
                g_workerDone = true;
            });
        }
    }

    bool activate(const std::string &dataDir, const std::string &ownerPassword,
                  const std::string &ownerToken, int httpPort, bool loopbackOnly) {
        if (httpPort < 1 || httpPort > 65535) return false;
        bool stopAccepting = false;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_shuttingDown) return false;
            const bool changed = g_dataDir != dataDir || g_ownerPassword != ownerPassword ||
                                 g_ownerToken != ownerToken || g_httpPort.load() != httpPort ||
                                 g_loopbackOnly != loopbackOnly;
            const bool wasWanted = g_wanted;
            g_wanted = true;

            if (changed) {
                g_dataDir = dataDir;
                g_ownerPassword = ownerPassword;
                g_ownerToken = ownerToken;
                g_httpPort = httpPort;
                g_loopbackOnly = loopbackOnly;
                g_failed = false;
                if (g_running && !g_draining) {
                    g_draining = true;
                    stopAccepting = true;
                    Utility::log(Utility::LogLevel::Info, "P2Play: embedded settings changed; draining active streams");
                } else if (g_workerMode == WorkerMode::Starting) {
                    g_draining = true;
                }
            } else if (!wasWanted && g_failed) {
                g_failed = false;
            }

            if (ownerPassword.empty()) {
                g_failed = true;
                if (g_running && !g_draining) {
                    g_draining = true;
                    stopAccepting = true;
                }
            } else if (!g_running && g_workerMode == WorkerMode::None && !g_draining && !g_failed) {
                startWorkerLocked();
            }
        }
        if (stopAccepting) {
            p2play_stop_accepting();
        }
        return isReady();
    }

    void deactivate() {
        bool stopAccepting = false;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_wanted = false;
            if (g_running && !g_draining) {
                g_draining = true;
                stopAccepting = true;
                Utility::log(Utility::LogLevel::Info, "P2Play: embedded network deactivated; draining active streams");
            }
        }
        if (stopAccepting) {
            p2play_stop_accepting();
        }
    }

    void update() {
        std::thread completedWorker;
        bool stopAccepting = false;
        bool checkDrain = false;
        bool forceStop = false;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_workerMode != WorkerMode::None && g_workerDone) {
                const WorkerMode completedMode = g_workerMode;
                completedWorker = std::move(g_worker);
                g_workerMode = WorkerMode::None;
                g_workerDone = false;
                if (completedMode == WorkerMode::Starting) {
                    g_running = g_workerSuccess;
                    if (!g_workerSuccess) {
                        g_failed = true;
                        g_draining = false;
                    } else if (!g_wanted || g_draining) {
                        g_draining = true;
                        stopAccepting = true;
                    }
                } else {
                    g_running = false;
                    g_draining = false;
                }
            }

            if (g_running && !g_wanted && !g_draining) {
                g_draining = true;
                stopAccepting = true;
            }
            if (!g_running && !g_wanted && g_workerMode == WorkerMode::None) {
                g_draining = false;
            }
            if (!g_running && g_wanted && !g_draining && g_workerMode == WorkerMode::None && !g_failed) {
                if (!g_ownerPassword.empty()) {
                    startWorkerLocked();
                } else {
                    g_failed = true;
                }
            }
            checkDrain = g_running && g_draining && g_workerMode == WorkerMode::None;
            forceStop = g_shuttingDown;
        }

        if (completedWorker.joinable()) {
            completedWorker.join();
        }
        if (stopAccepting) {
            p2play_stop_accepting();
        }
        // At process exit Core::stop cancels active sockets and torrent waits.
        // Waiting for zero clients first deadlocks on an incomplete HTTP request
        // or a client still streaming. Source switching keeps graceful draining.
        if (checkDrain) {
            const int activeRequests = p2play_active_requests();
            const int activeStreams = p2play_active_streams();
            if (forceStop || (activeRequests == 0 && activeStreams == 0)) {
                Utility::log(Utility::LogLevel::Info, "P2Play: embedded drain complete, active_requests=" +
                        std::to_string(activeRequests) + " active_streams=" + std::to_string(activeStreams));
            }
        }
        if (checkDrain && (forceStop || (p2play_active_requests() == 0 && p2play_active_streams() == 0))) {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_running && g_draining && g_workerMode == WorkerMode::None) {
                stopWorkerLocked();
            }
        }
    }

    bool isReady() {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_running && g_wanted && !g_draining && g_workerMode == WorkerMode::None &&
               p2play_http_port() == g_httpPort.load();
    }

    bool waitUntilReady(int timeoutSeconds) {
        const auto deadline = std::chrono::steady_clock::now()
                              + std::chrono::seconds(std::max(0, timeoutSeconds));
        for (;;) {
            update();
            if (isReady()) {
                return true;
            }
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                if (!g_wanted || g_failed) {
                    return false;
                }
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_shuttingDown = true;
        }
        Utility::shutdownStage("P2Play: shutdown begin");
        deactivate();
        for (;;) {
            update();
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                if (!g_running && g_workerMode == WorkerMode::None && !g_worker.joinable()) {
                    Utility::shutdownStage("P2Play: shutdown complete");
                    return;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
}
