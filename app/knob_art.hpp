#pragma once
// The owner's knob art on the phone (docs/dev/ios.md, "The knobs' art"): the Shapetaker knobs' layers, made PNG by
// scripts/make-knob-art.py and kept in assets/knobs/, drawn as Shapetaker's VCV Rack knobs stack them: the body
// still, the turning layer turned to the value, the cap still on top.
//
// Only above scale 1 (the phone, and --phone on the desk). At the handheld's scale the dials keep their own pixel
// picture and nothing here is read or loaded. The pictures are read once, the first time a dial is drawn at a scale,
// into textures of the renderer the KnobArt was made for (with linear scaling); the owner of the renderer owns the
// KnobArt and points gKnobArt at it (main.cpp), so no texture outlives its renderer.

#include <SDL.h>

#include <string>
#include <vector>

namespace apotheca {

enum class KnobKind {
    Vintage,      // the house knob (ShapetakerKnobVintage*): an ordinary dial
    Attenuverter, // the vintage attenuverter: a dial turned from the middle (a macro)
};
constexpr int kKnobKinds = 2;
constexpr int kKnobLayers = 3;             // body, turning layer, cap
constexpr int kKnobArtSizes[] = {64, 128, 256}; // the PNGs' sizes (square), in real pixels
constexpr int kKnobArtSizeCount = 3;

// How far the turning layer goes either side of the top, in degrees: Shapetaker's minAngle / maxAngle
// (the house knob +-0.83 pi, the attenuverter +-0.75 pi).
float knobSwing(KnobKind kind);
// The turn for `part` (0..1, held to it; NaN is 0): degrees clockwise from the top, -swing at 0, 0 at the middle.
float knobTurn(KnobKind kind, float part);
// The same as an angle on the screen (degrees, y down, 0 to the right, clockwise): fx_picture.hpp's kind of angle.
// The value's ring is drawn on it, so the ring's lit end and the knob's pointer agree.
float knobScreenAngle(KnobKind kind, float part);
// The PNG drawn for a knob `realSize` real pixels across: the smallest at least as big (the largest past it), so the
// GPU never shrinks a picture by more than two.
int knobArtSize(float realSize);
// The file a layer of a size is in, under assets/knobs/ (or knobs/ in the phone's bundle).
const char* knobLayerName(int layer); // "body", "turn", "cap"
const char* knobKindName(KnobKind kind); // "vintage", "attenuverter"

class KnobArt {
public:
    explicit KnobArt(SDL_Renderer* r) : r_(r) {}
    ~KnobArt();
    KnobArt(const KnobArt&) = delete;
    KnobArt& operator=(const KnobArt&) = delete;

    // The knob `diameter` logical pixels across with its middle at the logical EDGE point (cx, cy), turned to
    // `part`, through scaled::gPlace. False (nothing drawn) at scale 1 or where a layer could not be read.
    bool draw(KnobKind kind, float cx, float cy, float diameter, float part);
    // A layer's texture of a size, read the first time it is asked for (nullptr where it cannot be).
    SDL_Texture* layer(KnobKind kind, int layer, int size);
    int filesRead() const { return read_; }

private:
    SDL_Renderer* r_;
    SDL_Texture* textures_[kKnobKinds][kKnobLayers][kKnobArtSizeCount] = {};
    bool tried_[kKnobKinds][kKnobLayers][kKnobArtSizeCount] = {};
    int read_ = 0;
};

// The art the dials draw with just now (nullptr: none, and a dial at a scale draws its own smooth picture instead).
// The app thread's alone, as scaled::gPlace.
inline KnobArt* gKnobArt = nullptr;

// How many knobs have been drawn with the art this run (the tests: none at scale 1).
unsigned long knobArtDrawn();

// A PNG of the phone's art read into pixels (stb_image, `channels` a pixel: 1 grey, 4 RGBA), from the bundle's
// `folder`/ (the phone) or assets/`folder`/ (the desk, from the program's folder or the build folder). False where it
// cannot be found or read. The knobs and the faceplate (faceplate.hpp) read through it.
bool readArtPng(const char* folder, const std::string& file, int channels, std::vector<unsigned char>& pixels, int* w, int* h);

} // namespace apotheca
