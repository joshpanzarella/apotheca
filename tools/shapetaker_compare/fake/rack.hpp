#pragma once
// A stand-in for <rack.hpp>, just enough of VCV Rack 2's engine side for Shapetaker's Clairaudient,
// Involution and Torsion MODULE structs (copied unchanged out of the owner's checkout by run.sh) to compile and run
// headless on this desk, which has no Rack SDK. Ports hold voltages, params hold values; no window, no
// widgets. The DSP helpers the modules call (rack::dsp::Decimator, Upsampler, exp2_taylor5, math::clamp,
// crossfade) are VCV Rack's, GPL code that is not the owner's: NONE is kept in Apotheca (the ports use the
// house's own, engine/src/shapetaker/house.hpp). run.sh is given a header that supplies them, in a namespace
// `rackdsp`, from a Rack SDK (or a copy of its sums) the person running it has: RACK_DSP_HEADER.

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include RACK_DSP_HEADER // rackdsp::clamp, crossfade, exp2_taylor5, Decimator<OS, Q>, Upsampler<OS, Q>

// jansson, as far as the modules' save and load go: nothing is saved here.
struct json_t {};
inline json_t* json_object() { return nullptr; }
inline json_t* json_object_get(json_t*, const char*) { return nullptr; }
inline int json_object_set_new(json_t*, const char*, json_t*) { return 0; }
inline json_t* json_integer(long long) { return nullptr; }
inline json_t* json_real(double) { return nullptr; }
inline json_t* json_boolean(bool) { return nullptr; }
inline long long json_integer_value(const json_t*) { return 0; }
inline double json_number_value(const json_t*) { return 0.0; }
inline bool json_is_true(const json_t*) { return false; }
inline bool json_boolean_value(const json_t*) { return false; }
inline bool json_is_array(const json_t*) { return false; }
inline bool json_is_number(const json_t*) { return false; }
inline std::size_t json_array_size(const json_t*) { return 0; }
inline json_t* json_array_get(const json_t*, std::size_t) { return nullptr; }
#define json_array_foreach(array, index, value) \
    for (index = 0; index < json_array_size(array) && (value = json_array_get(array, index)); index++)


