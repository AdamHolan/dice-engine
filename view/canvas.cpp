#include "canvas.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H

namespace view {
namespace {
struct Fonts {
    FT_Library library{};
    FT_Face faces[3]{};

    Fonts() {
        if (FT_Init_FreeType(&library)) throw std::runtime_error("FreeType unavailable");
        int i = 0;
        for (auto name : {"DejaVu Sans", "DejaVu Sans:style=Bold", "DejaVu Serif"}) {
            auto request = FcNameParse(reinterpret_cast<const FcChar8*>(name));
            FcConfigSubstitute(nullptr, request, FcMatchPattern);
            FcDefaultSubstitute(request);
            FcResult result;
            auto match = FcFontMatch(nullptr, request, &result);
            FcPatternDestroy(request);
            FcChar8* path = nullptr;
            bool ok = match && FcPatternGetString(match, FC_FILE, 0, &path) == FcResultMatch &&
                      !FT_New_Face(library, reinterpret_cast<char*>(path), 0, &faces[i++]);
            if (match) FcPatternDestroy(match);
            if (!ok) throw std::runtime_error("Cannot load desktop font");
        }
    }
    ~Fonts() {
        for (auto face : faces) FT_Done_Face(face);
        FT_Done_FreeType(library);
        FcFini();
    }
};
} // namespace

void Canvas::blend(int x, int y, Ink color, int alpha) {
    if (x < 0 || y < 0 || x >= width || y >= height || alpha <= 0) return;
    auto& pixel = pixels[size_t(y)*width+x];
    if (alpha >= 255) { pixel = color; return; }
    auto mix = [&](int shift) {
        return ((((pixel >> shift) & 255) * (255-alpha) +
                 ((color >> shift) & 255) * alpha + 127) / 255) << shift;
    };
    pixel = mix(16) | mix(8) | mix(0);
}

void Canvas::box(double x, double y, double w, double h, Ink color, double r) {
    for (int j = std::floor(y); j < y+h; ++j)
        for (int i = std::floor(x); i < x+w; ++i) {
            double dx = std::max(std::abs(i+.5-x-w/2) - w/2+r, 0.);
            double dy = std::max(std::abs(j+.5-y-h/2) - h/2+r, 0.);
            blend(i, j, color, r == 0 ? 255 : int(255*(r+.5-std::sqrt(dx*dx+dy*dy))));
        }
}

void Canvas::dot(double x, double y, double r, Ink color) {
    box(x-r, y-r, 2*r, 2*r, color, r);
}

void Canvas::line(double x, double y, double u, double v, double weight, Ink color) {
    double dx = u-x, dy = v-y, r = weight/2;
    double length2 = std::max(dx*dx+dy*dy, .001);
    for (int j = std::floor(std::min(y,v)-r); j < std::max(y,v)+r; ++j)
        for (int i = std::floor(std::min(x,u)-r); i < std::max(x,u)+r; ++i) {
            double a = i+.5-x, b = j+.5-y;
            double t = std::clamp((a*dx+b*dy)/length2, 0., 1.);
            a -= dx*t;
            b -= dy*t;
            blend(i, j, color, int(255*(r+.5-std::sqrt(a*a+b*b))));
        }
}

// All labels in the two examples are ASCII.
void Canvas::text(int x, int baseline, std::string_view s, int size, Ink color, Face face, Align align) {
    static Fonts fonts;
    auto f = fonts.faces[static_cast<int>(face)];
    FT_Set_Pixel_Sizes(f, 0, size);
    auto load = [&](unsigned char c) {
        if (FT_Load_Char(f, c, FT_LOAD_RENDER)) throw std::runtime_error("Missing glyph");
        return int(f->glyph->advance.x >> 6);
    };
    if (align != Align::Left) {
        int span = 0;
        for (auto c : s) span += load(c);
        x -= align == Align::Right ? span : span/2;
    }
    for (auto c : s) {
        int advance = load(c);
        auto glyph = f->glyph;
        auto& b = glyph->bitmap;
        for (unsigned j = 0; j < b.rows; ++j)
            for (unsigned i = 0; i < b.width; ++i)
                blend(x+glyph->bitmap_left+int(i), baseline-glyph->bitmap_top+int(j),
                      color, b.buffer[j*b.pitch+i]);
        x += advance;
    }
}
} // namespace view
