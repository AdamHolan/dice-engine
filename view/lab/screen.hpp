#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lab {
using Color = uint32_t; // 0xRRGGBB or the terminal's own background
constexpr Color clear = 0x1000000;
constexpr Color paper = 0x101621, white = 0xeeeae2, dim = 0x98acc2, gold = 0xffcd83;

enum class Depth { Mono, Indexed, RGB };
struct Caps {
    bool unicode;
    Depth depth;
};
Caps detect(bool utf8, std::string_view term, std::string_view colorterm, bool noColor);

struct Cell {
    char32_t glyph = U' ';
    Color fg = white, bg = paper;
    bool operator==(Cell b) const { return glyph == b.glyph && fg == b.fg && bg == b.bg; }
};

struct Screen {
    int cols, rows;
    std::vector<Cell> cells;
    struct Button { int x, y, length; char key; };
    std::vector<Button> buttons;
    char hit(int x, int y) const {
        for (auto b : buttons)
            if (y == b.y && x >= b.x && x < b.x+b.length) return b.key;
        return 0;
    }
    Screen(int w, int h, Color bg) : cols(w), rows(h), cells(w*h, {U' ',white,bg}) {}
    Cell& at(int x, int y) { return cells[y*cols+x]; }
    const Cell& at(int x, int y) const { return cells[y*cols+x]; }

    void label(int x, int y, std::string_view text, Color fg, Color bg) {
        if (y < 0 || y >= rows) return;
        for (char c : text) {
            if (x >= cols) break;
            if (x >= 0) at(x,y) = {char32_t(c),fg,bg};
            ++x;
        }
    }
};

// A new viewport always starts with a full repaint. Cells contain single-column glyphs.
std::string paint(const Screen& now, const Screen* previous, Depth depth);
} // namespace lab
