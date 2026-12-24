#include "plan.hpp"
#include <cmath>

namespace village {
using namespace road;
using P=Part;

const House* lot(Point p) {
    for (auto& h:houses) if (h.covers(p)) return &h;
    return nullptr;
}

std::string_view name(P part) {
    constexpr std::string_view names[]={"Street","Covered","Wall","Window","Door",
        "Floor","Runner","Hearth","Bar","Table","Stool","Chimney"};
    return names[int(part)];
}

Memory remembered(const Map& m,Point p) {
    if (lot(p)) return Memory::House;
    auto obj=m.object(p);
    if (obj && obj->kind==Kind::Bridge) return Memory::Bridge;
    auto g=m.at(p).ground;
    if (g==Ground::River) return Memory::Water;
    if (g==Ground::Dirt || g==Ground::Paving) return Memory::Lane;
    return Memory::Ground;
}

std::string_view name(Memory memory) {
    constexpr std::string_view names[]={"ground","building","bridge","water","lane"};
    return names[int(memory)];
}

Map street() {
    Map m;
    for (int x=0;x<width;++x) {
        int bank=42+int(std::round(2*std::sin((x-40)*.15)));
        int dx=std::abs(x-inn.middle());
        int turn=34+int(std::round(1.5*std::sin((x-40)*.19)));
        for (int y=0;y<height;++y) {
            Point p{x,y};
            auto g=Ground::Grass;
            if (std::abs(y-turn)<=2 || (dx<=3 && y>=inn.south)) g=Ground::Dirt;
            for (auto& h:houses) {
                if (h.covers(p) || (std::abs(x-h.middle())<=2 && y>=h.south && y<turn))
                    g=Ground::Paving;
            }
            if (y>=bank && y<bank+6) g=Ground::River;
            else if ((y==bank-1 || y==bank+6) && dx>4) g=Ground::Sand;
            if (g==Ground::Grass && (x*7+y*13+x*y)%17<3 && y>26 && y<42)
                g=x%3 ? Ground::Poppy : Ground::Daisy;
            m.at(p)={g,g==Ground::River?0:1};
        }
    }
    // The bridge also covers the dry approaches on each bank.
    m.place({Kind::Bridge,{36,40},9,10,1});
    constexpr Object trees[]={
            {Kind::Pine,{4,12},1,1,9},{Kind::Pine,{8,13},1,1,7},
            {Kind::Pine,{15,10},1,1,9},{Kind::Pine,{21,12},1,1,10},
            {Kind::Oak,{26,10},1,1,9},{Kind::Pine,{49,7},1,1,7},
            {Kind::Pine,{55,11},1,1,10},{Kind::Oak,{62,12},1,1,8},
            {Kind::Pine,{68,13},1,1,10},{Kind::Pine,{75,10},1,1,7},
            {Kind::Pine,{24,30},1,1,9},{Kind::Pine,{56,32},1,1,9},
            {Kind::Oak,{13,40},1,1,9},{Kind::Pine,{7,39},1,1,7},
            {Kind::Oak,{70,39},1,1,7},{Kind::Oak,{21,54},1,1,10},
            {Kind::Pine,{28,55},1,1,10},{Kind::Pine,{32,53},1,1,7},
            {Kind::Oak,{51,54},1,1,10},{Kind::Pine,{59,52},1,1,8},
            {Kind::Pine,{72,55},1,1,10}};
    for (auto tree:trees) m.place(tree);
    m.place({Kind::Fence,{21,38},12,1,2});
    m.place({Kind::Fence,{48,38},13,1,2});
    m.place({Kind::Sign,{46,39},1,1,4});
    for (auto& h:houses) {
        if (h.span<15 || h.span%2==0 || (h.north|h.south|h.rise)%2 ||
            h.north<h.rise || h.north+h.rise>=h.south)
            throw std::logic_error("Invalid village house");
        for (int y=h.north;y<h.south+2;++y) for (int x=h.x;x<h.x+h.span;++x) {
            Point p{x,y};
            if (lot(p)!=&h || m.object(p) || m.at(p).ground!=Ground::Paving)
                throw std::logic_error("Conflicting village footprints");
        }
    }
    return m;
}

Plan observe(Map& m,int step) {
    if (step<0 || step>last) throw std::out_of_range("Unknown visit");
    int distance=std::min(step,last-step);
    int across=std::max(0,distance-12);
    m.you={inn.middle()-across,inn.south+2*(threshold-distance+across)};
    Plan plan;
    plan.indoors=distance>threshold;
    for (auto& h:houses) {
        for (int y=h.north;y<=h.south;y+=2) for (int i=0;i<h.span;++i) {
            Point p{h.x+i,y};
            auto& part=plan.at(p);
            part=plan.indoors && &h==&inn ? P::Boards:P::Covered;
            if (!i || i==h.span-1 || y==h.north || y==h.south) part=P::Wall;
            if (y==h.south) {
                if (p.x==h.middle()) part=P::Door;
                if (i==3 || i==4 || i==h.span-4 || i==h.span-5) part=P::Pane;
            }
        }
    }
    // The synthetic outside observations have no furnishings, even on exit.
    if (plan.indoors) {
        auto put=[&](P part,int x,int y,int w) {
            for (int i=0;i<w;++i) {
                auto& cell=plan.at({x+i,y});
                if (cell!=P::Boards) throw std::logic_error("Invalid room furnishing");
                cell=part;
            }
        };
        put(P::Hearth,flue.x-2,flue.y,5);
        put(P::Bar,43,16,8);
        for (int y=18;y<=28;y+=2) put(P::Rug,38,y,5);
        for (int x:{30,46}) {
            put(P::Table,x,24,5);
            for (int y:{22,26}) for (int dx:{1,3}) put(P::Stool,x+dx,y,1);
        }
        for (int x:{44,47,49}) put(P::Stool,x,18,1);
    } else plan.at(flue)=P::Chimney;
    auto part=plan.at(m.you);
    if (!m.open(m.you) || !(part==P::Street || part==P::Door || part==P::Boards || part==P::Rug))
        throw std::logic_error("Blocked viewpoint");
    return plan;
}
} // namespace village
