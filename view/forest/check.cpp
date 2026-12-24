#include "walk.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace forest;
using namespace road;
using namespace lab;
constexpr Caps rgb{true,Depth::RGB};
constexpr Caps mono{false,Depth::Mono};
void check(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

bool contains(const Screen& s,std::string_view label) {
    std::string text;
    for (auto c:s.cells) text+=c.glyph<128 ? char(c.glyph):' ';
    return text.find(label)!=std::string::npos;
}

void observations() {
    for (int i:{-1,last+1}) {
        try { observe(i); throw std::runtime_error("bad observation accepted"); }
        catch (const std::out_of_range&) {}
    }
    std::array<bool,width*height> seen{};
    int discoveries=0;
    for (int i=0;i<=last;++i) {
        auto obs=observe(i);
        auto& m=obs.visible;
        check(m.course.empty() && obs.at(m.you).sight==Sight::Current && m.open(m.you),
              "invalid observer or complete route in presentation");
        for (auto& o:m.objects)
            for (int x=0;x<o.w;++x) for (int y=0;y<o.d;++y)
                check(obs.at({o.origin.x+x,o.origin.y+y}).sight==Sight::Current,"hidden footprint");
        for (Point p:obs.fireflies) check(obs.at(p).sight==Sight::Current,"hidden light");
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            Point p{x,y};
            auto k=obs.at(p);
            check(k.sight==obs.at({x,y^1}).sight,"mixed cell visibility");
            if (k.sight==Sight::Current) {
                if (!seen[offset(p)] && i) ++discoveries;
                seen[offset(p)]=true;
            } else {
                check((k.sight==Sight::Remembered)==seen[offset(p)],"history leak or lost memory");
                check(!m.object(p) && m.at(p).ground==Ground::Grass && m.at(p).level==0,
                      "hidden material reached projection");
            }
            check((k.sight==Sight::Remembered)==(k.sketch!=Sketch::Blank),"invalid sketch");
        }
    }
    check(discoveries>1000,"too little terrain revealed");
    std::cout<<"41 observations validated, "<<discoveries<<" additional parcels revealed\n";
}

void frames() {
    Walk walk;
    int count=0,remembered=0;
    for (int i=0;i<=last;++i) {
        walk.seek(i);
        for (char mode:{'1','3','4'}) {
            walk.key(mode,rgb);
            for (auto size:{Point{42,18},Point{54,37},Point{68,37},Point{84,38}}) {
                int w=size.x,h=size.y;
                auto port=viewport(w,h,walk.center);
                auto now=walk.frame(rgb,w,h);
                check(now.at(port.col(walk.map.you.x),port.row(walk.map.you.y)).glyph=='@',
                      "observer missing");
                for (auto b:now.buttons)
                    check(b.x>=0 && b.x+b.length<=w && now.hit(b.x,b.y)==b.key,"toolbar overrun");
                Walk other=walk;
                other.tick=27;
                other.sky={0,Weather(i%6),Season(i%4),true};
                auto later=other.frame(rgb,w,h);
                walk.key('m',rgb);
                auto hidden=walk.frame(rgb,w,h);
                walk.key('m',rgb);
                for (int y=0;y<port.rows;++y) for (int x=0;x<port.cols;++x) {
                    int col=port.left+x,row=port.top+y;
                    Point p{port.x0+x,port.y0+2*y};
                    auto status=inside(p)?walk.known[offset(p)].sight:Sight::Unknown;
                    auto c=now.at(col,row);
                    if (mode=='4') check(c.glyph<128,"non-ASCII map");
                    if (status==Sight::Current) {
                        check(c==hidden.at(col,row),"memory changed current perception");
                        continue;
                    }
                    check(c==later.at(col,row),"weather or motion leaked out of view");
                    Cell blank{U' ',white,clear};
                    check(hidden.at(col,row)==blank,"hidden memory leaked");
                    if (status==Sight::Unknown) check(c==blank,"unknown ground painted");
                    else if (!(c==blank)) ++remembered;
                }
                ++count;
            }
        }
    }
    check(remembered>0,"no memory rendered");
    std::cout<<count<<" forest frames checked across styles and split widths\n";
}

void picking() {
    Walk walk;
    walk.seek(last);
    auto port=viewport(84,37,walk.center);
    for (char mode:{'1','3','4'}) {
        walk.key(mode,rgb);
        auto scene=walk.frame(rgb,84,37);
        auto inspect=[&](Point p,std::string_view label) {
            check(port.shows(p),"test point out of frame");
            walk.click(port.col(p.x),port.row(p.y),scene,rgb);
            check(contains(walk.frame(rgb,84,37),label),"wrong inspection disclosure");
            walk.key('c',rgb);
        };
        inspect({35,29},"Remembered   /   Crossing");
        inspect({10,2},"Unexplored");
        walk.key('m',rgb);
        inspect({35,29},"Unexplored");
        walk.key('m',rgb);
        inspect({65,17},"In view   /   River");
    }
    walk.seek(18);
    walk.key('3',rgb);
    walk.key('g',rgb);
    auto start=walk.frame(rgb,68,37);
    auto mid=viewport(68,37,walk.center);
    walk.click(mid.col(35),mid.row(29),start,rgb);
    check(!walk.playing && contains(walk.frame(rgb,68,37),"Bridge on River"),"crossing inspection");
    walk.key('c',rgb);
    start=walk.frame(rgb,68,37);
    walk.key('2',rgb);
    walk.key('w',rgb);
    walk.key('p',rgb);
    check(walk.frame(rgb,68,37).cells==start.cells,"unfiltered diagnostic enabled");
    for (int i=0;i<90;++i) { walk.key('<',rgb); walk.key('^',rgb); }
    auto unknown=walk.frame(mono,42,18);
    check(contains(unknown,"Unexplored"),"panning revealed hidden details");
    for (auto c:unknown.cells) check(c.glyph<128,"fallback escaped ASCII");
    walk.key('c',rgb);
    check(walk.frame(rgb,68,37).cells==start.cells,"pan revealed new ground");
}

void playback() {
    Walk walk;
    auto start=walk.frame(rgb,54,37);
    walk.key(']',rgb);
    check(walk.step==5,"skip");
    walk.key('[',rgb);
    check(start.cells==walk.frame(rgb,54,37).cells,"rewind remembered future");
    walk.key('g',rgb);
    for (int i=0;i<last*4;++i) walk.advance();
    check(walk.step==last && !walk.playing,"walk did not finish");
    auto finish=walk.frame(rgb,54,37);
    walk.key('g',rgb);
    check(walk.step==0 && walk.playing,"replay did not restart");
    for (int i=0;i<last*4+period-last*4%period;++i) walk.advance();
    check(finish.cells==walk.frame(rgb,54,37).cells,"non-repeatable walk");
    walk.key('h',rgb);
    walk.key('3',rgb);
    auto first=walk.frame(rgb,68,37);
    bool flicker=false;
    for (int t=0;t<period;++t) {
        Walk unlit=walk;
        unlit.fireflies.clear();
        flicker|=unlit.frame(rgb,68,37).cells!=walk.frame(rgb,68,37).cells;
        walk.advance();
    }
    check(flicker && first.cells==walk.frame(rgb,68,37).cells,"firefly loop");
    walk.key('r',rgb);
    auto noon=walk.frame(rgb,68,37);
    walk.fireflies.clear();
    check(walk.frame(rgb,68,37).cells==noon.cells,"fireflies visible at noon");
}
}

int main() try {
    observations();
    frames();
    picking();
    playback();
    std::cout<<"Picking, fallback, replay and light checks passed\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
