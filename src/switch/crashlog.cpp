//
// Nintendo Switch exception diagnostics (libnx).
//

#if defined(__SWITCH__)

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <system_error>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <switch.h>
#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
#include <switch/arm/thread_context.h>
#endif
#include <switch/kernel/svc.h>
#include <unistd.h>

#include "crashlog.h"

#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
extern "C" {
    // libnx calls this stack when a fatal user-mode exception occurs.
    alignas(16) uint8_t __nx_exception_stack[0x10000];
    uint64_t __nx_exception_stack_size = sizeof(__nx_exception_stack);
    uint32_t __nx_exception_ignoredebug = 1;
}
#endif

namespace {

    constexpr size_t MaxPath = 512;
    int crashFd = -1;
    char crashPath[MaxPath] = {};
#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
    uint32_t exceptionInProgress = 0;
#endif

    void writeAll(const char *data, size_t size) {
        if (crashFd < 0 || data == nullptr) {
            return;
        }
        while (size > 0) {
            ssize_t written = write(crashFd, data, size);
            if (written <= 0) {
                return;
            }
            data += written;
            size -= (size_t) written;
        }
    }

    void logLine(const char *line) {
        if (line == nullptr) {
            return;
        }
        const size_t size = strlen(line);
        writeAll(line, size);
        svcOutputDebugString(line, size);
    }

#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
    __attribute__((noinline)) void logTerminateStack() noexcept;
#endif

    std::terminate_handler previousTerminateHandler = nullptr;

    void logUncaughtException(const std::exception &e,
                              const std::error_code *code = nullptr) {
        logLine(code != nullptr
                    ? "Termination reason: uncaught std::system_error\n"
                    : "Termination reason: uncaught std::exception\n");
        if (code != nullptr) {
            const std::string message = code->message();
            char detail[512];
            snprintf(detail, sizeof(detail),
                     "System error: value=%d category=%s message=%s\n",
                     code->value(), code->category().name(), message.c_str());
            logLine(detail);
        }
        if (const char *what = e.what()) {
            writeAll("what: ", sizeof("what: ") - 1);
            writeAll(what, strlen(what));
            writeAll("\n", 1);
        }
    }

    // C++ termination (for example an exception escaping a worker thread) does not
    // necessarily arrive through libnx's CPU exception callback. Preserve a minimal
    // report before delegating to the runtime's original terminate handler.
    void terminateHandler() noexcept {
        logLine("\n========== pPlay Switch std::terminate ==========\n");
#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
        logTerminateStack();
#endif
        const std::exception_ptr current = std::current_exception();
        if (current) {
            try {
                std::rethrow_exception(current);
            } catch (const std::system_error &e) {
                logUncaughtException(e, &e.code());
            } catch (const std::exception &e) {
                logUncaughtException(e);
            } catch (...) {
                logLine("Termination reason: uncaught non-standard exception\n");
            }
        } else {
            logLine("Termination reason: no active C++ exception\n");
        }
        if (crashFd >= 0) {
            fsync(crashFd);
        }
        if (previousTerminateHandler != nullptr &&
            previousTerminateHandler != terminateHandler) {
            previousTerminateHandler();
        }
        std::abort();
    }

    // Distinguish a normal C/C++ runtime exit from an abrupt process termination.
    void processExitMarker() noexcept {
        static constexpr char marker[] =
            "\n========== pPlay Switch C runtime exit ==========\n";
        writeAll(marker, sizeof(marker) - 1);
        if (crashFd >= 0) {
            fsync(crashFd);
        }
    }

#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
    constexpr int MaxFrames = 32;
    constexpr uintptr_t MaxFrameGap = 1024 * 1024;

    void logFrame(int index, uintptr_t address, const char *kind) {
        char line[128];
        snprintf(line, sizeof(line), "  #%02d %-3s 0x%016llx\n",
                 index, kind, (unsigned long long) address);
        logLine(line);
    }

    bool readFrame(uintptr_t fp, uintptr_t *previous, uintptr_t *lr) {
        if (fp == 0 || (fp & 0x0f) != 0) {
            return false;
        }

        MemoryInfo info {};
        uint32_t pageInfo = 0;
        if (R_FAILED(svcQueryMemory(&info, &pageInfo, fp))) {
            return false;
        }
        if ((info.perm & Perm_R) == 0 || fp < info.addr || fp > info.addr + info.size) {
            return false;
        }
        if (info.addr + info.size - fp < 2 * sizeof(uintptr_t)) {
            return false;
        }

        uintptr_t record[2] = {};
        memcpy(record, (const void *) fp, sizeof(record));
        *previous = record[0];
        *lr = record[1];
        if (*previous <= fp || *previous - fp > MaxFrameGap) {
            return false;
        }
        return true;
    }
    __attribute__((noinline)) void logTerminateStack() noexcept {
        logLine("Termination stack (frame-pointer walk):\n");
        uintptr_t fp = (uintptr_t) __builtin_frame_address(0);
        uintptr_t previous = 0;
        uintptr_t lr = 0;
        int frame = 0;
        while (frame < 12 && readFrame(fp, &previous, &lr)) {
            logFrame(frame++, lr, "LR");
            fp = previous;
        }
        if (frame == 0) {
            logLine("Termination stack unavailable\n");
        }
    }

#endif

} // namespace

