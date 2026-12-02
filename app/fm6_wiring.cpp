#include "fm6_wiring.hpp"

#include <cmath>
#include <cstdio>

namespace apotheca {

using namespace ui;

namespace {
constexpr int kOps = 6;
constexpr int kOutDrop = 5; // from a carrier's foot down to the output's line
constexpr int kNameGap = 5; // under the box's name, before the picture
constexpr int kEdge = 4;    // inside the box's edge

// The modulator's first target: the one it stands over (the lowest numbered it bends), or 0 for a carrier.
int firstTarget(const fm6::Wiring& w, int op) {
    for (int c = 1; c <= kOps; ++c)
        if (w.bends[op][c]) return c;
    return 0;
}
} // namespace

// Each carrier a column, left to right from OP1; over each, what bends it, side by side, each as wide as
// what stands over it. A modulator that bends more than one stands over the middle of them.
WiringLayout layOutWiring(const fm6::Wiring& w) {
    WiringLayout l;
    // Rows: a carrier on 0, a modulator one over the highest it bends (a modulator is always a higher
    // number than what it bends, so one pass from OP1 up finds each).
    int top = 0;
    for (int op = 1; op <= kOps; ++op) {
        int row = 0;
        if (!w.carrier[op])
            for (int c = 1; c <= kOps; ++c)
                if (w.bends[op][c] && l.row[c] + 1 > row) row = l.row[c] + 1;
        l.row[op] = row;
        top = row > top ? row : top;
    }
    l.rows = top + 1;
    // Widths, from OP6 down: an operator is as wide as what stands over it, and at least one column.
    int width[7] = {};
    for (int op = kOps; op >= 1; --op) {
        int over = 0;
        for (int m = op + 1; m <= kOps; ++m)
            if (!w.carrier[m] && firstTarget(w, m) == op) over += width[m];
        width[op] = over > 1 ? over : 1;
    }
    // Places, from each carrier up: what stands over an operator is spread across its width, centred.
    float left[7] = {};
    float next = 0.f;
    for (int op = 1; op <= kOps; ++op) {
        if (w.carrier[op]) {
            left[op] = next;
            next += static_cast<float>(width[op]);
        }
    }
    l.columns = static_cast<int>(next);
    // (An operator is exactly as wide as what stands over it, or one column with nothing over it: so
    // what stands over it fills its width from its left.)
    for (int op = 1; op <= kOps; ++op) {
        l.column[op] = left[op] + width[op] / 2.f;
        float at = left[op];
        for (int m = op + 1; m <= kOps; ++m)
            if (!w.carrier[m] && firstTarget(w, m) == op) left[m] = at, at += static_cast<float>(width[m]);
    }
    // One that bends more than one: over their middle. (None of the 32 has another standing over it, so it
    // moves alone; ui_test's check of every layout would see one that did.)
    for (int op = 1; op <= kOps; ++op) {
        float sum = 0.f;
        int count = 0;
        for (int c = 1; c <= kOps; ++c)
            if (w.bends[op][c]) sum += l.column[c], ++count;
        if (count >= 2) l.column[op] = sum / count;
    }
    return l;
}

WiringPlaces placeWiring(const WiringLayout& l, int x, int y, int w, int h, float nameH) {
    WiringPlaces p;
    p.nameX = x + 7.f, p.nameY = y + 7.f; // where a box's name stands (valueBox's place)
    const int top = y + 7 + static_cast<int>(std::ceil(nameH)) + kNameGap, outY = y + h - kEdge - 1;
    const int carrierFoot = outY - kOutDrop;
    const int columns = l.columns > 0 ? l.columns : 1, rows = l.rows > 0 ? l.rows : 1;
    // Room for the feedback's loop over the top row and right of the last column: kWiringLoop and its line.
    int colPitch = columns > 1 ? (w - 2 * kEdge - kWiringOpW - kWiringLoop - 1) / (columns - 1) : kWiringPitchMost;
    int rowPitch = rows > 1 ? (carrierFoot - top - kWiringOpH) / (rows - 1) : kWiringPitchMost;
    colPitch = colPitch > kWiringPitchMost ? kWiringPitchMost : colPitch;
    rowPitch = rowPitch > kWiringPitchMost ? kWiringPitchMost : rowPitch;
    const int span = (columns - 1) * colPitch + kWiringOpW;
    const int left = x + (w - span - kWiringLoop - 1) / 2; // (centred with the loop's room at the right)
    for (int op = 1; op <= kOps; ++op) {
        const int cx = left + kWiringOpW / 2 + static_cast<int>(std::lround((l.column[op] - 0.5f) * colPitch));
        p.op[op] = {cx - kWiringOpW / 2, carrierFoot - kWiringOpH - l.row[op] * rowPitch, kWiringOpW, kWiringOpH};
    }
    p.outY = outY;
    p.outFrom = x + w, p.outTo = x;
    for (int op = 1; op <= kOps; ++op) {
        if (l.row[op] != 0) continue;
        p.outFrom = p.op[op].x < p.outFrom ? p.op[op].x : p.outFrom;
        p.outTo = p.op[op].x + kWiringOpW > p.outTo ? p.op[op].x + kWiringOpW : p.outTo;
    }
    return p;
}

void drawWiring(SDL_Renderer* r, const Fonts& fonts, int x, int y, int w, int h, int algorithm, int opsOn) {
    algorithm = algorithm < 0 ? 0 : (algorithm > 31 ? 31 : algorithm);
    const fm6::Wiring wiring = fm6::wiring(algorithm);
    const WiringLayout layout = layOutWiring(wiring);
    char name[24];
    std::snprintf(name, sizeof name, "ALGORITHM %d", algorithm + 1);
    const Font& nameFont = fonts.within(&Fonts::small, name, w - 14.f);
    const WiringPlaces p = placeWiring(layout, x, y, w, h, nameFont.capHeight());
    box(r, x, y, w, h, kPanel, kLine);
    nameFont.draw(r, p.nameX, p.nameY, name, kDim);
    const auto middle = [&](int op) { return p.op[op].x + kWiringOpW / 2; };
    // The bends: down from the modulator's foot to halfway, across, and down into the one it bends.
    for (int m = 1; m <= kOps; ++m)
        for (int c = 1; c <= kOps; ++c) {
            if (!wiring.bends[m][c]) continue;
            const int from = p.op[m].y + kWiringOpH, to = p.op[c].y, half = from + (to - from) / 2;
            const int mx = middle(m), cx = middle(c);
            if (mx == cx) {
                fill(r, mx, from, 1, to - from, kDim);
                continue;
            }
            fill(r, mx, from, 1, half - from + 1, kDim);
            fill(r, mx < cx ? mx : cx, half, (mx < cx ? cx - mx : mx - cx) + 1, 1, kDim);
            fill(r, cx, half, 1, to - half, kDim);
        }
    // The carriers, down to the output's line.
    for (int op = 1; op <= kOps; ++op)
        if (wiring.carrier[op]) fill(r, middle(op), p.op[op].y + kWiringOpH, 1, p.outY - (p.op[op].y + kWiringOpH), kDim);
    fill(r, p.outFrom, p.outY, p.outTo - p.outFrom, 2, kDim);
    // The feedback: out of the right of the one it comes from, up past the top of the one it goes into, and down into it.
    if (wiring.feedbackFrom >= 1 && wiring.feedbackTo >= 1) {
        const SDL_Rect& f = p.op[wiring.feedbackFrom];
        const SDL_Rect& t = p.op[wiring.feedbackTo];
        const int right = (f.x + f.w > t.x + t.w ? f.x + f.w : t.x + t.w) + kWiringLoop, over = t.y - kWiringLoop, fy = f.y + f.h / 2;
        fill(r, f.x + f.w, fy, right - (f.x + f.w), 1, kBrass);
        fill(r, right, over, 1, fy - over + 1, kBrass);
        fill(r, middle(wiring.feedbackTo), over, right - middle(wiring.feedbackTo), 1, kBrass);
        fill(r, middle(wiring.feedbackTo), over, 1, t.y - over, kBrass);
    }
    // The operators: numbered boxes, faded where the operator is off.
    const Font& digits = fonts.fixed().small;
    for (int op = 1; op <= kOps; ++op) {
        const bool on = (opsOn >> (6 - op)) & 1;
        const SDL_Rect& b = p.op[op];
        box(r, b.x, b.y, b.w, b.h, on ? kPanel2 : kPanel, on ? kText : kLine);
        const char number[2] = {static_cast<char>('0' + op), 0};
        digits.drawCentered(r, b.x + b.w / 2.f, b.y + (b.h - digits.capHeight()) / 2.f, number, on ? kText : kDim);
    }
}

} // namespace apotheca
