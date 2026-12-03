#pragma once
// Stands in for Shapetaker's src/utilities.hpp: the DSP headers the two modules use (copied unchanged into
// the tree by run.sh), the aliases they reach them by, and the few UI types the module structs name
// (collars, the shared theme, the label formatter), as do-nothings.

#include <rack.hpp>
using namespace rack;

#include "dsp/oscillators.hpp"
#include "dsp/delays.hpp"
#include "dsp/audio.hpp"
#include "dsp/pitch.hpp"
#include "dsp/polyphony.hpp"
#include "dsp/parameters.hpp"

namespace shapetaker {
using OscillatorHelper = dsp::OscillatorHelper;
using AudioProcessor = dsp::AudioProcessor;
using PolyphonicProcessor = dsp::PolyphonicProcessor;
using ParameterHelper = dsp::ParameterHelper;
using FastSmoother = dsp::FastSmoother;
using PitchHelper = dsp::PitchHelper;
template <typename T, int SIZE = dsp::PolyphonicProcessor::MAX_VOICES>
using VoiceArray = dsp::VoiceArray<T, SIZE>;

namespace ui {
struct CollarReading {
    bool patched = false;
    float knob = 0.f, lo = 0.f, hi = 0.f;
};
struct CollarSource {
    virtual ~CollarSource() {}
    virtual bool collarReading(int paramId, CollarReading& out) const = 0;
};
struct CollarEnvelope {
    float lo = 0.f, hi = 0.f;
    void sample(float, float) {}
};
struct CollarLamps {
    static constexpr float kRiseSeconds = 0.035f;
    static constexpr float kFallSeconds = 0.180f;
};
struct ThemeManager {
    struct DisplayTheme {
        enum Theme { PHOSPHOR = 0, THEME_COUNT = 4 };
        static int getSharedThemeIndex() { return 0; }
        static int getSharedThemeRevision() { return 0; }
        static void restoreSharedTheme(int) {}
    };
};
struct LabelFormatter {
    static void normalizeModuleControls(rack::engine::Module*) {}
};
} // namespace ui
} // namespace shapetaker

struct IOscilloscopeSource {
    virtual ~IOscilloscopeSource() {}
    virtual const Vec* getOscilloscopeBuffer() const = 0;
    virtual int getOscilloscopeBufferIndex() const = 0;
    virtual int getOscilloscopeBufferSize() const = 0;
    virtual int getOscilloscopeTheme() const { return 0; }
    virtual int getOscilloscopeDisplayMode() const { return 0; }
};
