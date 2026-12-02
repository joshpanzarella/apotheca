#pragma once

// READING A RECORDING BETWEEN SAMPLES: 4-point, 3rd-order Hermite. CLOUD's grains, the SAMPLER's voices and a
// pitched drum hit read through it (2026-12-02, owner: a straight line between two samples dulled a sound pitched
// down and left images of the highs pitched up).
//
// hermite(xm1, x0, x1, x2, f): the curve between x0 and x1, f of the way (0 to 1), through the samples either
// side; the same curve as the usual c3 f^3 + c2 f^2 + c1 f + x0, in fewer sums. At f = 0 it is x0 to the bit
// (each sum is multiplied by f), so a recording read at its own pitch is the file.
//
// hermiteAt(d, length, at, f): the same read at `at` (whole) + f in a recording of `length` samples, where a
// sample before the first or after the last is silence (the recording's own edges, never memory past them).
// Inside, a plain read of four; only the two samples at each end take the slow way.

namespace apotheca {

inline float hermite(float xm1, float x0, float x1, float x2, float f) {
    const float c = 0.5f * (x1 - xm1);
    const float v = x0 - x1;
    const float w = c + v;
    const float a = w + v + 0.5f * (x2 - x0);
    const float b = w + a;
    return ((a * f - b) * f + c) * f + x0;
}

inline float hermiteAt(const float* d, int length, int at, float f) {
    if (at >= 1 && at + 2 < length) return hermite(d[at - 1], d[at], d[at + 1], d[at + 2], f);
    const auto in = [d, length](int i) { return i >= 0 && i < length ? d[i] : 0.f; };
    return hermite(in(at - 1), in(at), in(at + 1), in(at + 2), f);
}

} // namespace apotheca
