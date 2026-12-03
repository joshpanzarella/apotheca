#pragma once
// THE PHONE'S SCOPE SOURCES THAT THE ENGINE HAS NO TAP FOR (batch H5; docs/dev/ios.md, "The panel's controls"): the
// SCOPE selector's MASTER (what goes to the speaker, after the master's effects and the volume) and INPUT (what the
// input hears while a recording is open). TRACK is the engine's own scope (Engine::setScopeTrack, the SIGNAL line's
// samples) and needs none of this.
//
// A ring of the newest samples, written by one thread and read by another, with no lock and no allocation: MASTER is
// written by the audio callback (main.cpp, after Engine::render, as the clips' tap is) and read by the panel on the app
// thread; INPUT is written and read on the app thread (Session::update, as it hands the input to the recorder). No SDL.

#include <atomic>

namespace apotheca {

class ScopeRing {
public:
    static constexpr int kSize = 1024; // samples kept (the panel reads its newest 256)
    ScopeRing() {
        for (auto& s : ring_) s.store(0.f, std::memory_order_relaxed);
    }
    // `frames` frames of `channels` interleaved channels (1 or 2), each frame kept as the mean of its channels.
    void write(const float* samples, int frames, int channels) {
        if (!samples || frames <= 0 || channels <= 0) return;
        unsigned written = written_.load(std::memory_order_relaxed);
        for (int i = 0; i < frames; ++i) {
            float sum = 0.f;
            for (int c = 0; c < channels; ++c) sum += samples[i * channels + c];
            ring_[written++ % kSize].store(sum / static_cast<float>(channels), std::memory_order_relaxed);
        }
        written_.store(written, std::memory_order_release);
    }
    // The newest `count` (up to kSize), oldest first; zeros before anything was written.
    void read(float* out, int count) const {
        if (count > kSize) count = kSize;
        const unsigned written = written_.load(std::memory_order_acquire);
        for (int i = 0; i < count; ++i) out[i] = ring_[(written - static_cast<unsigned>(count) + static_cast<unsigned>(i)) % kSize].load(std::memory_order_relaxed);
    }
    unsigned written() const { return written_.load(std::memory_order_acquire); }
    void clear() {
        for (auto& s : ring_) s.store(0.f, std::memory_order_relaxed);
    }

private:
    std::atomic<float> ring_[kSize];
    std::atomic<unsigned> written_{0};
};

} // namespace apotheca
