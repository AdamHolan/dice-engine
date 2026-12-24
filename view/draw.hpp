#pragma once
#include "canvas.hpp"
#include "examples.hpp"
#include <algorithm>

namespace view {
constexpr int minWidth = 300, minHeight = 500;
struct Layout {
    int width, height, pitch, left, top;

    Layout(int w, int h) : width(w), height(h),
        pitch(2 * (std::min({w-36, h-254, 576}) / (2*side))),
        left((w-side*pitch)/2), top((h-side*pitch)/2+4) {}
    int x(int col) const { return left+col*pitch+pitch/2; }
    int y(int row) const { return top+row*pitch+pitch/2; }
    Action hit(int x, int y) const;
};

struct Palette {
    Ink paper, ink, muted, rule, floor, guide, block, you, scout;
};
const Palette& palette(Style style);
Canvas draw(const State& state, Layout layout);
} // namespace view
