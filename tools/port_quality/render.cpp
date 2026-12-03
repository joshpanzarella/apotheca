// THE PORTS' SOUND QUALITY, MEASURED (docs/plans/shapetaker-ports-plan.md, "Sound quality, measured").
//
// A desk tool, not a ctest. It renders one case of CLAIRAUDIENT or INVOLUTION (or another synth, or another
// FILTER type, for scale) and writes the sound to stdout as 32-bit floats, two channels interleaved, at the
// rate asked. analyze.py runs it case by case and does the sums (spectra, aliasing, zipper, levels) and the
// plots. Built by build.sh, which also makes the double-precision copy of INVOLUTION (gen_double.sh) and,
// given the owner's Shapetaker checkout and a header with Rack's DSP helpers, the modules themselves
// (the same stand-in for Rack as tools/shapetaker_compare/).
//
//   port_quality WHAT key=value ...
//
// WHAT:
//   clair       ClairaudientCore, one channel (os, note, zsemi, shape1, shape2, xfade, sync, chance, depth,
//               ratio, asym, width, wave, fade, vintage, noise, fine1, fine2, rate, seconds; a knob swept:
//               sweep=shape1|shape2|xfade|depth from= to= at= over=, tick= (samples between two new targets),
//               line=1 (each new target reached in a straight line over its tick, as the instrument
//               glides a macro: fix 4), curve=1 (the sweep half a cosine, as an LFO's, not straight), slide=1 (the instrument's 10 ms glide), ctrl=32 (the module's: knobs read every 32 samples)
//               or ctrl=1 (every sample)). Volts out (the module's +-5 V).
//   clairmod    the same case on the module itself (only built with the module)
//   legion      LEGION, one key, as it ships: os note detune mix width drift coupling feedback lock start hp (the
//               settings, in their own units), seconds, seed; sweep=detune|mix|coupling|... from to at over tick
//               curve (a macro moved as a MOD moves it); knob=1 (the swept setting as the saws see it)
//   legionvoice the module's voice (legion_core.hpp) at rate=, the same settings, a sweep given every sample (lag=
//               seconds late); its volts out
//   synth       an instrument through its own render(): name=clairaudient|legion|jx3p|fm6|acid|morph|physic|phazed,
//               preset=, notes=60,64,67, vel=, hold= (seconds held), seconds=. Apotheca's +-1 out.
//   inv         INVOLUTION: mode=fx (the effect, as it ships: +-1 in and out) or mode=core|double|doubleall
//               (InvolutionCore in float, the double copy with the attractors in float, or all in double:
//               volts in and out); cutoff res form chaos (0..1, the effect's settings), input=sine|saw|sweep|
//               noise|impulse|silence|saw_then_silence, freq, freq2 (sweep's end), level (dBFS), seconds,
//               block, a setting swept (sweep=cutoff|form|res from to at over tick), ftz=1 (flush-to-zero on),
//               time=1 (prints ns a sample to stderr).
//   invmod      the module's Involution, the same input (only built with the module)
//   filter      another FILTER-family effect by number (kind=), its settings p0..p3, the same inputs: for scale.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifdef PQ_MODULE
#include "clairaudient_module.inc"
#include "involution_module.inc"
#endif

#include "apotheca/acid.hpp"
#include "apotheca/clairaudient.hpp"
#include "apotheca/denormals.hpp"
#include "apotheca/effects.hpp"
#include "apotheca/fm6.hpp"
#include "apotheca/jx3p.hpp"
#include "apotheca/legion.hpp"
#include "apotheca/morph.hpp"
#include "apotheca/phazed.hpp"
#include "apotheca/physic.hpp"
#include "shapetaker/clairaudient_core.hpp"
#include "shapetaker/involution_core.hpp"
#include "shapetaker/legion_core.hpp"
#include "involution_double.hpp" // made by gen_double.sh: apotheca::shapetaker_dbl (and _dbl_all)

