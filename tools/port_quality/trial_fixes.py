#!/usr/bin/env python3
"""TRIAL FIXES FOR CLAIRAUDIENT, ON A COPY (docs/plans/shapetaker-ports-plan.md, "Sound quality, measured").

Never applied to engine/src: it copies engine/src/shapetaker (and the two headers it leans on) into OUT_DIR and
patches the copy of clairaudient_core.hpp, so the trials can be measured beside the shipped sound. The env var
PQ_FIX picks them, as bits (0, the default, is the shipped sums to the bit):
    1  the wrap's BLEP in both directions (it is skipped while a copy runs backwards: REVERSE, MUTUAL)
    2  the BLEP taken through the output tanh: each wrap's step is measured where it comes OUT of the tanh
       (EQUAL fade only in this trial; SWAP keeps the shipped way)
    4  the wrap's step measured on the sigmoid as the formant has shaped it this sample (not the unshaped one)
    8  no bus colour (VINTAGE's tanh at the plain rate), to see what it costs

    tools/port_quality/trial_fixes.py OUT_DIR
    c++ -std=c++17 -O2 -IOUT_DIR -IBIN_DIR -Iengine/include -Iengine/src tools/port_quality/render.cpp \\
        build/libapotheca_engine.a build/libmsfa.a build/libeasycz.a -o BIN_DIR/port_quality_fix
    PQ_FIX=6 BIN_DIR/port_quality_fix clair note=84 os=4 ...

(BIN_DIR is build.sh's, for the double copy's header.) Measured with these on 2026-12-03: the plan's table.
"""
import shutil
import sys
from pathlib import Path

src = Path(__file__).resolve().parents[2] / "engine" / "src"
out = Path(sys.argv[1])
for d in ("shapetaker", "fx", "jx3p"):
    (out / d).mkdir(parents=True, exist_ok=True)
for f in (src / "shapetaker").glob("*.hpp"):
    shutil.copy(f, out / "shapetaker" / f.name)
shutil.copy(src / "fx" / "halfband.hpp", out / "fx")
shutil.copy(src / "jx3p" / "ir3109.hpp", out / "jx3p")
p = out / "shapetaker" / "clairaudient_core.hpp"
s = p.read_text()

# ---- 1 and 2 ----
s = s.replace('#include <cstdint>\n', '#include <cstdint>\n#include <cstdlib>\ninline int pqFix() { static int f = std::getenv("PQ_FIX") ? std::atoi(std::getenv("PQ_FIX")) : 0; return f; }\n', 1)
old = '''                if (vs.v.a.dir > 0.f) osc1A -= vOsc.wrapJump * phaseWrapBlep(vs.v.a.phase, vOsc.deltaA);
                if (vs.v.b.dir > 0.f) osc1B -= vOsc.wrapJump * phaseWrapBlep(vs.v.b.phase, vOsc.deltaB);
                if (vs.z.a.dir > 0.f) osc2A -= zOsc.wrapJump * phaseWrapBlep(vs.z.a.phase, zOsc.deltaA);
                if (vs.z.b.dir > 0.f) osc2B -= zOsc.wrapJump * phaseWrapBlep(vs.z.b.phase, zOsc.deltaB);
            }
'''
new = '''                const bool both = (pqFix() & 1) != 0;
                cb[0] = (both || vs.v.a.dir > 0.f) ? -vOsc.wrapJump * phaseWrapBlep(vs.v.a.phase, vOsc.deltaA) : 0.f;
                cb[1] = (both || vs.v.b.dir > 0.f) ? -vOsc.wrapJump * phaseWrapBlep(vs.v.b.phase, vOsc.deltaB) : 0.f;
                cb[2] = (both || vs.z.a.dir > 0.f) ? -zOsc.wrapJump * phaseWrapBlep(vs.z.a.phase, zOsc.deltaA) : 0.f;
                cb[3] = (both || vs.z.b.dir > 0.f) ? -zOsc.wrapJump * phaseWrapBlep(vs.z.b.phase, zOsc.deltaB) : 0.f;
                D[0] = -2.f * vOsc.wrapJump * vs.v.a.dir, D[1] = -2.f * vOsc.wrapJump * vs.v.b.dir;
                D[2] = -2.f * zOsc.wrapJump * vs.z.a.dir, D[3] = -2.f * zOsc.wrapJump * vs.z.b.dir;
                after[0] = vs.v.a.dir > 0.f ? vs.v.a.phase < vOsc.deltaA : vs.v.a.phase > 1.f - vOsc.deltaA;
                after[1] = vs.v.b.dir > 0.f ? vs.v.b.phase < vOsc.deltaB : vs.v.b.phase > 1.f - vOsc.deltaB;
                after[2] = vs.z.a.dir > 0.f ? vs.z.a.phase < zOsc.deltaA : vs.z.a.phase > 1.f - zOsc.deltaA;
                after[3] = vs.z.b.dir > 0.f ? vs.z.b.phase < zOsc.deltaB : vs.z.b.phase > 1.f - zOsc.deltaB;
                if (!(pqFix() & 2)) {
                    osc1A += cb[0], osc1B += cb[1], osc2A += cb[2], osc2B += cb[3];
                    cb[0] = cb[1] = cb[2] = cb[3] = 0.f;
                }
            }
'''
assert old in s
s = s.replace(old, new)
old = '''            float osc1A, osc1B, osc2A, osc2B;
            if (isPwm) {'''
