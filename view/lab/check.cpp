#include "study.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace lab;
constexpr Caps rgb{true,Depth::RGB};

void check(bool condition, const char* why) {
    if (!condition) throw std::runtime_error(why);
}

void comparisons() {
    int count = 0;
    for (auto [w,h] : {std::pair{42,18},{54,37},{68,37},{82,38}}) {
        for (int options=0; options<8; ++options) {
            Study s;
            s.square = options&1;
            s.zoom = options&2;
            s.bare = options&4;
            s.tick = 31;
            Projection p(s,w-4,h-9);
            for (int i=0; i<4; ++i) {
                s.light = Light(i);
                auto first = render(s,rgb,w,h);
                for (char k : {'1','2','3','4'}) {
                    s.key(k,rgb);
                    auto frame = render(s,rgb,w,h);
                    int players = 0, lamps = 0, dots = 0, blocks = 0;
                    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
                        auto c = frame.at(x,y);
                        if (s.bare) check(c.bg == clear,"painted over terminal background");
                        if (k == '1') check(c.glyph < 128,"text must stay ASCII");
                        if (c.glyph == '@') {
                            check(x==2+p.col(-3) && y==5+p.row(0),"player moved");
                            ++players;
                        }
                        if (c.glyph == U'✦' || c.glyph == '*') {
                            check(x==2+p.col(-8) && y==5+p.row(-2),"lantern moved");
                            ++lamps;
                        }
                        dots += c.glyph >= 0x2800 && c.glyph < 0x2900;
                        blocks += c.glyph == U'▀' || c.glyph == U'█';
                    }
                    check(players == 1 && lamps == 1 && s.tick == 31,"comparison lost state");
                    if (k=='2') check(dots && !blocks,"Braille mode");
                    if (k=='3') check(!dots && blocks,"block mode");
                    for (auto b : frame.buttons)
                        check(b.x>=0 && b.x+b.length<=w && frame.hit(b.x,b.y)==b.key,"hit area");
                    check(s.mode==Mode(k-'1'),"mode key");
                    ++count;
                }
                check(first.cells==render(s,rgb,w,h).cells,"round trip");
                s.key('\t',rgb);
                check(s.mode==Mode::Blocks,"previous mode");
                s.key('\t',rgb);
                check(first.cells==render(s,rgb,w,h).cells,"A/B round trip");
            }
        }
    }
    std::cout << count << " scene comparisons passed\n";
}

void capabilities() {
    check(detect(true,"foot","",false).depth==Depth::RGB,"foot");
    check(detect(true,"xterm","24bit",false).depth==Depth::RGB,"24bit");
    check(detect(true,"xterm-256color","",false).depth==Depth::Indexed,"256");
    check(!rich(detect(false,"foot","",false)),"locale");
    check(!rich(detect(true,"dumb","",false)),"fallback");
    check(detect(true,"foot","truecolor",true).depth==Depth::Mono,"NO_COLOR");
    for (auto caps : {Caps{false,Depth::RGB},Caps{true,Depth::Mono}}) {
        auto map = render(Study{},caps,54,37);
        for (auto c : map.cells) check(c.glyph<128,"fallback emitted unicode");
    }
    auto frame = render(Study{},rgb,54,37);
    auto indexed = paint(frame,nullptr,Depth::Indexed);
    check(indexed.find("[38;5;")!=indexed.npos && indexed.find("[48;2;")==indexed.npos,"palette");
    auto tiny = render(Study{},rgb,1,1);
    check(tiny.cells.size()==1 && tiny.cells[0].glyph=='R',"tiny");
    check(paint(frame,&tiny,rgb.depth)==paint(frame,nullptr,rgb.depth),"resize repaint");
}

void animation() {
    Study s;
    s.paused = true;
    auto start = render(s,rgb,68,37);
    auto prev = start;
    size_t bytes = 0;
    for (int i=0; i<period; ++i) {
        s.key('.',rgb);
        auto frame = render(s,rgb,68,37);
        auto delta = paint(frame,&prev,rgb.depth);
        check(s.paused && !delta.empty() && delta.find("[2J")==delta.npos,"frame diff");
        check(paint(frame,&frame,rgb.depth).empty(),"idle repaint");
        bytes += delta.size();
        prev = std::move(frame);
    }
    check(s.tick==0 && prev.cells==start.cells,"loop seam");
    auto size = paint(start,nullptr,rgb.depth).size();
    check(bytes < size*period/2,"excessive output");
    std::cout << "68x37 RGB mixed, full " << size << " bytes, average update "
              << bytes/period << " bytes over " << period << " frames\n";
}
} // namespace

int main() try {
    comparisons();
    capabilities();
    animation();
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
