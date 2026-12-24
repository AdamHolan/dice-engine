#include "screen.hpp"

namespace lab {
Caps detect(bool utf8, std::string_view term, std::string_view colorterm, bool noColor) {
    bool rgb = colorterm == "truecolor" || colorterm == "24bit" || term == "foot" ||
               term.find("direct") != term.npos;
    bool indexed = term.find("256") != term.npos;
    if (noColor || term.empty() || term == "dumb") return {utf8,Depth::Mono};
    return {utf8, rgb ? Depth::RGB : indexed ? Depth::Indexed : Depth::Mono};
}

namespace {
void glyph(std::string& out, char32_t c) {
    // The lab's alphabet fits in the BMP.
    if (c < 128) out += char(c);
    else {
        if (c < 2048) out += char(192 | (c>>6));
        else {
            out += char(224 | (c>>12));
            out += char(128 | ((c>>6)&63));
        }
        out += char(128 | (c&63));
    }
}

int index256(int r, int g, int b) {
    auto nearest = [](int v) { return v < 48 ? 0 : std::min(5,(v-35)/40); };
    auto sq = [](int v) { return v*v; };
    auto error = [&](int v) { return sq(v-(nearest(v) ? nearest(v)*40+55 : 0)); };
    int gray = std::clamp(((r+g+b)/3-3)/10,0,23);
    int level = 8+10*gray;
    if (sq(r-level)+sq(g-level)+sq(b-level) < error(r)+error(g)+error(b))
        return 232+gray;
    return 16+36*nearest(r)+6*nearest(g)+nearest(b);
}

void color(std::string& out, Color c, bool bg, Depth depth) {
    if (c == clear) { out += bg ? "\033[49m" : "\033[39m"; return; }
    int r = c>>16, g = (c>>8)&255, b = c&255;
    out += bg ? "\033[48;" : "\033[38;";
    if (depth == Depth::Indexed) out += "5;"+std::to_string(index256(r,g,b));
    else out += "2;"+std::to_string(r)+";"+std::to_string(g)+";"+std::to_string(b);
    out += 'm';
}
} // namespace

std::string paint(const Screen& now, const Screen* prev, Depth depth) {
    std::string out;
    if (!prev || prev->cols != now.cols || prev->rows != now.rows) {
        prev = nullptr;
        out = "\033[0m\033[2J";
    }
    Color fg = clear, bg = clear;
    for (int y = 0; y < now.rows; ++y) {
        bool contiguous = false;
        for (int x = 0; x < now.cols; ++x) {
            Cell cell = now.at(x,y);
            if (prev && prev->at(x,y) == cell) { contiguous = false; continue; }
            if (!contiguous) {
                out += "\033["+std::to_string(y+1)+";"+std::to_string(x+1)+"H";
                contiguous = true;
            }
            if (depth != Depth::Mono) {
                if (cell.bg != bg) color(out, bg = cell.bg, true, depth);
                if (cell.fg != fg) color(out, fg = cell.fg, false, depth);
            }
            glyph(out,cell.glyph);
        }
    }
    if (!out.empty()) out += "\033[0m";
    return out;
}
} // namespace lab
