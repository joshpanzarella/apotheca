// DELAY: echoes in time with the song (the DELAY family's CLEAN type).
//
//   TIME      six choices, in time with the song: 1/16, 1/8, 1/8 DOT, 1/4, 1/4 DOT, 1/2
//   FEEDBACK  how much of each echo is in the next: 0 to 0.9
//   TONE      each repeat a little duller: a high cut in the loop, 600 Hz to 18 kHz
//   MIX       how loud the echoes are beside the sound (on a bus: their level, and no dry sound)
//
// Its settings glide (2026-12-01, docs/plans/drive-quality.md; the owner had lifted the pin on the old five):
// FEEDBACK, TONE and MIX slide for about 20 ms on the TICK (every 16 samples counted from its start), so MIX
// jumped by a scene change is no click (+20 dB over the steady sound above 5 kHz before). A new TIME, or a new
// tempo, is a 30 ms crossfade from where the echoes were read to where they now are (a clean delay's way: TAPE
// and PING bend the pitch instead), one at a time, the last asked for winning; at rest the line is read on the
// sample, so an echo is the sound itself, to the bit. (A TIME jumped was +40 dB.)
//
// Nothing under kQuiet (240 dB down) goes on the line: an exact zero does. Once the whole line holds zeros it
// is asleep (no work; "silence in, silence out" to the zero) and what wakes it finds it as a fresh one. Awake or
// asleep is decided on each SAMPLE, and the glides on the tick, so the sound is the same to the bit however it
// is cut into blocks. Bad numbers coming in are silence (soundOnly).

#include <vector>

#include "echo.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr int kDelaySteps[6] = {1, 2, 3, 4, 6, 8};
constexpr float kSettle = 0.02f;    // seconds for a turned setting to arrive
constexpr float kTimeFade = 0.03f;  // seconds: from the old TIME's echoes to the new one's