namespace {

using apotheca::shapetaker::ClairaudientCore;
using apotheca::shapetaker::InvolutionCore;
using apotheca::shapetaker::LiquidFilter;

std::map<std::string, std::string> gArgs;

double num(const char* key, double fallback) {
    auto it = gArgs.find(key);
    return it == gArgs.end() ? fallback : std::atof(it->second.c_str());
}
std::string str(const char* key, const char* fallback) {
    auto it = gArgs.find(key);
    return it == gArgs.end() ? std::string(fallback) : it->second;
}

void put(const std::vector<float>& l, const std::vector<float>& r) {
    std::vector<float> out(l.size() * 2);
    for (std::size_t i = 0; i < l.size(); ++i) out[2 * i] = l[i], out[2 * i + 1] = r[i];
    std::fwrite(out.data(), sizeof(float), out.size(), stdout);
}

// A knob swept in a straight line from `from` to `to`, starting at `at` seconds, over `over` seconds; a new
// target only every `tick` samples (as the engine's MOD tick gives one: 64 for an effect, 512 for a macro).
struct Sweep {
    std::string what;
    double from = 0, to = 0, at = 0, over = 1;
    long tick = 1;
    bool line = false; // (CLAIRAUDIENT: each target reached in a straight line over its tick, from the last)
    bool curve = false; // half a cosine from `from` to `to` (as an LFO's half cycle), not a straight line
    bool on() const { return !what.empty(); }
    double value(long i, double rate) const {
        if (line && tick > 1) {
            const long held = (i / tick) * tick, into = i - held;
            const double was = held >= tick ? stepped(held - tick, rate) : stepped(0, rate);
            return was + (stepped(held, rate) - was) * (double)into / (double)tick;
        }
        return stepped(i, rate);
    }
    double stepped(long i, double rate) const {
        const long held = (i / tick) * tick;
        const double t = held / rate - at;
        if (t <= 0) return from;
        if (t >= over) return to;
        const double u = t / over;
        return from + (to - from) * (curve ? 0.5 - 0.5 * std::cos(M_PI * u) : u);
    }
    static Sweep read() {
        Sweep s;
        s.what = str("sweep", "");
        s.from = num("from", 0), s.to = num("to", 1), s.at = num("at", 0.1), s.over = num("over", 1), s.tick = (long)num("tick", 1);
        if (s.tick < 1) s.tick = 1;
        s.line = num("line", 0) != 0;
        s.curve = num("curve", 0) != 0;
        return s;
    }
};

// ---- CLAIRAUDIENT ------------------------------------------------------------------------------------------
ClairaudientCore::Knobs clairKnobs() {
    ClairaudientCore::Knobs k;
    k.freq1 = 0.f;
    k.freq2 = (float)num("zsemi", 0);
    k.fine1 = (float)num("fine1", 0), k.fine2 = (float)num("fine2", 0);
    k.shape1 = (float)num("shape1", 0.5), k.shape2 = (float)num("shape2", num("shape1", 0.5));
    k.xfade = (float)num("xfade", 0.5);
    const int sync = (int)num("sync", 0); // 0 OFF, 1 CROSS, 2 REVERSE, 3 MUTUAL (the instrument's SYNC)
    k.sync1 = sync == 1 ? 1.f : 0.f;
    k.sync2 = sync == 2 ? 1.f : (sync == 3 ? 2.f : 0.f);
    k.revChance = (float)num("chance", 1);
    k.formantDepth = (float)num("depth", 0.5), k.formantRatio = (float)num("ratio", 3), k.formantAsym = (float)num("asym", 0.35);
    k.formantWidth = (float)num("width", 0.5);
    k.waveformMode = (int)num("wave", 0), k.crossfadeMode = (int)num("fade", 0);
    k.oversample = (int)num("os", 4), k.vintage = (float)num("vintage", 0.5), k.noise = (float)num("noise", 0);
    return k;
}
float* knobOf(ClairaudientCore::Knobs& k, const std::string& what) {
    if (what == "shape1") return &k.shape1;
    if (what == "shape2") return &k.shape2;
    if (what == "shape") return &k.shape1; // (and shape2 follows: below)
    if (what == "xfade") return &k.xfade;
    if (what == "depth") return &k.formantDepth;
    if (what == "asym") return &k.formantAsym;
    if (what == "width") return &k.formantWidth;
    return nullptr;
}

void clair() {
    const double rate = num("rate", 48000), seconds = num("seconds", 1.5);
    const long frames = (long)(rate * seconds);
    const float voct = (float)((num("note", 60) - 60.0) / 12.0);
    std::unique_ptr<ClairaudientCore> core(new ClairaudientCore);
    ClairaudientCore::Knobs k = clairKnobs();
    const Sweep sw = Sweep::read();
    const bool slide = num("slide", 1) != 0, everySample = num("ctrl", 32) == 1;
    const float slideK = 1.f - std::exp(-1.f / (0.010f * (float)rate / 3.f)); // the instrument's kKnobSeconds
    float* knob = sw.on() ? knobOf(k, sw.what) : nullptr;
    float slid = knob ? (float)sw.from : 0.f;
    std::vector<float> l(frames), r(frames);
    for (long i = 0; i < frames; ++i) {
        if (knob) {
            const float target = (float)sw.value(i, rate);
            slid = slide ? slid + (target - slid) * slideK : target;
            *knob = slid;
            if (sw.what == "shape") k.shape2 = slid;
        }
        if (everySample) core->paramDecimationCounter = 0; // the knobs read every sample, not every 32
        core->beginSample(k, (float)rate);
        core->voiceSample(0, voct, voct, l[i], r[i]);
    }
    put(l, r);
}

#ifdef PQ_MODULE
void clairmod() {
    using M = ClairaudientModule;
    const double seconds = num("seconds", 1.5);
    const long frames = (long)(48000 * seconds);
    std::unique_ptr<M> m(new M);
    ClairaudientCore::Knobs k = clairKnobs();
    m->params[M::FREQ1_PARAM].setValue(0.f);
    m->params[M::FREQ2_PARAM].setValue(k.freq2);
    m->params[M::FINE1_PARAM].setValue(k.fine1), m->params[M::FINE2_PARAM].setValue(k.fine2);
    m->params[M::SHAPE1_PARAM].setValue(k.shape1), m->params[M::SHAPE2_PARAM].setValue(k.shape2);
    m->params[M::XFADE_PARAM].setValue(k.xfade);
    m->params[M::SYNC1_PARAM].setValue(k.sync1), m->params[M::SYNC2_PARAM].setValue(k.sync2);
    m->params[M::REV_CHANCE_PARAM].setValue(k.revChance);
    m->params[M::FORMANT_DEPTH_PARAM].setValue(k.formantDepth), m->params[M::FORMANT_RATIO_PARAM].setValue(k.formantRatio);
    m->params[M::FORMANT_ASYM_PARAM].setValue(k.formantAsym), m->params[M::FORMANT_WIDTH_PARAM].setValue(k.formantWidth);
    m->waveformMode = k.waveformMode, m->crossfadeMode = k.crossfadeMode, m->oversampleFactor = k.oversample;
    m->vintageAmount = k.vintage, m->oscNoiseAmount = k.noise;
    m->inputs[M::VOCT1_INPUT].channels = 1;
    m->outputs[M::LEFT_OUTPUT].channels = 1;
    m->inputs[M::VOCT1_INPUT].setVoltage((float)((num("note", 60) - 60.0) / 12.0), 0);
    Module::ProcessArgs args;
    std::vector<float> l(frames), r(frames);
    for (long i = 0; i < frames; ++i) {
        m->process(args);
        l[i] = m->outputs[M::LEFT_OUTPUT].getVoltage(0), r[i] = m->outputs[M::RIGHT_OUTPUT].getVoltage(0);
    }
    put(l, r);
}
#endif

// ---- instruments, through their own render() ---------------------------------------------------------------
std::vector<int> notes() {
    std::vector<int> n;
    std::string s = str("notes", "60");
    std::size_t at = 0;
    while (at < s.size()) {
        n.push_back(std::atoi(s.c_str() + at));
        const std::size_t comma = s.find(',', at);
        if (comma == std::string::npos) break;
        at = comma + 1;
    }
    return n;
}
void synth() {
    const std::string name = str("name", "clairaudient");
    std::unique_ptr<apotheca::Instrument> s;
    if (name == "clairaudient") s.reset(new apotheca::Clairaudient);
    else if (name == "legion") s.reset(new apotheca::Legion);
    else if (name == "jx3p") s.reset(new apotheca::Jx3p);
    else if (name == "fm6") s.reset(new apotheca::Fm6);
    else if (name == "acid") s.reset(new apotheca::Acid);
    else if (name == "morph") s.reset(new apotheca::Morph);
    else if (name == "physic") s.reset(new apotheca::Physic);
    else s.reset(new apotheca::Phazed);
    s->prepare(48000.f);
    s->selectPreset((int)num("preset", 0));
    if (gArgs.count("os")) s->setSetting(name == "legion" ? (int)apotheca::legion::Oversample : (int)apotheca::clairaudient::Oversample, (int)num("os", 2));
    const double seconds = num("seconds", 2), hold = num("hold", 1.5);
    const long frames = (long)(48000 * seconds), off = (long)(48000 * hold);
    const std::vector<int> keys = notes();
    for (int n : keys) s->noteOn(n, (float)num("vel", 1));
    std::vector<float> l(frames), r(frames);
    for (long at = 0; at < frames; at += 64) {
        if (at == (off / 64) * 64)
            for (int n : keys) s->noteOff(n);
        const int f = (int)std::min<long>(64, frames - at);
        s->render(&l[at], &r[at], f);
    }
    put(l, r);
}

// ---- LEGION ------------------------------------------------------------------------------------------------
// legion: the instrument through its own render(), one key held (Apotheca's +-1): os (0..3: 1X..8X), note,
//   detune mix width drift feedback (0..100), coupling (-100..100), lock, start (0 FREE 1 SCATTER 2 ALIGN),
//   hp (HIGHPASS 0/1), seconds, seed (the key's roll); the envelope at once (ATTACK 0, SUSTAIN 100), LEVEL 0.
//   A setting swept: sweep=detune|mix|coupling|feedback from= to= at= over= (as a macro: its value given every
//   `tick` samples, 512 the engine's, and the instrument's line and glide on it).
// legionvoice: the module's voice itself (the core, the owner's sums) at `rate`, volts out, its inputs given
//   every sample: the reference when run at many times 48 kHz with no oversampling.
void legionSynth() {
    using namespace apotheca::legion;
    apotheca::Legion s;
    s.prepare(48000.f);
    s.selectPreset(0);
    s.setSetting(Oversample, (int)num("os", 0));
    s.setSetting(Detune, (int)num("detune", 62)), s.setSetting(Mix, (int)num("mix", 55)), s.setSetting(Width, (int)num("width", 80));
    s.setSetting(Drift, (int)num("drift", 0)), s.setSetting(Coupling, (int)num("coupling", 0)), s.setSetting(Feedback, (int)num("feedback", 0));
    s.setSetting(Lock, (int)num("lock", 0)), s.setSetting(Start, (int)num("start", 0)), s.setSetting(Highpass, (int)num("hp", 1));
    s.setSetting(Attack, 0), s.setSetting(Sustain, 100), s.setSetting(Level, 0);
    s.prepare(48000.f); // (every setting where it was set, at once)
    const Sweep sw = Sweep::read();
    const long frames = (long)(48000 * num("seconds", 1));
    s.noteSeed((uint32_t)num("seed", 7));
    s.noteOn((int)num("note", 60), 1.f);
    std::vector<float> l(frames), r(frames);
    const int m = sw.what == "detune" ? MacroDetune : sw.what == "mix" ? MacroMix : sw.what == "coupling" ? MacroCoupling : MacroFeedback;
    const bool knob = num("knob", 0) != 0; // write the setting the macro moves (its units) in place of the sound
    for (long at = 0; at < frames; ++at) {
        if (sw.on() && at % sw.tick == 0) s.setMacro(m, (float)sw.stepped(at, 48000.0));
        s.render(&l[at], &r[at], 1);
        if (knob) l[at] = r[at] = s.settingNow(macroSetting(m));
    }
    put(l, r);
}
void legionVoice() {
    namespace lg = apotheca::shapetaker::legion;
    const double rate = num("rate", 48000);
    lg::DetuneTable table;
    lg::EngineSettings e;
    e.sampleRate = (float)rate, e.sampleTime = (float)(1.0 / rate), e.highpass = num("hp", 1) != 0;
    lg::Voice v;
    v.reset((uint32_t)num("seed", 7));
    lg::VoiceInput in;
    in.pitchHz = lg::kC4Hz * std::pow(2.f, (float)((num("note", 60) - 60.0) / 12.0));
    in.detune = (float)num("detune", 62) / 100.f, in.mix = (float)num("mix", 55) / 100.f, in.width = (float)num("width", 80) / 100.f;
    in.drift = (float)num("drift", 0) / 100.f, in.coupling = (float)num("coupling", 0) / 100.f, in.feedback = (float)num("feedback", 0) / 100.f;
    in.lock = num("lock", 0) != 0;
    const long frames = (long)(rate * num("seconds", 1));
    std::vector<float> l(frames), r(frames);
    // A knob swept smoothly, every sample (from= to= at= over= curve=, in the macro's 0..1 as the instrument's
    // macro bends it: macroBent about the setting given), `lag` seconds late: the zipper's reference.
    const Sweep sw = Sweep::read();
    const double lag = num("lag", 0);
    const float patch = sw.what == "detune" ? in.detune : sw.what == "mix" ? in.mix : sw.what == "coupling" ? in.coupling : in.feedback;
    const float least = sw.what == "coupling" ? -1.f : 0.f;
    float* knob = sw.what == "detune" ? &in.detune : sw.what == "mix" ? &in.mix : sw.what == "coupling" ? &in.coupling : &in.feedback;
    for (long i = 0; i < frames; ++i) {
        if (sw.on()) {
            const double t = i / rate - lag;
            const float m = (float)sw.stepped(t <= 0 ? 0 : (long)(t * rate), rate);
            *knob = apotheca::legion::macroBent(patch, m, least, 1.f);
        }
        const lg::StereoFrame f = v.process(in, e, table);
        l[i] = f.left, r[i] = f.right;
    }
    put(l, r);
}

// ---- INVOLUTION --------------------------------------------------------------------------------------------
// The sound going in, in Apotheca's +-1.
struct Input {
    std::string kind;
    double freq, freq2, amp, rate, seconds;
    double phase = 0;
    uint32_t noise = 12345;
    static Input read(double rate) {
        Input in;
        in.kind = str("input", "saw");
        in.freq = num("freq", 110), in.freq2 = num("freq2", 20000), in.amp = std::pow(10.0, num("level", -6) / 20.0);
        in.rate = rate, in.seconds = num("seconds", 2);
        return in;
    }
    // A band-limited saw (its harmonics under 20 kHz, summed), so the sound going in has no aliasing of its own.
    double saw(double p) const {
        double s = 0;
        const int top = (int)(20000.0 / freq);
        for (int h = 1; h <= top; ++h) s += std::sin(2 * M_PI * h * p) / h;
        return -s * (2 / M_PI) * 0.9; // (about +-1 at its peaks)
    }
    float next(long i) {
        const double t = i / rate;
        if (kind == "sine") return (float)(amp * std::sin(2 * M_PI * freq * t));
        if (kind == "saw" || kind == "saw_then_silence") {
            if (kind == "saw_then_silence" && t > num("stop", 1.0)) return 0.f;
            phase += freq / rate;
            phase -= std::floor(phase);
            return (float)(amp * saw(phase));
        }
        if (kind == "sweep") { // a logarithmic sine sweep from freq to freq2 over the whole length
            const double k = std::log(freq2 / freq) / seconds;
            return (float)(amp * std::sin(2 * M_PI * freq * (std::exp(k * t) - 1) / k));
        }
        if (kind == "noise") {
            noise ^= noise << 13, noise ^= noise >> 17, noise ^= noise << 5;
            return (float)(amp * (noise * (2.0 / 4294967296.0) - 1.0));
        }
        if (kind == "impulse") return i == (long)(0.05 * rate) ? (float)amp : 0.f;
        return 0.f; // silence
    }
};

template <class Core>
void invCore(Core& core, typename Core::Controls& c, const Sweep& sw, std::vector<float>& l, std::vector<float>& r, Input& in) {
    const double rate = 48000;
    const long frames = (long)l.size();
    const float res = (float)num("res", 0.5), cut = (float)num("cutoff", 0.7), form = (float)num("form", 0), chaos = (float)num("chaos", 0.25);
    auto give = [&](float cutoff, float resonance, float f, float ch) {
        c.cutoffA = c.cutoffB = cutoff;
        c.resonanceA = c.resonanceB = LiquidFilter::RESONANCE_MIN + resonance * (LiquidFilter::RESONANCE_MAX - LiquidFilter::RESONANCE_MIN);
        c.form = f, c.mod = ch;
    };
    give(cut, res, form, chaos);
    if (sw.on()) { // (it starts where the sweep does)
        const float v = (float)sw.value(0, rate);
        give(sw.what == "cutoff" ? v : cut, sw.what == "res" ? v : res, sw.what == "form" ? v : form, chaos);
    }
    core.setSampleRate((float)rate);
    core.reset(c);
    for (long i = 0; i < frames; ++i) {
        if (sw.on()) {
            const float v = (float)sw.value(i, rate);
            give(sw.what == "cutoff" ? v : cut, sw.what == "res" ? v : res, sw.what == "form" ? v : form, chaos);
        }
        const float x = in.next(i) * InvolutionCore::kVolts;
        decltype(core.sampleRate) a = 0, b = 0; // float, or double in the copies
        core.control(c);
        core.voice(c, x, x, a, b);
        if ((i & 15) == 15) core.settle();
        l[i] = (float)a, r[i] = (float)b; // volts
    }
}

void inv() {
    const double rate = 48000;
    Input in = Input::read(rate);
    const long frames = (long)(rate * in.seconds);
    const std::string mode = str("mode", "fx");
    const Sweep sw = Sweep::read();
    std::vector<float> l(frames), r(frames);
    apotheca::FlushDenormals ftz(num("ftz", 0) != 0);
    const auto t0 = std::chrono::steady_clock::now();
    if (mode == "core") {
        std::unique_ptr<InvolutionCore> core(new InvolutionCore);
        InvolutionCore::Controls c;
        invCore(*core, c, sw, l, r, in);
    } else if (mode == "double") {
        std::unique_ptr<apotheca::shapetaker_dbl::InvolutionCore> core(new apotheca::shapetaker_dbl::InvolutionCore);
        apotheca::shapetaker_dbl::InvolutionCore::Controls c;
        invCore(*core, c, sw, l, r, in);
    } else if (mode == "doubleall") {
        std::unique_ptr<apotheca::shapetaker_dbl_all::InvolutionCore> core(new apotheca::shapetaker_dbl_all::InvolutionCore);
        apotheca::shapetaker_dbl_all::InvolutionCore::Controls c;
        invCore(*core, c, sw, l, r, in);
    } else {
        // The effect as it ships, in blocks of `block`; a swept setting given at its tick (between blocks if
        // the tick is not a whole number of them: the engine gives a MOD's value between the blocks it cuts).
        const apotheca::EffectKind kind = mode == "filter" ? (apotheca::EffectKind)(int)num("kind", 1) : apotheca::EffectKind::Involution;
        std::unique_ptr<apotheca::Effect> fx = apotheca::makeEffect(kind, (float)rate, 120.f);
        float p[4] = {(float)num("cutoff", 0.7), (float)num("res", 0.5), (float)num("form", 0), (float)num("chaos", 0.25)};
        if (mode == "filter")
            for (int i = 0; i < 4; ++i) {
                char key[4] = {'p', (char)('0' + i), 0};
                p[i] = (float)num(key, apotheca::effectInfo(kind).defaults[i]);
            }
        const int sweptIndex = sw.what == "cutoff" ? 0 : (sw.what == "res" ? 1 : (sw.what == "form" ? 2 : 3));
        if (sw.on()) p[sweptIndex] = (float)sw.value(0, rate); // (it starts where the sweep does)
        for (int i = 0; i < 4; ++i) fx->setParam(i, p[i]);
        fx->reset();
        const long block = (long)num("block", 64);
        for (long i = 0; i < frames; ++i) l[i] = r[i] = in.next(i);
        long at = 0;
        while (at < frames) {
            long n = std::min(block, frames - at);
            if (sw.on()) {
                n = std::min(n, sw.tick - (at % sw.tick));
                fx->setParam(sweptIndex, (float)sw.value(at, rate));
            }
            fx->process(&l[at], &r[at], (int)n);
            at += n;
        }
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (num("time", 0) != 0) std::fprintf(stderr, "%.2f ns a sample\n", took * 1e9 / frames);
    put(l, r);
}

#ifdef PQ_MODULE
void invmod() {
    const double rate = 48000;
    Input in = Input::read(rate);
    const long frames = (long)(rate * in.seconds);
    std::unique_ptr<Involution> m(new Involution);
    m->inputs[Involution::AUDIO_A_INPUT].channels = 1;
    m->inputs[Involution::AUDIO_B_INPUT].channels = 1;
    const float q = LiquidFilter::RESONANCE_MIN + (float)num("res", 0.5) * (LiquidFilter::RESONANCE_MAX - LiquidFilter::RESONANCE_MIN);
    m->params[Involution::CUTOFF_A_PARAM].setValue((float)num("cutoff", 0.7));
    m->params[Involution::CUTOFF_B_PARAM].setValue((float)num("cutoff", 0.7));
    m->params[Involution::RESONANCE_A_PARAM].setValue(q);
    m->params[Involution::RESONANCE_B_PARAM].setValue(q);
    m->params[Involution::SHIMMER_PARAM].setValue((float)num("form", 0));
    m->params[Involution::MOD_PARAM].setValue((float)num("chaos", 0.25));
    Module::ProcessArgs args;
    std::vector<float> l(frames), r(frames);
    for (long i = 0; i < frames; ++i) {
        const float x = in.next(i) * InvolutionCore::kVolts;
        m->inputs[Involution::AUDIO_A_INPUT].setVoltage(x);
        m->inputs[Involution::AUDIO_B_INPUT].setVoltage(x);
        m->process(args);
        l[i] = m->outputs[Involution::AUDIO_A_OUTPUT].getVoltage(0), r[i] = m->outputs[Involution::AUDIO_B_OUTPUT].getVoltage(0);
    }
    put(l, r);
}
#endif

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "port_quality clair|clairmod|synth|inv|invmod key=value ...\n");
        return 2;
    }
    for (int i = 2; i < argc; ++i) {
        const char* eq = std::strchr(argv[i], '=');
        if (eq) gArgs[std::string(argv[i], eq - argv[i])] = eq + 1;
    }
    const std::string what = argv[1];
    if (what == "clair") clair();
    else if (what == "synth") synth();
    else if (what == "legion") legionSynth();
    else if (what == "legionvoice") legionVoice();
    else if (what == "inv") inv();
    else if (what == "filter") gArgs["mode"] = "filter", inv();
#ifdef PQ_MODULE
    else if (what == "clairmod") clairmod();
    else if (what == "invmod") invmod();
#endif
    else {
        std::fprintf(stderr, "not known (or not built: the module needs build.sh SHAPETAKER RACK_DSP_HEADER): %s\n", what.c_str());
        return 2;
    }
    return 0;
}
