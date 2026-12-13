#include "core/CrashTrace.h"

#include "core/GameInfo.h"

#ifdef PV_DEBUG_TRACE
#include <csignal>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <unistd.h>

#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define PV_HAVE_BACKTRACE 1
#endif
#endif

namespace pv {

#ifdef PV_DEBUG_TRACE
namespace {

// Written once at start-up: a signal handler must not build strings.
char gHeader[128] = "";

void onCrash(int sig) {
    (void)!write(STDERR_FILENO, gHeader, std::strlen(gHeader));
#ifdef PV_HAVE_BACKTRACE
    void* frames[64];
    int count = backtrace(frames, 64);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
#endif
    // Hand the signal back to the system, so the program still ends the usual way.
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

}  // namespace

void installCrashTrace() {
    std::snprintf(gHeader, sizeof gHeader, "\n%.90s crashed. Stack trace:\n", gameInfo().name.c_str());
    for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) {
        std::signal(sig, onCrash);
    }
}
#else
void installCrashTrace() {}
#endif

}  // namespace pv
