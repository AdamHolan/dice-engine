#include "visit.hpp"
#include <cmath>

namespace village {
using namespace road;
using namespace lab;
namespace {
using P=Part;
using D=Detail;

Cell footprint(P part,Color bg) {
    constexpr char32_t marks[]=U" #|w+.=FBTo^";
    return {marks[int(part)],part==P::Door ? gold : part==P::Covered ? 0x575569 :
            part==P::Boards ? 0x876c57 : part==P::Rug ? 0xcc7053 : 0xe3c596,bg};
}

// The village beyond the cutaway is a fixed orientation sketch. It has no
// weather, reflections, windows, moving foliage or individual plants.
Cell recall(const Map& m,Point p,Style mode,Color bg) {
    auto sketch=remembered(m,p);
    constexpr Color washes[]={0x131825,0x272538,0x584046,0x20334e,0x413643};
    Color c=washes[int(sketch)];
    if (mode==Style::Hybrid) {
        int grain=(p.x*11+p.y*19+p.x*p.y)%15;
        Color base=tint(c,0x060d20,grain);
        if (sketch==Memory::Bridge) return {U'━',0x624b4a,base};
        if (sketch==Memory::Water && grain<2) return {U'~',0x34516a,base};
        return {U' ',base,base};
    }
    constexpr char32_t strokes[]=U" #=~.";
    char32_t ch=strokes[int(sketch)];
    if (mode==Style::Glyph && (p.x+p.y)%3!=0 && sketch!=Memory::Bridge) ch=U' ';
    return {ch,tint(c,0x697890,32),bg};
}

int glow(Point p,Point origin,int radius) {
    int x=p.x-origin.x,y=p.y-origin.y;
    return std::max(0,100-(x*x+y*y)*100/(radius*radius));
}

Cell room(const Drawing& d,Point p) {
    auto& v=d.visit;
    auto part=v.plan.at(p);
    if (d.mode==Style::Survey) return footprint(part,d.bg);
    int x=p.x,y=p.y;
    int flicker=int(6*std::sin(v.tick*.785398)+4*std::cos(v.tick*1.86532));
    int warm=glow(p,flue,12)*(86+flicker)/100;
    int spill=std::max(glow(p,{40,30},7),glow(p,{47,16},7)/2);
    int grain=((x+y*7)/5*19+y*13)%17;
    Color wood=tint(0x412932,0xbd754a,13+grain+(y%4)*5);
    Color fill=tint(tint(wood,0xf89b44,warm*2/3),0xe5b279,spill/2);
    Color ink=tint(0x826051,0xffcb77,warm);
    char32_t ch=grain<2 ? U'˙':U' ';
    switch(part) {
    case P::Wall: {
        bool edge=x==inn.x || x==inn.x+inn.span-1;
        ch=edge?U'║':U'═';
        if (edge && y==inn.north) ch=x==inn.x?U'╔':U'╗';
        if (edge && y==inn.south) ch=x==inn.x?U'╚':U'╝';
        ink=tint(0xac7253,0xffcc7c,warm);
        fill=0x321f2a;
        break;
    }
    case P::Pane: ch=U'┼'; ink=0x96b8d1; fill=0x393247; break;
    case P::Door: ch=U'▂'; ink=gold; break;
    case P::Rug: {
        bool hem=x==38 || x==42 || y==28 || y==18;
        ch=hem ? (y==18 || y==28 ? U'─':U'│') : x==40 && y%4==0 ? U'◇':U' ';
        fill=tint(0x822e36,0xe15b40,(warm+spill)/2);
        ink=hem ? 0xdb8756:0xffcb75;
        break;
    }
    case P::Hearth: {
        int dx=x-flue.x;
        bool stone=std::abs(dx)==2;
        constexpr char32_t flame[]=U"▃▅▲▆▄▂▲▄";
        ch=stone ? (dx<0?U'▌':U'▐') : flame[(v.tick/2+x*3)%8];
        ink=stone ? 0xca8351 : tint(0xffad35,0xffffa7,45+4*flicker);
        fill=stone ? 0x553439 : 0xb5351a;
        break;
    }
    case P::Bar: case P::Table: {
        bool left=v.plan.at({x-1,y})!=part,right=v.plan.at({x+1,y})!=part;
        ch=left?U'▛':right?U'▜':U'▀';
        fill=0x603125;
        ink=tint(0xc5814a,0xffce84,grain+warm/2);
        break;
    }
    case P::Stool: ch=U'●'; ink=0xedac66; break;
    case P::Boards:
        if (v.plan.at({x,y-2})==P::Bar || v.plan.at({x,y-2})==P::Table)
            fill=tint(fill,0x211831,55);
        break;
    default: break;
    }
    return {ch,ink,d.mode==Style::Glyph ? d.bg:fill};
}

// Project each strip of roof back to the strip directly beneath it.
// Every storey of the facade belongs to the same south wall.
Mark exterior(const Drawing& d,const House& h,Point p,Mark under) {
    auto& l=d.light;
    int i=p.x-h.x,edge=std::min(i,h.span-1-i),dx=std::abs(p.x-h.middle());
    int j=(p.y+h.rise-h.north)/2;
    int eave=(h.south-h.north)/2;
    bool roof=j<=eave;
    Point source{p.x,std::min(p.y+h.rise,h.south)};
    bool glyph=d.mode==Style::Glyph;
    bool tavern=&h==&inn;
    int grain=(i*37+j*17+i*j*7)%21;
    Color ink,fill;
    char32_t ch=U' ';
    D material=D::Brick;
    if (roof) {
        int bevel=std::max(0,3-j);
        if (edge<bevel) return under;
        Color clay=tavern?0xcb5234:h.x<inn.x?0x398586:0x64658f;
        fill=tint(0x351e32,clay,96-j*4+grain/2-i-(j%2)*9);
        ink=tint(clay,0xffcb87,23+grain);
        if (j==0 || j==eave) {
            ch=U'━';
            ink=tavern ? 0xffb766:0xb6c9bc;
            fill=tint(fill,0x251c2c,j==0 ? 20:60);
        } else if (edge==bevel && bevel>0) ch=i<h.span/2 ? U'◢':U'◣';
        else if (edge==0) ch=U'│';
        else if ((i+j*2)%5==0 || (!glyph && (i+j*2)%5==1)) {
            ch=U'⠤';
            ink=tint(fill,ink,glyph ? 54:42);
        }
        if (tavern && j>=eave-4 && j<eave) {
            int r=j-(eave-4);
            if (dx<=r) {
                fill=0x502835;
                ch=dx==r ? (r==0?U'▲':p.x<h.middle()?U'◢':U'◣') : U' ';
                ink=0xffb05d;
                if (!dx && r==2) { ch=U'✦'; ink=0xffed9b; material=D::Window; }
            }
        }
    } else {
        int row=(h.south-p.y)/2;
        auto part=d.visit.plan.at(source);
        fill=tint(0xa5745a,0xffdf9e,40-row*10+grain);
        ink=0x603441;
        if (dx<=1) {
            fill=dx==0 ? 0x2c1827:0x703831;
            ch=dx==0 ? (row==0 ? U'▂':U' ') : U'│';
            ink=0xffc769;
            if (row==h.rise/2-1) ch=dx==0 ? U'─':p.x<h.middle()?U'╭':U'╮';
            material=D::Door;
        } else if (part==P::Pane && row==1) {
            ch=U'┼';
            ink=0xffe792;
            fill=0xb85a26;
            material=D::Window;
        } else if (!edge || edge==6 || dx==3) {
            ch=U'┃';
            fill=0x562936;
            ink=glyph ? 0xcb9267:0x814534;
        } else if (!row) {
            ch=U'▬';
            fill=0x683937;
            ink=glyph?0xbc8060:0x97604b;
        } else if (dx==2 && row==1) {
            ch=U'♦'; ink=0xffe599; fill=0xaf592b; material=D::Window;
        } else if (row>1 && edge>1) {
            ch=(i%2)?U'╱':U'╲';
            if (glyph) ink=0xba845f;
        }
    }
    auto surface=[&](Color c) { return l.surface(c,material,Ground::Paving,p); };
    if (material==D::Door) {
        fill=tint(fill,0xbd4b23,dx ? l.night/3:0);
    } else if (material==D::Window) {
        fill=tint(fill,0xff832b,l.night/2);
    } else fill=surface(fill);
    if (material!=D::Window && material!=D::Door) ink=surface(ink);
    if (!roof && material==D::Brick && l.night) {
        int dist=std::min(std::abs(edge-4),std::abs(dx-2));
        fill=tint(fill,0xfa7631,std::max(0,3-dist)*l.night/8);
    }
    if (roof && ch==U'━' && tavern) ink=tint(ink,0xff9764,l.night/2);
    if (roof && (ch==U'◢' || ch==U'◣') && edge<3)
        fill=under.cell.glyph==U'▀' ? tint(under.cell.fg,under.cell.bg,50):under.cell.bg;
    Cell result{ch,ink,glyph?d.bg:fill};
    return {l.air(result,{fill,material,source},p,d.visit.tick,glyph),source};
}
} // namespace

Drawing::Drawing(const Visit& v,Style style) : visit(v),mode(style),light(v.sky),
    scene(mode==Style::Survey || v.plan.indoors ? Scene{} : project(v.map,v.tick,v.shadows,v.sky)),
    bg(backgrounds[int(v.back)]) {}

Mark Drawing::at(Point p) const {
    auto& v=visit;
    if (v.plan.indoors) {
        if (inn.covers(p)) return {room(*this,p),p};
        return {recall(v.map,p,mode,bg),p};
    }
    if (mode==Style::Survey && lot(p)) return {footprint(v.plan.at(p),bg),p};
    auto cell=v.sample(scene,light,mode,p,bg);
    Point source=plot(v.map,scene,mode,p);
    if (mode==Style::Survey) return {cell,source};
    int stack=flue.y-inn.rise;
    if (p.y<=stack && p.x==flue.x) {
        if (p.y>=stack-4) {
            Color brick=light.surface(0x905446,D::Brick,Ground::Paving,p);
            return {{p.y==stack-4 ? U'▀':U'▐',tint(brick,0xffcda6,42),mode==Style::Glyph?bg:brick},flue};
        }
        if (p.y==stack-6 || (v.tick/8)%2==0) {
            Color under=cell.glyph==U'▀' ? tint(cell.fg,cell.bg,50):cell.bg;
            Color steam=tint(mode==Style::Glyph?paper:under,0xe2d8d9,p.y==0?31:54);
            return {{(v.tick/4+p.y)%4<2?U'⠜':U'⠣',steam,under},flue};
        }
    }
    for (auto& h:houses) {
        if (p.x>=h.x && p.x<h.x+h.span && p.y>=h.north-h.rise && p.y<=h.south)
            return exterior(*this,h,p,{cell,source});
    }
    if (mode==Style::Glyph && cell.glyph==U' ') {
        auto lane=[&](Point q) {
            if (!inside(q)) return false;
            auto g=v.map.at(q).ground;
            return g==Ground::Dirt || g==Ground::Paving;
        };
        if (lane(source) && (!lane({source.x,source.y-2}) || !lane({source.x,source.y+2})))
            cell={U'·',tint(0xb88451,0x8c83a3,light.night),bg};
        else if (v.map.at(source).ground==Ground::River && (p.x+p.y)%4==0)
            cell={U'~',tint(0x417884,0x706395,light.night),bg};
    }
    if (mode==Style::Hybrid) {
        int strength=0;
        for (auto& h:houses) {
            int halo=glow(p,{h.middle(),h.south},7);
            strength=std::max(halo,strength);
        }
        int warm=strength*(light.night+(light.dusk+light.dawn)/2)/155;
        cell.fg=tint(cell.fg,0xffad54,warm);
        cell.bg=tint(cell.bg,0xffad54,warm);
    }
    return {cell,source};
}
} // namespace village
