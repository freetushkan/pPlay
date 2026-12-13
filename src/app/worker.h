//
// Background worker wrapper. FFmpeg paths can request a larger stack; ordinary
// network/JSON tasks use a smaller one to reduce per-thread memory on consoles.
//

#ifndef PPLAY_WORKER_H
#define PPLAY_WORKER_H

#include <atomic>

#ifdef __SWITCH__
#include <pthread.h>
#else
#include "cross2d/c2d.h"
#endif

namespace pplay {

    class Worker {

    public:

        enum class Stack { Normal, Large };

        Worker(int (*function)(void *), void *data, bool runInlineOnFailure = true,
               Stack stack = Stack::Normal);

        bool isJoinable() const;
        bool isFinished() const;

        // joined
        ~Worker();

        void join();

        Worker(const Worker &) = delete;

        Worker &operator=(const Worker &) = delete;

    private:

#ifdef __SWITCH__
        static void *run(void *self);

        int (*function)(void *);
        void *data;
        pthread_t handle{};
        bool running = false;
#else
        static int runC2D(void *self);

        int (*function)(void *);
        void *data;
        c2d::C2DThread *thread = nullptr;
#endif

        std::atomic<bool> finished{false};
    };
}

#endif //PPLAY_WORKER_H
