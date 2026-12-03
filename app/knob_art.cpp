#include "knob_art.hpp"

#include <cmath>
#include <string>
#include <vector>

#include "draw_scale.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "stb_image.h"

namespace apotheca {

namespace {
unsigned long gDrawn = 0;

float heldPart(float v) { return v != v ? 0.f : (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)); }

std::vector<unsigned char> readFile(const std::string& path) {
    SDL_RWops* file = SDL_RWFromFile(path.c_str(), "rb");
    if (!file) return {};
    const Sint64 size = SDL_RWsize(file);
    std::vector<unsigned char> data(size > 0 ? static_cast<std::size_t>(size) : 0);
    const std::size_t got = data.empty() ? 0 : SDL_RWread(file, data.data(), 1, data.size());
    SDL_RWclose(file);
    if (got != data.size()) data.clear();
    return data;
}
} // namespace

float knobSwing(KnobKind kind) { return kind == KnobKind::Attenuverter ? 0.75f * 180.f : 0.83f * 180.f; }

float knobTurn(KnobKind kind, float part) { return knobSwing(kind) * (2.f * heldPart(part) - 1.f); }

float knobScreenAngle(KnobKind kind, float part) { return knobTurn(kind, part) - 90.f; }

int knobArtSize(float realSize) {
    for (int i = 0; i < kKnobArtSizeCount; ++i)
        if (static_cast<float>(kKnobArtSizes[i]) >= realSize) return kKnobArtSizes[i];
    return kKnobArtSizes[kKnobArtSizeCount - 1];
}

const char* knobLayerName(int layer) { return layer == 0 ? "body" : (layer == 1 ? "turn" : "cap"); }
const char* knobKindName(KnobKind kind) { return kind == KnobKind::Attenuverter ? "attenuverter" : "vintage"; }

unsigned long knobArtDrawn() { return gDrawn; }

bool readArtPng(const char* folder, const std::string& file, int channels, std::vector<unsigned char>& pixels, int* w, int* h) {
    pixels.clear();
    // Beside the program in the phone's bundle (folder/); under assets/ when run from the program's or the build folder.
    char* base = SDL_GetBasePath();
    const std::string root = base ? base : "";
    if (base) SDL_free(base);
    const std::string sub = std::string(folder) + "/";
    std::vector<unsigned char> data;
    for (const std::string& place : {sub, "assets/" + sub, "../assets/" + sub}) {
        data = readFile(root + place + file);
        if (!data.empty()) break;
    }
    if (data.empty()) return false;
    // (Should Xcode's squeeze ever reach them, Apple's CgBI form: back to plain RGBA.)
    stbi_convert_iphone_png_to_rgb(1);
    stbi_set_unpremultiply_on_load(1);
    int got = 0;
    unsigned char* read = stbi_load_from_memory(data.data(), static_cast<int>(data.size()), w, h, &got, channels);
    if (!read) return false;
    pixels.assign(read, read + static_cast<std::size_t>(*w) * static_cast<std::size_t>(*h) * static_cast<std::size_t>(channels));
    stbi_image_free(read);
    return true;
}

KnobArt::~KnobArt() {
    for (auto& kind : textures_)
        for (auto& layer : kind)
            for (SDL_Texture* t : layer)
                if (t) SDL_DestroyTexture(t);
}

SDL_Texture* KnobArt::layer(KnobKind kind, int layer, int size) {
    int which = -1;
    for (int i = 0; i < kKnobArtSizeCount; ++i)
        if (kKnobArtSizes[i] == size) which = i;
    if (which < 0 || layer < 0 || layer >= kKnobLayers || !r_) return nullptr;
    const int k = static_cast<int>(kind);
    if (tried_[k][layer][which]) return textures_[k][layer][which];
    tried_[k][layer][which] = true;
    const std::string file = std::string(knobKindName(kind)) + "_" + knobLayerName(layer) + "_" + std::to_string(size) + ".png";
    std::vector<unsigned char> rgba;
    int w = 0, h = 0;
    if (!readArtPng("knobs", file, 4, rgba, &w, &h)) return nullptr;
    ++read_;
    unsigned char* pixels = rgba.data();
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    SDL_Texture* t = surface ? SDL_CreateTextureFromSurface(r_, surface) : nullptr;
    if (surface) SDL_FreeSurface(surface);
    if (!t) return nullptr;
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
#if SDL_VERSION_ATLEAST(2, 0, 12) // (the handheld's SDL 2.0.10 has none; it never draws the art)
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
#endif
    textures_[k][layer][which] = t;
    return t;
}

bool KnobArt::draw(KnobKind kind, float cx, float cy, float diameter, float part) {
    const scaled::Place& place = scaled::gPlace;
    if (place.scale <= 1.f || diameter <= 0.f) return false;
    const float real = diameter * place.scale;
    const int size = knobArtSize(real);
    SDL_Texture* layers[kKnobLayers];
    for (int l = 0; l < kKnobLayers; ++l)
        if (!(layers[l] = layer(kind, l, size))) return false;
    const SDL_FRect at = {static_cast<float>(place.x) + cx * place.scale - real / 2.f, static_cast<float>(place.y) + cy * place.scale - real / 2.f,
                          real, real};
    SDL_RenderCopyF(r_, layers[0], nullptr, &at);
    SDL_RenderCopyExF(r_, layers[1], nullptr, &at, static_cast<double>(knobTurn(kind, part)), nullptr, SDL_FLIP_NONE);
    SDL_RenderCopyF(r_, layers[2], nullptr, &at);
    ++gDrawn;
    return true;
}

} // namespace apotheca
