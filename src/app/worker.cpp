//
// Worker threads (see worker.h).
//

#include "worker.h"
#include "platform.h"
#include "utility.h"

#ifdef __SWITCH__

pplay::Worker::Worker(int (*fn)(void *), void *arg, bool runInlineOnFailure) : function(fn), data(arg) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, pplay::Platform::threadStackSize());
    running = pthread_create(&handle, &attr, run, this) == 0;
    pthread_attr_destroy(&attr);
    if (!running) {
        Utility::log(Utility::LogLevel::Error, "Worker: pthread_create failed");
        // Preserve the legacy fallback for operations whose caller waits anyway.
        // Latency-sensitive work can instead be skipped when no thread is available.
        if (runInlineOnFailure) {
            function(data);
        }
    }
}

bool pplay::Worker::isJoinable() const {
    return running;
}

void *pplay::Worker::run(void *self) {
    auto *worker = (Worker *) self;
    worker->function(worker->data);
    return nullptr;
}

void pplay::Worker::join() {
    if (running) {
        pthread_join(handle, nullptr);
        running = false;
    }
}

pplay::Worker::~Worker() {
    join();
}

#else

pplay::Worker::Worker(int (*fn)(void *), void *arg, bool) {
    thread = new c2d::C2DThread(fn, arg);
}

bool pplay::Worker::isJoinable() const {
    return thread != nullptr;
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
