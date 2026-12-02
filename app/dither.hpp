#pragma once
// DITHER for a 16-bit file (2026-12-02, bounces): rounding to 16 bits alone leaves a quiet tail as a grainy buzz that
// follows the sound; a whisper of noise first (TPDF: two flat rolls, up to one step either way) turns it into a steady
// hiss 96 dB down, and the sound's own level is kept on average, even under a step. Only on SOUND (kBounceFloor, one
// step of the file): under it a sample rounds as it always did, so a bounce still ends on its last sound. The same
// dice every time it starts, so a take bounced twice is the same file.

#include <cmath>
#include <cstdint>

namespace apotheca {

class Dither16 {
public:
    explicit Dither16(float floor) : floor_(floor) {}
    void restart() { dice_ = kSeed; }
    std::int16_t operator()(float s) {
        float scaled = (s != s ? 0.f : s) * 32767.f; // (not a number: silence)
        if (std::fabs(s) >= floor_) scaled += roll() - roll();
        const float held = scaled < -32768.f ? -32768.f : (scaled > 32767.f ? 32767.f : scaled);
        return static_cast<std::int16_t>(std::lround(held));
    }

private:
    static constexpr std::uint32_t kSeed = 0x9e3779b9u;
    float roll() { // 0 to 1, flat (xorshift)
        dice_ ^= dice_ << 13;
        dice_ ^= dice_ >> 17;
        dice_ ^= dice_ << 5;
        return static_cast<float>(dice_ >> 8) * (1.f / 16777216.f);
    }
    float floor_;
    std::uint32_t dice_ = kSeed;
};

} // namespace apotheca