class Delay : public Unit {
public:
    Delay() : Unit(kDelayInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        // Room for the longest echo at the slowest tempo: half a bar at 40 BPM.
        size_ = static_cast<int>(8.0 * 15.0 / 40.0 * sampleRate) + 8;
        for (auto& line : line_) line.assign(static_cast<std::size_t>(size_), 0.f);
        changed();
        reset();
    }
    void reset() override {
        for (auto& line : line_) line.assign(line.size(), 0.f);
        at_ = 0;
        quiet_ = 0;
        asleep_ = true; // nothing on the line
        arrive();
    }
    void setTempo(float bpm) override {
        if (bpm >= 20.f && bpm <= 400.f) tempo_ = bpm;
        changed();
    }
    // A silent track (Effect::asleep): asleep, a block of exact zeros only moves the tick on.
    bool asleep() const override { return asleep_; }
    void restFor(int frames) override {
        if (size_ == 0 || frames <= 0) return;
        tick_ = (tick_ + frames) % kTick;
    }
    void process(float* left, float* right, int frames) override {
        if (size_ == 0 || frames <= 0) return;
        soundOnly(left, right, frames);
        float* const lineL = line_[0].data();
        float* const lineR = line_[1].data();
        const float dry = bus_ ? 0.f : 1.f;
        for (int i = 0; i < frames; ++i) {
            const float inL = left[i], inR = right[i];
            if (asleep_) {
                if (!(std::fabs(inL) >= kNothing) && !(std::fabs(inR) >= kNothing)) {
                    left[i] = inL * dry, right[i] = inR * dry;
                    tick_ = (tick_ + 1) % kTick;
                    continue;
                }
                wake(); // at this sample
            }
            if (tick_ == 0) beginTick();
            const float feedback = feedback_.next(), coeff = cut_.next(), mix = mix_.next();
            int from = at_ - delay_;
            if (from < 0) from += size_;
            float echoL = lineL[from], echoR = lineR[from];
            if (fade_ > 0) {
                int was = at_ - fromDelay_;
                if (was < 0) was += size_;
                const float w = echoCurve(static_cast<float>(--fade_) / static_cast<float>(fadeLength_)); // 1 to 0: how much of the old
                echoL += w * (lineL[was] - echoL);
                echoR += w * (lineR[was] - echoR);
            }
            damp_[0] += coeff * (echoL - damp_[0]); // each repeat a little duller
            damp_[1] += coeff * (echoR - damp_[1]);
            float toL = inL + damp_[0] * feedback, toR = inR + damp_[1] * feedback;
            // Nothing too faint goes on the line: it is silence there, exactly.
            toL = std::fabs(toL) < kQuiet ? 0.f : toL;
            toR = std::fabs(toR) < kQuiet ? 0.f : toR;
            lineL[at_] = toL, lineR[at_] = toR;
            quiet_ = toL == 0.f && toR == 0.f ? quiet_ + 1 : 0;
            left[i] = inL * dry + mix * echoL; // on a bus: the echoes alone
            right[i] = inR * dry + mix * echoR;
            if (++at_ >= size_) at_ = 0;
            if (++tick_ == kTick) endTick();
            if (quiet_ >= size_ && fade_ == 0) { // the line is zeros from end to end
                damp_[0] = damp_[1] = 0.f;
                asleep_ = true;
            }
        }
    }

protected:
    void changed() override {
        const int steps = delaySteps(p_[0]);
        const int frames = static_cast<int>(std::lround(steps * 15.0 / tempo_ * sr_));
        delayTo_ = frames < 1 ? 1 : (frames > size_ - 1 ? size_ - 1 : frames);
        feedback_.to = 0.9f * p_[1];
        const float hz = 600.f * std::pow(30.f, p_[2]); // 600 Hz to 18 kHz
        cut_.to = 1.f - std::exp(-6.2831853f * (hz > 0.45f * sr_ ? 0.45f * sr_ : hz) / sr_);
        mix_.to = p_[3];
    }

private:
    void beginTick() {
        const float k = glideK(kTick, kSettle, sr_);
        feedback_.begin(kTick, k), cut_.begin(kTick, k), mix_.begin(kTick, k);
        if (delayTo_ != delay_ && fade_ == 0) { // a new TIME: the old echoes fade out under the new ones
            fromDelay_ = delay_;
            delay_ = delayTo_;
            fadeLength_ = fade_ = static_cast<int>(kTimeFade * sr_) > 0 ? static_cast<int>(kTimeFade * sr_) : 1;
        }
    }
    void endTick() {
        tick_ = 0;
        feedback_.done(), cut_.done(), mix_.done();
        for (float& d : damp_)
            if (std::fabs(d) < kTiny) d = 0.f;
    }
    void wake() {
        asleep_ = false;
        quiet_ = 0;
        arrive(); // nothing is sounding: whatever was turned meanwhile is simply there
    }
    void arrive() {
        delay_ = delayTo_;
        fade_ = 0;
        damp_[0] = damp_[1] = 0.f;
        feedback_.snap(), cut_.snap(), mix_.snap();
    }

    std::vector<float> line_[2];
    int size_ = 0, at_ = 0, quiet_ = 0; // quiet_: how many samples in a row the line was given zeros
    int delay_ = 1, delayTo_ = 1, fromDelay_ = 1, fade_ = 0, fadeLength_ = 1, tick_ = 0;
    float tempo_ = 120.f, damp_[2] = {};
    Glide feedback_, cut_, mix_;
    bool asleep_ = true;
};

void reading(int index, float v, const float*, char* out, int size) {
    if (index == 0) {
        static const char* names[9] = {"", "1/16", "1/8", "1/8 DOT", "1/4", "", "1/4 DOT", "", "1/2"};
        std::snprintf(out, static_cast<std::size_t>(size), "%s", names[delaySteps(v)]);
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Delay; }

// TIME in steps, to match another delay's TIME by (changing TYPE).
float amount(int index, float v) { return index == 0 ? static_cast<float>(delaySteps(v)) : std::nanf(""); }

} // namespace

const EffectInfo kDelayInfo = {
    "DELAY", 4, {"TIME", "FEEDBACK", "TONE", "MIX"}, {0.5f, 0.45f, 0.6f, 0.35f},
    "delay", EffectFamily::Delay, {6, 0, 0, 0}, reading, create,
    "echoes", "CLEAN", amount, // the DELAY family's first type: its words are the family's
};

} // namespace fx

int delaySteps(float time) {
    int index = static_cast<int>(fx::clamp01(time) * 6.f);
    return fx::kDelaySteps[index > 5 ? 5 : index];
}

} // namespace apotheca