namespace rack {

namespace math {
using rackdsp::clamp;
using rackdsp::crossfade;
struct Vec {
    float x = 0.f, y = 0.f;
    Vec() {}
    Vec(float x_, float y_) : x(x_), y(y_) {}
};
// (Written here, for Torsion: the Euclidean remainder and a straight-line map, one line each.)
inline float eucMod(float a, float b) {
    float m = std::fmod(a, b);
    if (m < 0.f) m += b;
    return m;
}
inline float rescale(float x, float xMin, float xMax, float yMin, float yMax) { return yMin + (x - xMin) / (xMax - xMin) * (yMax - yMin); }
} // namespace math
using math::Vec;
using math::clamp; // (Rack names these in rack:: too)
using math::crossfade;

namespace dsp {
using rackdsp::Decimator;
using rackdsp::Upsampler;
using rackdsp::exp2_taylor5;
constexpr float FREQ_C4 = 261.6256f;
// A Schmitt trigger (Torsion's STAGE TRIG): high from 1 V, low under 0.1 V; process() says when it went high.
struct SchmittTrigger {
    bool state = true; // (Rack's starts high: a jack already high at load is not an edge)
    void reset() { state = true; }
    bool process(float in) {
        if (state) {
            if (in <= 0.1f) state = false;
        } else if (in >= 1.f) {
            state = true;
            return true;
        }
        return false;
    }
};
} // namespace dsp

namespace string {
template <typename... Args>
std::string f(const char* format, Args... args) {
    char buffer[256];
    std::snprintf(buffer, sizeof buffer, format, args...);
    return buffer;
}
} // namespace string

namespace random {
// Rack's is seeded from the clock. The harness's is fixed so a run can be repeated; the module asks for it
// only for its per-voice dice (Clairaudient's rngState, Involution's spread of voices 1 and up).
inline uint32_t& state() {
    static uint32_t s = 0x12345678u;
    return s;
}
inline uint32_t u32() {
    uint32_t& s = state();
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}
inline float uniform() { return (u32() >> 8) * (1.f / 16777216.f); }
} // namespace random

namespace engine {

struct ParamQuantity {
    float* value = nullptr;
    float minValue = 0.f, maxValue = 1.f, defaultValue = 0.f;
    bool snapEnabled = false, smoothEnabled = true, randomizeEnabled = true;
    virtual ~ParamQuantity() {}
    float getValue() { return *value; }
    void setValue(float v) { *value = v; }
    virtual float getDisplayValue() { return getValue(); }
    virtual void setDisplayValue(float v) { setValue(v); }
};
struct Param {
    float value = 0.f;
    float getValue() const { return value; }
    void setValue(float v) { value = v; }
};
struct Port {
    float voltages[16] = {};
    int channels = 0;
    float getVoltage(int c = 0) const { return voltages[c]; }
    float getPolyVoltage(int c) const { return channels == 1 ? voltages[0] : voltages[c]; }
    void setVoltage(float v, int c = 0) { voltages[c] = v; }
    int getChannels() const { return channels; }
    bool isConnected() const { return channels > 0; }
    void setChannels(int n) { channels = n; }
};
struct Input : Port {};
struct Output : Port {};
struct Light {
    float value = 0.f;
    void setBrightness(float b) { value = b; }
    float getBrightness() const { return value; }
};

struct Module {
    struct ProcessArgs {
        float sampleRate = 48000.f;
        float sampleTime = 1.f / 48000.f;
        int64_t frame = 0;
    };
    std::vector<Param> params;
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    std::vector<Light> lights;
    std::vector<ParamQuantity*> paramQuantities; // (Rack's are raw pointers too; never freed here: a desk tool)
    virtual ~Module() {}
    void config(int p, int i, int o, int l) {
        params.resize(p);
        inputs.resize(i);
        outputs.resize(o);
        lights.resize(l);
        paramQuantities.clear();
        for (int k = 0; k < p; ++k) {
            paramQuantities.push_back(new ParamQuantity);
            paramQuantities.back()->value = &params[k].value;
        }
    }
    template <class TParamQuantity = ParamQuantity>
    TParamQuantity* configParam(int id, float minValue, float maxValue, float defaultValue, std::string = "", std::string = "",
                                float = 0.f, float = 1.f, float = 0.f) {
        TParamQuantity* q = new TParamQuantity;
        q->value = &params[id].value;
        q->minValue = minValue, q->maxValue = maxValue, q->defaultValue = defaultValue;
        paramQuantities[id] = q;
        params[id].value = defaultValue;
        return q;
    }
    ParamQuantity* configSwitch(int id, float minValue, float maxValue, float defaultValue, std::string = "",
                                std::vector<std::string> = {}) {
        return configParam(id, minValue, maxValue, defaultValue);
    }
    void configInput(int, std::string = "") {}
    void configOutput(int, std::string = "") {}
    void configBypass(int, int) {}
    ParamQuantity* getParamQuantity(int id) { return paramQuantities[id]; }
    void configLight(int, std::string = "") {}
    struct SampleRateChangeEvent {
        float sampleRate = 48000.f;
        float sampleTime = 1.f / 48000.f;
    };
    virtual void process(const ProcessArgs&) {}
    virtual void onReset() {}
    virtual void onSampleRateChange() {}
    virtual void onSampleRateChange(const SampleRateChangeEvent&) {}
    virtual void fromJson(json_t*) {}
    virtual void onRandomize() {}
    virtual json_t* dataToJson() { return nullptr; }
    virtual void dataFromJson(json_t*) {}
};

} // namespace engine
using engine::Input;
using engine::Light;
using engine::Module;
using engine::Output;
using engine::Param;
using engine::ParamQuantity;

// The app is not there (APP->engine is never reached: the modules check APP first).
struct AppStub {
    struct EngineStub {
        float getSampleRate() { return 48000.f; }
    }* engine = nullptr;
};
inline AppStub*& appStub() {
    static AppStub* a = nullptr;
    return a;
}

} // namespace rack

#define APP (::rack::appStub())

