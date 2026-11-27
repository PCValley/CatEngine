#include "core/CrashTrace.h"

#ifdef PV_DEBUG_TRACE
#include <csignal>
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

void onCrash(int sig) {
    static const char kHeader[] = "\nPCValley crashed. Stack trace:\n";
    (void)!write(STDERR_FILENO, kHeader, sizeof kHeader - 1);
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
    for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) {
        std::signal(sig, onCrash);
    }
}
#else
void installCrashTrace() {}
#endif

}  // namespace pv
