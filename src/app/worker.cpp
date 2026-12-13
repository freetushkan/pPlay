//
// Worker threads (see worker.h).
//

#include <cerrno>
#include <cstring>
#include <string>

#include "worker.h"
#include "platform.h"
#include "utility.h"

#ifdef __SWITCH__
#include <switch.h>

namespace {

    constexpr size_t NORMAL_WORKER_STACK_SIZE = 2 * 1024 * 1024;

    std::atomic<int> activeWorkers{0};
    std::atomic<int> joinableWorkers{0};

    long long switchInfoValue(InfoType type) {
        u64 value = 0;
        if (R_FAILED(svcGetInfo(&value, type, CUR_PROCESS_HANDLE, 0))) {
            return -1;
        }
        return static_cast<long long>(value);
    }

    std::string switchThreadDiagnostics() {
        std::string result =
            ", pplay_active=" + std::to_string(activeWorkers.load()) +
            ", pplay_joinable=" + std::to_string(joinableWorkers.load());

        if (hosversionAtLeast(11, 0, 0)) {
            const long long freeThreads = switchInfoValue(InfoType_FreeThreadCount);
            if (freeThreads >= 0) {
                result += ", free_threads=" + std::to_string(freeThreads);
            }
        }

        const long long usedMemory = switchInfoValue(InfoType_UsedMemorySize);
        const long long totalMemory = switchInfoValue(InfoType_TotalMemorySize);
        if (usedMemory >= 0 && totalMemory > 0) {
            result += ", memory=" + std::to_string(usedMemory / (1024 * 1024)) +
                      "/" + std::to_string(totalMemory / (1024 * 1024)) + " MiB";
        }
        return result;
    }

    std::string errorText(int error) {
        const char *description = std::strerror(error);
        return "error=" + std::to_string(error) +
               (description != nullptr ? " (" + std::string(description) + ")" : "");
    }
}

pplay::Worker::Worker(int (*fn)(void *), void *arg, bool runInlineOnFailure, Stack stack)
    : function(fn), data(arg) {
    pthread_attr_t attr{};
    bool attrInitialized = false;
    const size_t stackSize = stack == Stack::Large
        ? pplay::Platform::threadStackSize()
        : NORMAL_WORKER_STACK_SIZE;
    const char *failedStage = "pthread_attr_init";
    int error = pthread_attr_init(&attr);
    attrInitialized = error == 0;

    if (error == 0) {
        failedStage = "pthread_attr_setstacksize";
        error = pthread_attr_setstacksize(&attr, stackSize);
    }
    if (error == 0) {
        failedStage = "pthread_create";
        // Count before create: the new thread can finish before pthread_create returns.
        activeWorkers.fetch_add(1);
        error = pthread_create(&handle, &attr, run, this);
        if (error == 0) {
            running = true;
            joinableWorkers.fetch_add(1);
        } else {
            activeWorkers.fetch_sub(1);
        }
    }

    if (attrInitialized) {
        pthread_attr_destroy(&attr);
    }

    if (!running) {
        Utility::log(Utility::LogLevel::Error,
                     std::string("Worker: ") + failedStage + " failed: " + errorText(error) +
                     ", stack=" + std::to_string(stackSize) + " bytes" + switchThreadDiagnostics());
        if (runInlineOnFailure) {
            // Preserve legacy behavior for callers that require the callback to complete.
            function(data);
        }
        finished.store(true, std::memory_order_release);
    }
}

bool pplay::Worker::isJoinable() const {
    return running;
}

bool pplay::Worker::isFinished() const {
    return finished.load(std::memory_order_acquire);
}

void *pplay::Worker::run(void *self) {
    auto *worker = static_cast<Worker *>(self);
    worker->function(worker->data);
    worker->finished.store(true, std::memory_order_release);
    activeWorkers.fetch_sub(1);
    return nullptr;
}

void pplay::Worker::join() {
    if (running) {
        pthread_join(handle, nullptr);
        running = false;
        joinableWorkers.fetch_sub(1);
    }
}

pplay::Worker::~Worker() {
    join();
}

#else

pplay::Worker::Worker(int (*fn)(void *), void *arg, bool, Stack)
    : function(fn), data(arg) {
    thread = new c2d::C2DThread(runC2D, this);
}

int pplay::Worker::runC2D(void *self) {
    auto *worker = static_cast<Worker *>(self);
    const int result = worker->function(worker->data);
    worker->finished.store(true, std::memory_order_release);
    return result;
}

bool pplay::Worker::isJoinable() const {
    return thread != nullptr;
}

bool pplay::Worker::isFinished() const {
    return finished.load(std::memory_order_acquire);
}

void pplay::Worker::join() {
    if (thread != nullptr) {
        thread->join();
        delete (thread);
        thread = nullptr;
    }
}

pplay::Worker::~Worker() {
    join();
}

#endif
