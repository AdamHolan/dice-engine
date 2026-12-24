#include "visit.hpp"
#include <clocale>
#include <cwchar>
#include <iostream>
#include <stdexcept>

namespace {
using namespace lab;
using namespace road;
using namespace village;
constexpr Caps rgb{true,Depth::RGB}, plain{false,Depth::Mono};
constexpr Point door{40,30};
constexpr Point sizes[]={{42,18},{54,37},{68,37},{84,38}};
void check(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

bool contains(const Screen& s,std::string_view word) {
    std::string text;
    for (auto c:s.cells) text+=c.glyph<128 ? char(c.glyph):' ';
    return text.find(word)!=std::string::npos;
}

void observations() {
    Visit v;
    for (int n:{-1,last+1}) {
        try { v.seek(n); throw std::runtime_error("invalid visit accepted"); }
        catch (const std::out_of_range&) {}
    }
    Point previous=v.map.you;
    for (int n=0;n<=last;++n) {
        v.seek(n);
        auto p=v.map.you;
        check(v.map.course.empty() && v.map.open(p),"blocked observer or route in scene");
        if (n) check(std::abs(p.x-previous.x)+std::abs(p.y-previous.y)/2==1,"jump in walk");
        previous=p;
        bool interior=n>threshold && n<last-threshold;
        check(interior==v.plan.indoors,"cut at wrong step");
        check(v.plan.at(door)==Part::Door && v.plan.at({40,31})==Part::Door,"door shifted");
        check(v.plan.at(flue)==(interior ? Part::Hearth:Part::Chimney),"flue detached");
        if (n==threshold || n==last-threshold) check(p==door,"missed threshold");
        for (int y=0;y<height;y+=2) for (int x=0;x<width;++x) {
            Point q{x,y};
            auto part=v.plan.at(q);
            check(part==v.plan.at({x,y+1}),"split plan cell");
            check(bool(lot(q))==(part!=Part::Street),"wrong footprint");
            if (part>=Part::Boards && part<=Part::Stool)
                check(interior && inn.covers(q),"hidden room detail");
        }
    }
}

void frames() {
    int count=0;
    Visit v;
    for (int n=0;n<=last;++n) {
        v.seek(n);
        for (char style:{'1','3','4'}) {
            v.key(style,rgb);
            Drawing drawing(v,v.style);
            for (auto size:sizes) {
                int w=size.x,h=size.y;
                auto port=viewport(w,h,v.center);
                auto s=v.frame(rgb,w,h);
                auto p=v.map.you;
                check(port.shows(p) && s.at(port.col(p.x),port.row(p.y)).glyph=='@',"lost observer");
                if (h>=37) check(port.y0==0 && port.x0==(width-port.cols)/2,"unneeded scroll");
                for (auto button:s.buttons)
                    check(button.x>=0 && button.x+button.length<=w &&
                          s.hit(button.x,button.y)==button.key,"button clipped");
                for (int y=0;y<port.rows;++y) for (int x=0;x<port.cols;++x) {
                    Point q{x+port.x0,2*y+port.y0};
                    auto mark=drawing.at(q);
                    auto cell=s.at(x+port.left,y+port.top);
                    check(inside(mark.source) && (p==q || mark.cell==cell),"invalid source");
                    check(wcwidth(cell.glyph)==1,"unexpected glyph width");
                    if (style=='4') check(cell.glyph<128,"non-ASCII map");
                    if (style=='1' && !(p==q)) check(cell.bg==clear,"opaque Glyph");
                }
                ++count;
            }
        }
        auto survey=v.frame(rgb,54,37);
        v.key('3',rgb);
        auto fallback=v.frame(plain,54,37);
        check(contains(fallback,"ASCII fallback"),"fallback not labelled");
        for (int y=5;y<33;++y) for (int x=2;x<52;++x)
            check(fallback.at(x,y)==survey.at(x,y),"fallback differs from footprint map");
    }
    std::cout<<count<<" frames across all observations, styles and pane sizes\n";
}

void picking() {
    for (char k:{'1','3','4'}) {
        Visit v;
        v.key(k,rgb);
        auto pick=[&](Point p,Point expected,std::string_view label) {
            auto s=v.frame(rgb,68,37);
            auto port=viewport(68,37,v.center);
            v.click(port.col(p.x),port.row(p.y),s,rgb);
            check(v.focus && *v.focus==expected && contains(v.frame(rgb,68,37),label),"pick drift");
            v.key('4',rgb);
            check(v.frame(rgb,68,37).at(port.col(expected.x),port.row(expected.y)).glyph=='X',
                  "map did not retain footprint");
            v.key(k,rgb);
            v.key('c',rgb);
        };
        for (auto& h:houses) {
            Point base{h.middle(),h.south};
            pick({h.middle(),h.south-(k=='4'?0:2)},base,"Door");
            pick({h.x+3,h.south-(k=='4'?0:2)},{h.x+3,h.south},"Window");
        }
        pick(k=='4'?flue:Point{32,4},flue,"Chimney");
        pick({34,16},{34,k=='4'?16:22},"Covered");
        v.seek(fireside);
        pick(flue,flue,"Hearth");
        pick(door,door,"Door");
        pick({31,24},{31,24},"Table");
        pick({40,42},{40,42},"Remembered bridge");
        v.seek(last);
        pick({34,16},{34,k=='4'?16:22},"Covered");
        v.seek(threshold);
        auto before=viewport(42,18,v.center);
        v.key(']',rgb);
        auto after=viewport(42,18,v.center);
        check(before.row(30)==after.row(30) && before.col(40)==after.col(40),"camera jumped at door");
    }
}

void playback() {
    Visit v;
    for (int stop:{6,7,17,27,28,34}) {
        v.key(']',rgb);
        check(v.step==stop && !v.playing,"missed viewpoint");
    }
    v.key('[',rgb);
    check(v.step==28,"rewind missed door");
    v.key('h',rgb);
    auto first=v.frame(rgb,54,37);
    v.key('g',rgb);
    int ticks=0;
    while (v.playing && ++ticks<200) v.advance();
    check(v.step==last && !v.playing && ticks==135,"incomplete visit");
    v.key('g',rgb);
    check(v.playing && v.step==0,"replay did not start");
    v.key('>',rgb);
    check(!v.playing && v.focus,"inspection failed to hold");
    v.key('h',rgb);
    v.tick=0;
    check(v.frame(rgb,54,37).cells==first.cells,"replay mismatch");
    for (char k:{'1','3','4'}) {
        v.key(k,rgb);
        v.seek(fireside);
        auto a=v.frame(rgb,68,37);
        v.sky={128,Weather::Rain,Season::Winter,true};
        check(v.frame(rgb,68,37).cells==a.cells,"outdoor weather reached the inn");
        v.advance();
        v.advance();
        auto b=v.frame(rgb,68,37);
        auto port=viewport(68,37,v.center);
        int changed=0;
        for (int y=0;y<height;y+=2) for (int x=port.x0;x<port.x0+port.cols;++x) {
            if (a.at(port.col(x),port.row(y))==b.at(port.col(x),port.row(y))) continue;
            check(inn.covers({x,y}),"animated memory");
            ++changed;
        }
        check((changed>0)==(k!='4'),"unexpected hearth motion");
        v.tick=0;
        v.sky={};
    }
    std::cout<<"Door, chimney, interior, memory, replay and inspection passed\n";
}
} // namespace

int main() try {
    std::setlocale(LC_CTYPE,"C.UTF-8");
    observations();
    frames();
    picking();
    playback();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