#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
extern "C" void __libnx_exception_handler(ThreadExceptionDump *ctx) {
    if (__atomic_exchange_n(&exceptionInProgress, 1, __ATOMIC_RELAXED) != 0) {
        svcOutputDebugString("pPlay: nested exception while writing crash report\n",
                             sizeof("pPlay: nested exception while writing crash report\n") - 1);
        return;
    }

    if (ctx == nullptr) {
        logLine("\n========== pPlay Switch exception (no context) ==========\n");
        return;
    }

    char line[256];
    snprintf(line, sizeof(line),
             "\n========== pPlay Switch fatal exception ==========\n"
             "Error description: 0x%08x\n"
             "PC: 0x%016llx\nLR: 0x%016llx\nFP: 0x%016llx\nSP: 0x%016llx\n"
             "Fault address: 0x%016llx\nESR: 0x%08x\nPSTATE: 0x%08x\n",
             ctx->error_desc,
             (unsigned long long) ctx->pc.x,
             (unsigned long long) ctx->lr.x,
             (unsigned long long) ctx->fp.x,
             (unsigned long long) ctx->sp.x,
             (unsigned long long) ctx->far.x,
             ctx->esr, ctx->pstate);
    logLine(line);

    MemoryInfo pcInfo {};
    uint32_t pcPageInfo = 0;
    if (R_SUCCEEDED(svcQueryMemory(&pcInfo, &pcPageInfo, ctx->pc.x))) {
        const uintptr_t pc = (uintptr_t) ctx->pc.x;
        snprintf(line, sizeof(line),
                 "PC mapping: base=0x%016llx size=0x%llx offset=0x%llx perm=0x%x\n",
                 (unsigned long long) pcInfo.addr,
                 (unsigned long long) pcInfo.size,
                 (unsigned long long) (pc - pcInfo.addr), pcInfo.perm);
        logLine(line);
    }
    for (int reg = 0; reg < 29; reg += 2) {
        const unsigned long long first = (unsigned long long) ctx->cpu_gprs[reg].x;
        const unsigned long long second = reg + 1 < 29
                                                  ? (unsigned long long) ctx->cpu_gprs[reg + 1].x
                                                  : 0;
        snprintf(line, sizeof(line), "x%-2d=0x%016llx x%-2d=0x%016llx\n",
                 reg, first, reg + 1, second);
        logLine(line);
    }

    logFrame(0, (uintptr_t) ctx->pc.x, "PC");
    uintptr_t fp = (uintptr_t) ctx->fp.x;
    uintptr_t previous = 0;
    uintptr_t lr = (uintptr_t) ctx->lr.x;
    logFrame(1, lr, "LR");

    for (int i = 2; i < MaxFrames; i++) {
        if (!readFrame(fp, &previous, &lr)) {
            break;
        }
        logFrame(i, lr, "LR");
        fp = previous;
    }

    const char *reportPath = crashPath[0] ? crashPath : "(unavailable)";
    constexpr int reportPathMax = (int) sizeof(line) - (int) sizeof("Crash report: \n========== end crash report ==========\n");
    snprintf(line, sizeof(line),
             "Crash report: %.*s\n========== end crash report ==========\n",
             reportPathMax, reportPath);
    logLine(line);
    if (crashFd >= 0) {
        fsync(crashFd);
    }
    // libnx's exception trampoline issues svcBreak(Panic) after this handler returns.
}
#endif

void pplay::CrashLog::install(const std::string &logPath) {
    if (crashFd >= 0) {
        return;
    }
    const size_t copySize = std::min(logPath.size(), sizeof(crashPath) - 1);
    memcpy(crashPath, logPath.data(), copySize);
    crashPath[copySize] = '\0';

    crashFd = open(crashPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    char line[768];
    if (crashFd >= 0) {
        previousTerminateHandler = std::set_terminate(terminateHandler);
        if (std::atexit(processExitMarker) != 0) {
            logLine("pPlay CrashLog: cannot register C runtime exit marker\n");
        }
        logLine("\n========== pPlay Switch session ==========\n");
#ifdef APP_VERSION_FULL
        snprintf(line, sizeof(line), "Build: %s\n", APP_VERSION_FULL);
        logLine(line);
#endif
#ifdef APP_SOURCE_COMMIT
        snprintf(line, sizeof(line),
                 "Commit: %s\n"
                 "Source: https://github.com/freetushkan/pPlay/commit/%s\n",
                 APP_SOURCE_COMMIT, APP_SOURCE_COMMIT);
        logLine(line);
#endif
#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER
        logLine("Exception handler: pPlay custom\n");
#else
        logLine("Exception handler: libnx default (pPlay handler disabled)\n");
#endif
        snprintf(line, sizeof(line),
                 "Crash report: %s\n==========================================\n",
                 crashPath);
        logLine(line);
    } else {
        snprintf(line, sizeof(line), "pPlay CrashLog: cannot open %s\n", crashPath);
        svcOutputDebugString(line, strlen(line));
    }
}

#else

#include "crashlog.h"
void pplay::CrashLog::install(const std::string &) {}

#endif
