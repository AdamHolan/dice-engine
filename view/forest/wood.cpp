#include "wood.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace forest {
namespace {
using namespace road;

int grain(int x,int y) {
    unsigned n=unsigned(x)*0x85ebca6bu+unsigned(y)*0x9e3779b9u;
    n=(n^(n>>16))*0x7feb352du;
    return int((n^(n>>15))%100);
}

// The survey runs south to north, with a level crossing in the middle.
int trail(int y) {
    constexpr Point knots[]={{60,0},{60,6},{54,10},{47,14},{46,19},{38,23},
                             {35,26},{35,34},{32,37},{26,40},{22,45},{24,50},{18,55}};
    for (size_t i=1;i<std::size(knots);++i) {
        auto a=knots[i-1],b=knots[i];
        if (y<=b.y) return a.x+int(std::round(double((b.x-a.x)*(y-a.y))/(b.y-a.y)));
    }
    throw std::out_of_range("outside trail");
}

bool water(Point p) {
    int bank=29;
    if (p.x<29) bank+=int(std::round(3*std::sin((p.x-29)*.22)));
    if (p.x>41) bank+=int(std::round(4*std::sin((p.x-41)*.21)));
    double u=(p.x-65)/9.,v=(p.y-17)/5.;
    return std::abs(p.y-bank)<=2 || u*u+v*v<1+.12*std::cos(p.x*.9);
}

Map survey() {
    Map m;
    for (int y=height-1;y>=0;--y) {
        m.course.push_back({trail(y),y});
        for (int x=0;x<width;++x) {
            int distance=std::abs(x-trail(y));
            int seed=grain(x,y);
            Ground g=distance>7 ? Ground::LongGrass:Ground::Grass;
            if (water({x,y})) g=Ground::River;
            else if (distance<=2) g=distance==1 ? Ground::Rut : Ground::Dirt;
            else if (water({x,y-1}) || water({x,y+1})) g=Ground::Sand;
            else if (distance<10 && seed<10) g=seed<7 ? Ground::Daisy : Ground::Poppy;
            m.at({x,y})={g,g==Ground::River?0:1+std::abs(y-29)/10};
        }
    }
    m.place({Kind::Bridge,{32,26},7,7,1});
    m.place({Kind::Sign,{29,36},1,1,4});
    // A broken ring of standing stones by the upper pool.
    for (Point p: {Point{52,4},{49,6},{48,10},{46,12},{65,8},{69,9},{72,13},
                   {30,32},{40,26},{18,40},{36,45},{39,19},{24,33},{42,37}})
        m.place({Kind::Boulder,p,1,1,2+grain(p.x,p.y)%3});
    for (int y=5;y<height;y+=5) for (int x=2;x<width-3;x+=5) {
        int n=grain(x,y);
        Point p{x+n%4,y-grain(y,x)%4};
        int margin=std::abs(p.x-trail(p.y));
        if (margin<6 || (margin<10 && n<42) || m.object(p) ||
            (p.x>43 && p.y<14 && p.x<72) || water(p) || m.at(p).ground==Ground::Sand) continue;
        bool oak=n%5==0;
        m.place({oak?Kind::Oak:Kind::Pine,p,1,1,5+n%6});
    }
    m.place({Kind::Oak,{52,9},1,1,9});
    m.you=m.course.front();
    m.validate();
    return m;
}

// These are authored views along a presentation track. Their outlines depend
// only on the observation number and coordinates, never on undisclosed objects.
// Pair adjacent parcels so both halves of a terminal cell have the same status.
bool inView(Point p,Point eye) {
    int y=p.y&~1;
    // The bridge is observed a transverse strip at a time.
    if (p.x>=32 && p.x<=38 && y>=26 && y<=32) p.x=35;
    double dx=p.x-eye.x,dy=y+.5-eye.y;
    double spread=1+.12*std::cos(eye.y*.23);
    double u=(dx+dy*.33)/(23*spread),v=(dy+3)/18.;
    double rim=.10*std::sin(p.x*.5+y*.14)+.08*std::sin(y*.57-p.x*.13);
    // The last overlook opens out onto the pool.
    if (eye.y<16) {
        double a=(p.x-63)/13.,b=(y-15)/10.;
        if (a*a+b*b<(16-eye.y)/7.) return true;
    }
    return u*u+v*v<1+rim;
}

Sketch remember(const Map& m,Point p) {
    if (auto o=m.object(p); o && o->kind==Kind::Bridge) return Sketch::Crossing;
    switch (m.at(p).ground) {
    case Ground::River: return Sketch::Water;
    case Ground::Sand: return Sketch::Bank;
    case Ground::Dirt: case Ground::Rut: return Sketch::Trail;
    case Ground::LongGrass: return Sketch::Wood;
    default: return Sketch::Glade;
    }
}
} // namespace

Observation observe(int step) {
    if (step<0 || step>last) throw std::out_of_range("outside forest replay");
    static const Map fixture=survey();
    Observation result;
    auto& current=result.visible;
    // Rebuild the prefix for exact rewind. Older samples retain only broad
    // terrain. The projection receives no course, hidden tile or hidden object.
    for (int i=0;i<=step;++i) {
        int row=47-i;
        current.you={trail(row),row};
        for (int y=0;y<height;y+=2) for (int x=0;x<width;++x) {
            if (!inView({x,y},current.you)) continue;
            for (Point p: {Point{x,y},Point{x,y+1}}) {
                auto& k=result.known[offset(p)];
                if (i<step) k={Sight::Remembered,remember(fixture,p)};
                else {
                    k={Sight::Current,Sketch::Blank};
                    auto& t=fixture.at(p);
                    current.at(p)={t.ground,t.level};
                }
            }
        }
    }
    for (auto object:fixture.objects) {
        if (object.kind!=Kind::Bridge) {
            if (result.at(object.origin).sight==Sight::Current) current.place(object);
            continue;
        }
        int end=object.origin.y+object.d;
        for (int y=object.origin.y;y<end;) {
            if (result.at({object.origin.x,y}).sight!=Sight::Current) { ++y; continue; }
            int first=y++;
            while (y<end && result.at({object.origin.x,y}).sight==Sight::Current) ++y;
            object.origin.y=first;
            object.d=y-first;
            current.place(object);
        }
    }
    for (Point p:{Point{16,47},{18,46},{20,43},{25,43},{27,44},{30,42},{34,40},{26,36},{28,34},{33,37},{25,38},
                 {40,34},{42,33},{44,35},{42,25},{46,24},{49,23},{37,20},
                 {39,17},{50,18},{53,17},{55,15},{55,10},{49,8},{62,10},{65,11}}) {
        auto g=current.at(p).ground;
        if (result.at(p).sight==Sight::Current && !current.object(p) &&
            (g==Ground::Grass || g==Ground::LongGrass)) result.fireflies.push_back(p);
    }
    return result;
}
} // namespace forest