new = '''            float osc1A, osc1B, osc2A, osc2B;
            float cb[4] = {0.f, 0.f, 0.f, 0.f}, D[4] = {0.f, 0.f, 0.f, 0.f};
            bool after[4] = {false, false, false, false};
            if (isPwm) {'''
assert old in s
s = s.replace(old, new)
old = '''            leftOutput = OscillatorHelper::fastTanh(leftOutput);
            rightOutput = OscillatorHelper::fastTanh(rightOutput);
'''
new = '''            if ((pqFix() & 2) && !stereoSwap && (cb[0] != 0.f || cb[1] != 0.f || cb[2] != 0.f || cb[3] != 0.f)) {
                // The BLEP through the tanh: each wrap's step is measured where it comes out of the tanh.
                const float g = widthCoeffs.sideGain;
                const float wL[4] = {0.5f * (1 + g) * xfadeCos, 0.5f * (1 - g) * xfadeCos, 0.5f * (1 + g) * xfadeSin, 0.5f * (1 - g) * xfadeSin};
                const float wR[4] = {0.5f * (1 - g) * xfadeCos, 0.5f * (1 + g) * xfadeCos, 0.5f * (1 - g) * xfadeSin, 0.5f * (1 + g) * xfadeSin};
                float outL = OscillatorHelper::fastTanh(leftOutput), outR = OscillatorHelper::fastTanh(rightOutput);
                for (int i = 0; i < 4; ++i) {
                    if (cb[i] == 0.f || D[i] == 0.f) continue;
                    const float duL = wL[i] * D[i], duR = wR[i] * D[i];
                    const float doL = after[i] ? OscillatorHelper::fastTanh(leftOutput) - OscillatorHelper::fastTanh(leftOutput - duL)
                                               : OscillatorHelper::fastTanh(leftOutput + duL) - OscillatorHelper::fastTanh(leftOutput);
                    const float doR = after[i] ? OscillatorHelper::fastTanh(rightOutput) - OscillatorHelper::fastTanh(rightOutput - duR)
                                               : OscillatorHelper::fastTanh(rightOutput + duR) - OscillatorHelper::fastTanh(rightOutput);
                    outL += cb[i] * doL / D[i];
                    outR += cb[i] * doR / D[i];
                }
                leftOutput = outL, rightOutput = outR;
            } else {
                if (pqFix() & 2) { // (swap mode, or nothing near a wrap): the BLEP before the tanh, as shipped
                    const float g = widthCoeffs.sideGain;
                    if (!stereoSwap) {
                        float l0 = cb[0] * xfadeCos + cb[2] * xfadeSin, r0 = cb[1] * xfadeCos + cb[3] * xfadeSin;
                        leftOutput += 0.5f * (l0 + r0) + 0.5f * (l0 - r0) * g;
                        rightOutput += 0.5f * (l0 + r0) - 0.5f * (l0 - r0) * g;
                    }
                }
                leftOutput = OscillatorHelper::fastTanh(leftOutput);
                rightOutput = OscillatorHelper::fastTanh(rightOutput);
            }
'''
assert old in s
s = s.replace(old, new)

