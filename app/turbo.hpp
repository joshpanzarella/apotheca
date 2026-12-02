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
        t.boostSteps_ = sys + "/devices/system/cpu/cpu0/cpufreq/scaling_boost_frequencies";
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
    // Here and nothing written: the stills of the row (`mhz` off, `boost` on; boost 0: a chip without the step).
    static Turbo pretend(int mhz, int boost = 1512) {
        Turbo t;
        t.pretend_ = mhz, t.pretendBoost_ = boost > 0 ? boost : mhz;
        t.pretendNone_ = boost <= 0;
        return t;
    }

    bool here() const { return pretend_ > 0 || !file_.empty(); }
    // The switch: true if it says so now. Written only when it changes (or the first time).
    bool set(bool on) {
        if (pretend_ > 0) {
            pretendOn_ = on && !pretendNone_;
            return !on || !pretendNone_;
        }
        if (file_.empty()) return false;
        // ON is never written on a chip that lists no faster step (owner, 2026-12-02: a build "wouldn't start on the
        // handheld" with TURBO left on, on a chip without the 1512 step): there is nothing to let in, and the kernel is
        // not asked. OFF is always written (it is the kernel's own state anyway).
        if (on && boostMhz() == 0) return false;
        if (written_ == (on ? 1 : 0)) return true;
        std::FILE* f = std::fopen(file_.c_str(), "w");
        if (!f) return false;
        const bool ok = std::fputs(on ? "1\n" : "0\n", f) >= 0;
        const bool shut = std::fclose(f) == 0; // (sysfs takes the value as the file is shut: a refusal shows here)
        if (!ok || !shut) return false;
        written_ = on ? 1 : 0;
        return true;
    }
    // The fastest step the kernel holds back for the switch, in MHz (scaling_boost_frequencies); 0 when it lists
    // none: this chip's speed grade has no step past 1416 (the 1512 step's opp-supported-hw did not match it), and
    // turning the switch on changes nothing (owner, 2026-12-02: "it still says 1416 when I turn the TURBO on").
    int boostMhz() const {
        if (pretend_ > 0) return pretendNone_ ? 0 : pretendBoost_;
        return mhzIn(boostSteps_, true);
    }
    // The first core's clock now, in MHz; 0 when it is not told. Read when asked (the SET page asks as it draws).
    int mhz() const {
        if (pretend_ > 0) return pretendOn_ ? pretendBoost_ : pretend_;
        return mhzIn(clock_, false);
    }

private:
    // The kHz numbers in a file, as MHz: the first, or the largest of a list.
    static int mhzIn(const std::string& path, bool largest) {
        std::FILE* f = std::fopen(path.c_str(), "r");
        if (!f) return 0;
        long khz = 0, most = 0;
        while (std::fscanf(f, "%ld", &khz) == 1) {
            if (khz > most) most = khz;
            if (!largest) break;
        }
        std::fclose(f);
        return most > 0 ? static_cast<int>((most + 500) / 1000) : 0;
    }

    static bool writable(const std::string& path) { return access(path.c_str(), W_OK) == 0; }
    std::string file_;  // the switch; empty: not the program's
    std::string clock_; // scaling_cur_freq, in kHz
    std::string boostSteps_; // scaling_boost_frequencies, in kHz (none listed: no step to let in)
    int written_ = -1;  // what was last written: -1 nothing yet
    int pretend_ = 0;   // a still's clock: here, nothing written
    int pretendBoost_ = 0;
    bool pretendOn_ = false, pretendNone_ = false;
};

} // namespace apotheca
