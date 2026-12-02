#pragma once
// TURBO on the SET page (owner, 2026-12-01: "build the TURBO switch, off by default"): the processor's top step,
// 1512 MHz, let in or not. No SDL here, so a test needs none.
//
// The hardware, as our firmware's kernel makes it (os/board/rg40xxv/patches/linux/0200-h700-update-opps.patch):
// the H700's steps run to 1416 MHz; 1512 MHz is marked `turbo-mode`, so Linux keeps it out until its boost
// switch, /sys/devices/system/cpu/cpufreq/boost, says 1 (newer kernels also give each policy its own,
// .../cpufreq/policy0/boost). The governor is "performance": with the switch on, the cores sit at 1512. More
// heat and more battery: that is the owner's call, so it starts OFF and only the SET page turns it on.
//
// Only on our own firmware: Apotheca runs as root there, and the file is written only where the system is ours
// (APOTHECA_OFF_MARK, which only our firmware's `run` sets) and the file is there and can be written. The port on
// a stock firmware touches nothing, and the SET page does not show TURBO. (APOTHECA_TURBO names another file:
// the tests' made-up one, or a firmware that wants a different switch.) Not seen on the handheld yet: whether
// this chip's speed grade has the 1512 step at all (the step's opp-supported-hw); the clock beside ON says.

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace apotheca {

class Turbo {
public:
    Turbo() = default; // not the program's

    // From the environment, as the program starts. `sys` is where sysfs is: "/sys" on the handheld, a made-up
    // folder in the tests.
    template <typename Get>
    static Turbo from(Get get, const std::string& sys = "/sys") {
        Turbo t;
        t.clock_ = sys + "/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq";
        const char* named = get("APOTHECA_TURBO");
        if (named && *named) {
            if (writable(named)) t.file_ = named;
            return t;
        }
        const char* ours = get("APOTHECA_OFF_MARK");
        if (!ours || !*ours) return t; // not our firmware: nothing here is the program's
        const std::string cpufreq = sys + "/devices/system/cpu/cpufreq/";
        for (const char* name : {"boost", "policy0/boost"})
            if (writable(cpufreq + name)) {
                t.file_ = cpufreq + name;
                break;
            }
        return t;
    }
    static Turbo fromEnvironment() { return from([](const char* name) { return std::getenv(name); }); }
    // Here and nothing written: the still and the clip of the row. The clock follows the switch as the real one
    // does: `off` MHz (the top step without the turbo, 1416) until it is turned on, then `on` (1512).
    static Turbo pretend(int off, int on) {
        Turbo t;
        t.pretend_ = off;
        t.pretendOn_ = on;
        return t;
    }

    bool here() const { return pretend_ > 0 || !file_.empty(); }
    // The switch: true if it says so now. Written only when it changes (or the first time).
    bool set(bool on) {
        if (pretend_ > 0) {
            written_ = on ? 1 : 0; // (nothing written: only the clock it reads follows)
            return true;
        }
        if (file_.empty()) return false;
        if (written_ == (on ? 1 : 0)) return true;
        std::FILE* f = std::fopen(file_.c_str(), "w");
        if (!f) return false;
        const bool ok = std::fputs(on ? "1\n" : "0\n", f) >= 0;
        const bool shut = std::fclose(f) == 0; // (sysfs takes the value as the file is shut: a refusal shows here)
        if (!ok || !shut) return false;
        written_ = on ? 1 : 0;
        return true;
    }
    // The first core's clock now, in MHz; 0 when it is not told. Read when asked (the SET page asks as it draws).
    int mhz() const {
        if (pretend_ > 0) return written_ == 1 ? pretendOn_ : pretend_;
        std::FILE* f = std::fopen(clock_.c_str(), "r");
        if (!f) return 0;
        long khz = 0;
        const bool got = std::fscanf(f, "%ld", &khz) == 1;
        std::fclose(f);
        return got && khz > 0 ? static_cast<int>((khz + 500) / 1000) : 0;
    }

private:
    static bool writable(const std::string& path) { return access(path.c_str(), W_OK) == 0; }
    std::string file_;  // the switch; empty: not the program's
    std::string clock_; // scaling_cur_freq, in kHz
    int written_ = -1;  // what was last written: -1 nothing yet
    int pretend_ = 0;   // a still's clock with the switch OFF: here, nothing written
    int pretendOn_ = 0; // and with it ON
};

} // namespace apotheca