# ---- 4 ----
old = '''                const bool both = (pqFix() & 1) != 0;'''
new = '''                const bool both = (pqFix() & 1) != 0;
                float jV[2] = {vOsc.wrapJump, vOsc.wrapJump}, jZ[2] = {zOsc.wrapJump, zOsc.wrapJump};
                if (pqFix() & 4) {
                    auto jump = [](const OscillatorPairFrame& o, float r, float c, float air) {
                        return 0.5f * (OscillatorHelper::voicedSigmoidSaw(0.9999f, o.blend, r, c, o.lowShape, air, o.season) -
                                       OscillatorHelper::voicedSigmoidSaw(0.0001f, o.blend, r, c, o.lowShape, air, o.season));
                    };
                    if (phaseWrapBlep(vs.v.a.phase, vOsc.deltaA) != 0.f) jV[0] = jump(vOsc, r1A, c1A, vOsc.airGainA);
                    if (phaseWrapBlep(vs.v.b.phase, vOsc.deltaB) != 0.f) jV[1] = jump(vOsc, r1B, c1B, vOsc.airGainB);
                    if (phaseWrapBlep(vs.z.a.phase, zOsc.deltaA) != 0.f) jZ[0] = jump(zOsc, r2A, c2A, zOsc.airGainA);
                    if (phaseWrapBlep(vs.z.b.phase, zOsc.deltaB) != 0.f) jZ[1] = jump(zOsc, r2B, c2B, zOsc.airGainB);
                }'''
assert old in s
s = s.replace(old, new)
for a, b in (('-vOsc.wrapJump * phaseWrapBlep(vs.v.a.phase', '-jV[0] * phaseWrapBlep(vs.v.a.phase'),
             ('-vOsc.wrapJump * phaseWrapBlep(vs.v.b.phase', '-jV[1] * phaseWrapBlep(vs.v.b.phase'),
             ('-zOsc.wrapJump * phaseWrapBlep(vs.z.a.phase', '-jZ[0] * phaseWrapBlep(vs.z.a.phase'),
             ('-zOsc.wrapJump * phaseWrapBlep(vs.z.b.phase', '-jZ[1] * phaseWrapBlep(vs.z.b.phase'),
             ('D[0] = -2.f * vOsc.wrapJump * vs.v.a.dir, D[1] = -2.f * vOsc.wrapJump * vs.v.b.dir;', 'D[0] = -2.f * jV[0] * vs.v.a.dir, D[1] = -2.f * jV[1] * vs.v.b.dir;'),
             ('D[2] = -2.f * zOsc.wrapJump * vs.z.a.dir, D[3] = -2.f * zOsc.wrapJump * vs.z.b.dir;', 'D[2] = -2.f * jZ[0] * vs.z.a.dir, D[3] = -2.f * jZ[1] * vs.z.b.dir;')):
    assert a in s, a
    s = s.replace(a, b)

# ---- 8 ----
old = "        if (outputColorLocal > 0.f) {"
assert s.count(old) == 2
s = s.replace(old, "        if (outputColorLocal > 0.f && !(pqFix() & 8)) {")
p.write_text(s)
print(f"patched {p}")
