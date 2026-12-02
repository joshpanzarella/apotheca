/*
 * Copyright 2012 Google Inc.
 * 
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 * 
 *      http://www.apache.org/licenses/LICENSE-2.0
 * 
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Changed for Apotheca (2026-11-15): see fm_core.h and third_party/CHANGES.md.
// 2026-12-02: a feedback loop through more than one operator is played (compute_loop).

#ifdef VERBOSE
#include <iostream>
#endif

#include "synth.h"
#include "fm_op_kernel.h"
#include "sin.h"
#include "fm_core.h"

namespace msfa {

struct FmOperatorInfo {
  int in;
  int out;
};

enum FmOperatorFlags {
  OUT_BUS_ONE = 1 << 0,
  OUT_BUS_TWO = 1 << 1,
  OUT_BUS_ADD = 1 << 2,
  IN_BUS_ONE = 1 << 4,
  IN_BUS_TWO = 1 << 5,
  FB_IN = 1 << 6,
  FB_OUT = 1 << 7
};

struct FmAlgorithm {
  int ops[6];
};

const FmAlgorithm algorithms[32] = {
  { { 0xc1, 0x11, 0x11, 0x14, 0x01, 0x14 } }, // 1
  { { 0x01, 0x11, 0x11, 0x14, 0xc1, 0x14 } }, // 2
  { { 0xc1, 0x11, 0x14, 0x01, 0x11, 0x14 } }, // 3
  { { 0x41, 0x11, 0x94, 0x01, 0x11, 0x14 } }, // 4
  { { 0xc1, 0x14, 0x01, 0x14, 0x01, 0x14 } }, // 5
  { { 0x41, 0x94, 0x01, 0x14, 0x01, 0x14 } }, // 6
  { { 0xc1, 0x11, 0x05, 0x14, 0x01, 0x14 } }, // 7
  { { 0x01, 0x11, 0xc5, 0x14, 0x01, 0x14 } }, // 8
  { { 0x01, 0x11, 0x05, 0x14, 0xc1, 0x14 } }, // 9
  { { 0x01, 0x05, 0x14, 0xc1, 0x11, 0x14 } }, // 10
  { { 0xc1, 0x05, 0x14, 0x01, 0x11, 0x14 } }, // 11
  { { 0x01, 0x05, 0x05, 0x14, 0xc1, 0x14 } }, // 12
  { { 0xc1, 0x05, 0x05, 0x14, 0x01, 0x14 } }, // 13
  { { 0xc1, 0x05, 0x11, 0x14, 0x01, 0x14 } }, // 14
  { { 0x01, 0x05, 0x11, 0x14, 0xc1, 0x14 } }, // 15
  { { 0xc1, 0x11, 0x02, 0x25, 0x05, 0x14 } }, // 16
  { { 0x01, 0x11, 0x02, 0x25, 0xc5, 0x14 } }, // 17
  { { 0x01, 0x11, 0x11, 0xc5, 0x05, 0x14 } }, // 18
  { { 0xc1, 0x14, 0x14, 0x01, 0x11, 0x14 } }, // 19
  { { 0x01, 0x05, 0x14, 0xc1, 0x14, 0x14 } }, // 20
  { { 0x01, 0x14, 0x14, 0xc1, 0x14, 0x14 } }, // 21
  { { 0xc1, 0x14, 0x14, 0x14, 0x01, 0x14 } }, // 22
  { { 0xc1, 0x14, 0x14, 0x01, 0x14, 0x04 } }, // 23
  { { 0xc1, 0x14, 0x14, 0x14, 0x04, 0x04 } }, // 24
  { { 0xc1, 0x14, 0x14, 0x04, 0x04, 0x04 } }, // 25
  { { 0xc1, 0x05, 0x14, 0x01, 0x14, 0x04 } }, // 26
  { { 0x01, 0x05, 0x14, 0xc1, 0x14, 0x04 } }, // 27
  { { 0x04, 0xc1, 0x11, 0x14, 0x01, 0x14 } }, // 28
  { { 0xc1, 0x14, 0x01, 0x14, 0x04, 0x04 } }, // 29
  { { 0x04, 0xc1, 0x11, 0x14, 0x04, 0x04 } }, // 30
  { { 0xc1, 0x14, 0x04, 0x04, 0x04, 0x04 } }, // 31
  { { 0xc4, 0x04, 0x04, 0x04, 0x04, 0x04 } }, // 32
};

int n_out(const FmAlgorithm &alg) {
  int count = 0;
  for (int i = 0; i < 6; i++) {
    if ((alg.ops[i] & 7) == OUT_BUS_ADD) count++;
  }
  return count;
}

void FmCore::dump() {
#ifdef VERBOSE
  for (int i = 0; i < 32; i++) {
    cout << (i + 1) << ":";
    const FmAlgorithm &alg = algorithms[i];
    for (int j = 0; j < 6; j++) {
      int flags = alg.ops[j];
      cout << " ";
      if (flags & FB_IN) cout << "[";
      cout << (flags & IN_BUS_ONE ? "1" : flags & IN_BUS_TWO ? "2" : "0") << "->";
      cout << (flags & OUT_BUS_ONE ? "1" : flags & OUT_BUS_TWO ? "2" : "0");
      if (flags & OUT_BUS_ADD) cout << "+";
      //cout << alg.ops[j].in << "->" << alg.ops[j].out;
      if (flags & FB_OUT) cout << "]";
    }
    cout << " " << n_out(alg);
    cout << endl;
  }
#endif
}

bool FmCore::is_carrier(int algorithm, int op) {
  return (algorithms[algorithm & 31].ops[op] & 3) == 0;
}

int FmCore::algorithm_flags(int algorithm, int op) {
  return algorithms[algorithm & 31].ops[op < 0 ? 0 : (op > 5 ? 5 : op)];
}

// A feedback loop through more than one operator (ALGORITHMS 4 and 6: OP6 is fed from OP4, or from OP5),
// as the original plays it: worked out a sample at a time through the loop's operators, the last one's
// two latest outputs summed, scaled by fb_gain (as compute_fb) and added to the first one's phase. Each
// operator writes its bus as compute() below would, so what follows is unchanged; each one's input is
// the one before's output, passed on as a number.
// SPEED: the loop is a chain, each sample waiting on the one before through every operator of it. So
// the operators after it (on 4 and 6, stacks of their own: the TAIL) are worked out in the same pass, a
// sample at a time, in a chain of their own that starts from nothing: they wait on nothing in the loop,
// and the processor does them while the loop waits.
// (Added for Apotheca, 2026-12-02: msfa left "more than one op in a feedback loop" to do.)
struct LoopOp {
  int32_t *out;
  bool chained;  // its input is the operator before's output (else none); the first's is the feedback
  bool add;
  int32_t phase, freq, gain, dgain;
};

// `ops`: kLoop operators of the loop, its last one fed back, then kTail after it (the first with no input).
template <int kLoop, int kTail>
static void compute_loop(const LoopOp *ops, int count, int32_t *fb_buf, int32_t fb_gain) {
  constexpr int kOps = kLoop + kTail;
  int32_t *out[kOps];
  bool chained[kOps], add[kOps];
  int32_t phase[kOps], freq[kOps], gain[kOps], dgain[kOps];
  for (int k = 0; k < kOps; k++) {
    out[k] = ops[k].out, chained[k] = ops[k].chained, add[k] = ops[k].add;
    phase[k] = ops[k].phase, freq[k] = ops[k].freq, gain[k] = ops[k].gain, dgain[k] = ops[k].dgain;
  }
  int32_t y0 = fb_buf[0];
  int32_t y1 = fb_buf[1];
  for (int i = 0; i < count; i++) {
    int32_t y = ((int64_t)(y0 + y1) * fb_gain) >> 32;  // the first one's input
    for (int k = 0; k < kOps; k++) {
      gain[k] += dgain[k];
      int32_t in = k == 0 ? y : (k == kLoop ? 0 : (chained[k] ? y : 0));
      int32_t v = Sin::lookup(phase[k] + in);
      v = ((int64_t)v * (int64_t)gain[k]) >> 24;
      if (add[k]) out[k][i] += v; else out[k][i] = v;
      phase[k] += freq[k];
      if (k == kLoop - 1) {  // the loop's last: fed back
        y0 = y1;
        y1 = v;
      }
      y = v;
    }
  }
  fb_buf[0] = y0;
  fb_buf[1] = y1;
}

// The loop's operators and those after it, as compute_loop takes them, with the buses and phases moved
// on as compute() would move them. Returns how many of the loop's (the sounding ones), with `tail` how
// many after it and `next` the first operator left for compute(); 0, changing nothing, where the loop's
// two ends are not both sounding (then it is not heard). An operator that reads a bus another than the one
// before it wrote, or the tail's first reading anything, ends the pass (inside the loop: 0; no algorithm
// has one).
static int loop_ops(const FmAlgorithm &alg, FmOpParams *params, int first, int last,
                    int32_t *output, int32_t *bus1, int32_t *bus2, bool *has_contents,
                    int from, int count, LoopOp *ops, int *tail, int *next) {
  const auto sounding = [params](int k) {
    return params[k].gain[0] >= kLevelThresh || params[k].gain[1] >= kLevelThresh;
  };
  if (!sounding(first) || !sounding(last)) return 0;
  bool has[3] = { has_contents[0], has_contents[1], has_contents[2] };
  int n = 0, looped = 0, wrote = -1;  // the bus the last sounding operator wrote over (-1: none, or added to)
  int k = first;
  for (; k < 6; k++) {
    int flags = alg.ops[k];
    bool add = (flags & OUT_BUS_ADD) != 0;
    int inbus = (flags >> 4) & 3;
    int outbus = flags & 3;
    if (sounding(k)) {
      if (!has[outbus]) add = false;
      bool reads = k != first && inbus != 0 && has[inbus];
      if (reads && (inbus != wrote || (k > last && n == looped))) {
        if (k <= last) return 0;
        break;
      }
      LoopOp &o = ops[n++];
      o.out = outbus == 0 ? output : (outbus == 1 ? bus1 : bus2);
      o.chained = reads;
      o.add = add;
      o.phase = params[k].phase;
      o.freq = params[k].freq;
      o.dgain = (params[k].gain[1] - params[k].gain[0] + (N >> 1)) >> LG_N;
      o.gain = params[k].gain[0] + from * o.dgain;
      has[outbus] = true;
      wrote = (outbus != 0 && !add) ? outbus : -1;
    } else if (!add) {
      has[outbus] = false;
      if (outbus == wrote) wrote = -1;
    }
    if (k == last) looped = n;
  }
  for (int b = 0; b < 3; b++) has_contents[b] = has[b];
  for (int j = first; j < k; j++) params[j].phase += params[j].freq * count;
  *tail = n - looped;
  *next = k;
  return looped;
}

void FmCore::compute(int32_t *output, FmOpParams *params, int algorithm,
                     int32_t *fb_buf, int32_t fb_gain, int from, int count) {
  const FmAlgorithm alg = algorithms[algorithm];
  bool has_contents[3] = { true, false, false };
  // A loop through more than one operator: its first (FB_IN alone) and last (FB_OUT alone).
  int loop_first = -1, loop_last = -1;
  for (int op = 0; op < 6; op++) {
    if ((alg.ops[op] & (FB_IN | FB_OUT)) == FB_IN) loop_first = op;
    if ((alg.ops[op] & (FB_IN | FB_OUT)) == FB_OUT) loop_last = op;
  }
  for (int op = 0; op < 6; op++) {
    if (op == loop_first && loop_last > op && fb_gain != 0) {
      LoopOp ops[6];
      int tail = 0, next = 6;
      const int n = loop_ops(alg, params, op, loop_last, output, buf_[0].get(), buf_[1].get(),
                             has_contents, from, count, ops, &tail, &next);
      if (n > 0) {
        // (The loop is two or three; the tail up to the rest, four.)
        switch ((n == 3 ? 8 : 0) + tail) {
          case 0: compute_loop<2, 0>(ops, count, fb_buf, fb_gain); break;
          case 1: compute_loop<2, 1>(ops, count, fb_buf, fb_gain); break;
          case 2: compute_loop<2, 2>(ops, count, fb_buf, fb_gain); break;
          case 3: compute_loop<2, 3>(ops, count, fb_buf, fb_gain); break;
          case 4: compute_loop<2, 4>(ops, count, fb_buf, fb_gain); break;
          case 8: compute_loop<3, 0>(ops, count, fb_buf, fb_gain); break;
          case 9: compute_loop<3, 1>(ops, count, fb_buf, fb_gain); break;
          case 10: compute_loop<3, 2>(ops, count, fb_buf, fb_gain); break;
          default: compute_loop<3, 3>(ops, count, fb_buf, fb_gain); break;
        }
        op = next - 1;
        continue;
      }
      // Not heard: the plain way below (no feedback). The loop keeps its last two outputs, as compute_fb
      // keeps an operator's own while it is under kLevelThresh.
    }
    int flags = alg.ops[op];
    bool add = (flags & OUT_BUS_ADD) != 0;
    FmOpParams &param = params[op];
    int inbus = (flags >> 4) & 3;
    int outbus = flags & 3;
    int32_t *outptr = (outbus == 0) ? output : buf_[outbus - 1].get();
    int32_t gain1 = param.gain[0];
    int32_t gain2 = param.gain[1];
    int32_t dgain = (gain2 - gain1 + (N >> 1)) >> LG_N;
    int32_t gain = gain1 + from * dgain;  // before sample `from`
    if (gain1 >= kLevelThresh || gain2 >= kLevelThresh) {
      if (!has_contents[outbus]) {
        add = false;
      }
      if (inbus == 0 || !has_contents[inbus]) {
        if ((flags & 0xc0) == 0xc0 && fb_gain != 0) {
          FmOpKernel::compute_fb(outptr, param.phase, param.freq,
                                 gain, dgain, count,
                                 fb_buf, fb_gain, add);
        } else {
          FmOpKernel::compute_pure(outptr, param.phase, param.freq,
                                   gain, dgain, count, add);
        }
      } else {
        FmOpKernel::compute(outptr, buf_[inbus - 1].get(),
                            param.phase, param.freq, gain, dgain, count, add);
      }
      has_contents[outbus] = true;
    } else if (!add) {
      has_contents[outbus] = false;
    }
    param.phase += param.freq * count;
  }
}

}  // namespace msfa
