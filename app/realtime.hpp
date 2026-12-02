#pragma once

namespace apotheca {

// Ask the OS to run the calling thread ahead of every normal thread
// (SCHED_FIFO on Linux) and to keep the program's memory from being paged
// out. Returns true if the realtime priority was granted. Does nothing and
// returns false on other systems, where the audio library sets its own.
bool makeThreadRealtime(int priority);

// How many helper threads work out tracks beside the audio thread on a machine
// with this many cores (Engine::useWorkers): one core is left for the screen
// and everything else. The program and the SPEED TEST both ask here.
// Three helpers on four cores (owner's SPEED TEST, 0.573, 2026-11-16: the busiest song 59.5% of a
// block on two, 53.8% on three, both with 0 of 1875 blocks late; the screen's thread shares the
// fourth core with the audio thread's own work).
inline int helpersFor(unsigned cores) { return cores >= 4 ? 3 : (cores >= 2 ? 1 : 0); }

// Pinning (owner, 2026-12-02, after SPEED TEST on BUILD 1238 showed rare single late blocks, 9 to 10 ms
// against a 5.33 ms block while the typical block took 4: spikes, not load). On four or more cores the
// audio thread runs alone on the last core; every other thread of the program (the screen, the WiFi page,
// the jobs, the helpers) stays off it, and each helper has a core of its own among the rest. On fewer
// cores nothing is pinned. A core number below 0 means "not pinned".
inline int audioCoreFor(unsigned cores) { return cores >= 4 ? static_cast<int>(cores) - 1 : -1; }
// Helper `index` (0, 1, 2 ...): the cores below the audio core in turn.
inline int helperCoreFor(int index, unsigned cores) {
    const int audio = audioCoreFor(cores);
    return audio > 0 && index >= 0 ? index % audio : -1;
}

// Run the calling thread on `core` alone. False where it cannot be done (not Linux, no such core,
// refused): the thread runs where it ran.
bool pinThisThread(int core);
// Keep the calling thread, and every thread it starts afterwards (they inherit it), off `core`.
// False where it cannot be done. Called first thing in main(), before SDL starts its own threads.
bool keepThisThreadOff(int core);
// Let the calling thread run on every core again (the SPEED TEST's rows without pinning). False where it cannot.
bool unpinThisThread();

} // namespace apotheca
