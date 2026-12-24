#include "draw.hpp"
#include <png.h>
#include <iostream>
#include <string>

using namespace view;

static void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

static void sample(const Canvas& c, std::string path) {
    std::vector<unsigned char> bytes;
    for (auto color : c.pixels)
        for (int shift : {16,8,0}) bytes.push_back((color >> shift) & 255);
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    png.width = c.width;
    png.height = c.height;
    png.format = PNG_FORMAT_RGB;
    require(png_image_write_to_file(&png,path.c_str(),0,bytes.data(),0,nullptr), "PNG write");
}

static void fixtures() {
    for (auto& example : examples) {
        example.validate();
        auto& f = example.frames;
        require(f[0].scout && f[1].scout && !f[2].scout &&
                !(*f[0].scout == *f[1].scout) && !(f[0].you == f[1].you),
                "expected a move and a lost contact");
    }
    auto rejects = [](Example bad) {
        try { bad.validate(); } catch (const std::logic_error&) { return true; }
        return false;
    };
    Example bad = examples[0];
    bad.rows[0] = ".";
    require(rejects(bad), "short row");
    bad = examples[0];
    bad.rows[0] = "   .v.   ";
    require(rejects(bad), "inward exit");
    for (Cell invalid : {Cell{-1,0}, {0,0}, {2,3}, {3,6}, {4,0}}) {
        bad = examples[0];
        bad.frames[0].scout = invalid;
        require(rejects(bad), "invalid token");
    }
}

// Scan the actual rendered footprint, independently of the drawing passes.
static void inspect(const State& s, Layout l, const Canvas& c) {
    auto p = palette(s.style);
    for (int row = 0; row < side; ++row)
        for (int col = 0; col < side; ++col) {
            Cell cell{col,row};
            char ch = s.example().at(cell);
            int you = 0, scout = 0, block = 0, paper = 0, ink = 0;
            for (int y = l.top+row*l.pitch; y < l.top+(row+1)*l.pitch; ++y)
                for (int x = l.left+col*l.pitch; x < l.left+(col+1)*l.pitch; ++x) {
                    auto pixel = c.pixels.at(y*c.width+x);
                    you += pixel == p.you;
                    scout += pixel == p.scout;
                    block += pixel == p.block;
                    paper += pixel == p.paper;
                    if (std::abs(x-l.x(col)) < l.pitch/3 && std::abs(y-l.y(row)) < l.pitch/3)
                        ink += pixel == p.ink;
                }
            require(cell == s.frame().you ? you >= 8 : you == 0, "self position");
            require(s.frame().scout == cell ? scout >= 8 : scout == 0, "scout position/visibility");
            require((paper == l.pitch*l.pitch) == (ch == ' '), "blank unknown footprint");
            if (ch == '#') require(block > 16, "missing obstacle");
            if (arrows.find(ch) != string_view::npos) require(ink > 10, "missing exit");
        }
}

// An old position must return to its exact unoccupied appearance. The third
// frame gives a second, independent view of each vacated square.
static void checkVacated(State s, Layout l) {
    auto first = draw(s,l);
    auto a = s.frame();
    s.apply(Action::Next);
    auto second = draw(s,l);
    auto b = s.frame();
    s.apply(Action::Next);
    auto last = draw(s,l);
    auto same = [&](const Canvas& ref, const Canvas& now, Cell cell) {
        for (int j = 0; j < l.pitch; ++j) {
            int start = (l.top+cell.y*l.pitch+j)*l.width+l.left+cell.x*l.pitch;
            require(std::equal(ref.pixels.begin()+start,ref.pixels.begin()+start+l.pitch,
                               now.pixels.begin()+start), "stale token");
        }
    };
    same(last, second, a.you);
    same(last, second, *a.scout);
    same(first, last, b.you);
    same(first, last, *b.scout);
}

int main(int argc, char** argv) try {
    require(argc == 2, "pass output directory");
    fixtures();
    State s;
    int checks = 0;
    for (int scene : {0,1}) {
        for (int step : {0,1,2}) {
            require(s.scene == scene && s.step == step && s.frame().scout.has_value() == (step < 2),
                    "snapshot replay");
            auto before = &s.frame();
            for (bool measure : {false,true}) {
                for (Action style : {Action::Plan,Action::Tiles,Action::Trace}) {
                    s.apply(style);
                    require(int(s.style) == int(style), "wrong style selected");
                    require(&s.frame() == before && s.distance == measure, "style lost state");
                    Layout normal(390,610);
                    auto original = draw(s,normal);
                    for (Layout l : {normal,Layout(minWidth,minHeight),Layout(337,523),Layout(800,900)}) {
                        require(l.hit(l.width/6,24) == Action::Plan &&
                                l.hit(l.width/2,24) == Action::Tiles &&
                                l.hit(5*l.width/6,24) == Action::Trace &&
                                l.hit(l.width-90,83) == Action::Switch &&
                                l.hit(42,l.height-35) == Action::Distance &&
                                l.hit(l.width-122,l.height-35) == Action::Previous &&
                                l.hit(l.width-26,l.height-35) == Action::Next &&
                                l.hit(l.width/2,l.height/2) == Action::Idle, "control placement");
                        auto rendered = draw(s,l);
                        inspect(s,l,rendered);
                        if (step == 0) checkVacated(s,l);
                        if (step == 0 && ((!measure && l.width == normal.width) ||
                                          (measure && l.width == minWidth)))
                            sample(rendered, std::string(argv[1])+"/sample-"+std::string(s.example().name)+
                                   "-"+std::string(names[int(s.style)])+(measure ? "-small" : "")+".png");
                        ++checks;
                    }
                    s.apply(Action::Next);
                    s.apply(Action::Previous);
                    s.apply(Action::Idle);
                    require(original.pixels == draw(s,normal).pixels, "redraw differs");
                }
                s.apply(Action::Distance);
            }
            s.apply(Action::Next);
        }
        s.apply(Action::Switch);
    }
    require(!s.scene && !s.step && !s.distance, "replay wrap");
    std::cout << checks << " offscreen position and visibility checks passed, including resize and replay\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
