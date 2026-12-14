#pragma once
// DICE (dice_rule.hpp): each track's loop of rolls, the random sampler's own (third_party/eurorack/marbles, MIT:
// its generator, its stream and its DEJA VU sequence). Kept behind this, in engine/src/dice_loop.cpp, so the
// module's macros stay out of the engine; on the heap, made once with the Engine, so an Engine on a test's stack
// is no bigger (tests.md: three at the most).
//
// One roll a step, kept for the last four steps: a PAIRED track goes through a step twice (telling, then
// playing) and asks the step after ahead each time; a CLOCK DIVIDE x2 track two steps and one ahead. Every
// asking of one step gets the same roll, and the loop moves on once.

#include <cstdint>
#include <memory>

namespace apotheca {

class DiceLoops {
public:
    explicit DiceLoops(int tracks);
    ~DiceLoops();
    DiceLoops(const DiceLoops&) = delete;
    DiceLoops& operator=(const DiceLoops&) = delete;
    // The track's loop from the top, from this seed (Play; a new seed while playing). Forgets the steps rolled.
    void seed(int track, std::uint32_t seed);
    // The roll for the step `key` (any number a step is told by; the same key, the same roll), 0 up to 1, not yet
    // shaped. A key not among the last four moves the loop on by one, as DEJA VU (0..100) and LENGTH (1..16) say.
    float roll(int track, long key, int dejaVu, int length);

private:
    struct Loop;
    std::unique_ptr<Loop[]> loops_;
    int tracks_ = 0;
};

} // namespace apotheca
