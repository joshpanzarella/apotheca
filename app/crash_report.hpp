// What the program was doing when it died or froze, written to the card for the owner to send (2026-11-25: the
// firmware's Apotheca stopped with a trap, code 133, after locking up on the FX screen's FILTER, and nothing on the
// desk or under qemu did it). 2026-11-29: a freeze with a stuck loud note and a reboot, twice (BUILD 1020 and
// 1032), with nothing here and nowhere else: no STALL (so no main-thread spin over 3 s), no signal, healthy
// battery, empty ramoops. The heartbeat file below and the engine's orphan rule are for the next one.
//
//   install(folder)   once, on the handheld: a death by a signal (a trap, a fault, an abort) writes
//                     folder/crash.txt; a main loop that has not passed for kStallMs writes a STALL there too,
//                     with where the loop is stuck, and again every kStallAgainMs while it stays stuck
//   alive()           each pass of the main loop
//   note(...)         a line for the trail: the last kTrail of them go into every report (the presses, the screen)
//
// Each report has the signal, the program counter and the return address, the call chain as glibc's backtrace()
// finds it (addresses and names), the trail, and the process's memory map, so an address in a library can be
// looked up against the build's own copy. Nothing here allocates once installed: the handler writes with write().
#pragma once

#include <string>

namespace crash {

constexpr int kTrail = 48;
constexpr unsigned kStallMs = 3000, kStallAgainMs = 10000;

void install(const std::string& folder);
void alive();
void note(const char* format, ...) __attribute__((format(printf, 1, 2)));

// A heartbeat for a death that leaves no other trace (2026-11-29: a freeze and a reboot with
// nothing in crash.txt): folder/heartbeat, one line a second (everyMs in tests) with two clocks,
// each line fsync'd at once so a hard cut keeps the tail:
//
//   boot                  a run begins (the cut sits between the last line before it and this one)
//   <wall> <alive>        now, and the main loop's last pass, both ms since boot
//
// Read after: alive within a second or two of wall at the cut means the main loop was passing
// (the death came from below it: kernel, power); alive seconds behind means it was stuck.
// Appended, trimmed to the last lines at the start, so the file stays small. Its own thread, so
// a wedged card stalls it and nothing else. Start once (main.cpp, beside install); stop is for
// tests (the thread ends at its next tick).
void heartbeatStart(const std::string& folder, unsigned everyMs = 1000);
void heartbeatStop();

} // namespace crash
