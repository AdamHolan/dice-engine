#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace view {
// Packed 0xRRGGBB. The desktop and the offscreen checks use identical pixels.
using Ink = uint32_t;
enum class Face { Sans, Bold, Serif };
enum class Align { Left, Center, Right };

class Canvas {
    void blend(int x, int y, Ink color, int alpha);
public:
    const int width, height;
    std::vector<Ink> pixels;

    Canvas(int w, int h, Ink paper) : width(w), height(h), pixels(size_t(w)*h, paper) {}
    void box(double x, double y, double w, double h, Ink color, double radius = 0);
    void dot(double x, double y, double r, Ink color);
    void line(double x, double y, double u, double v, double weight, Ink color);
    void text(int x, int baseline, std::string_view s, int size, Ink color,
              Face face = Face::Sans, Align align = Align::Left);
};
} // namespace view
