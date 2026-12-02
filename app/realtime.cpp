#include "realtime.hpp"

#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace apotheca {

bool makeThreadRealtime(int priority) {
#if defined(__linux__)
    mlockall(MCL_CURRENT | MCL_FUTURE); // best effort; fine if refused
    sched_param param = {};
    param.sched_priority = priority;
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &param) == 0;
#else
    (void)priority;
    return false;
#endif
}

#if defined(__linux__)
static int onlineCores() {
    const long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 && n <= CPU_SETSIZE ? static_cast<int>(n) : 0;
}
#endif

bool pinThisThread(int core) {
#if defined(__linux__)
    if (core < 0 || core >= onlineCores()) return false;
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(core, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof set, &set) == 0;
#else
    (void)core;
    return false;
#endif
}

bool keepThisThreadOff(int core) {
#if defined(__linux__)
    const int cores = onlineCores();
    if (core < 0 || core >= cores || cores < 2) return false;
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int c = 0; c < cores; ++c)
        if (c != core) CPU_SET(c, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof set, &set) == 0;
#else
    (void)core;
    return false;
#endif
}

bool unpinThisThread() {
#if defined(__linux__)
    const int cores = onlineCores();
    if (cores < 1) return false;
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int c = 0; c < cores; ++c) CPU_SET(c, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof set, &set) == 0;
#else
    return false;
#endif
}

} // namespace apotheca
