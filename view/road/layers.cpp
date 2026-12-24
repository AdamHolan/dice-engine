#include "layers.hpp"
#include <algorithm>
#include <cmath>

namespace road {
namespace {
using lab::Cell;
using D=Detail;
Point below(Point p) { return {p.x,p.y+1}; }
int rank(Point p) { return (p.x*37+p.y*17+p.x*p.y*3)%101; }

// Each projected sample spans two columns and two of the four Braille rows.
unsigned wire(unsigned sides,bool lower) {
    unsigned left=lower?68:3, right=lower?160:24, top=lower?36:9, bottom=lower?192:18;
    return (sides&West?left:0) | (sides&East?right:0) |
           (sides&North?top:0) | (sides&South?bottom:0);
}

Color shadeEdge(const Pixel& pixel, const Layers& layer) {
    if (!layer.sides) return pixel.color;
    // Keep narrow beams and already dark silhouettes from turning to black.
    bool lit=(layer.sides&(North|West)) && !(layer.sides&(East|South));
    int amount=0;
    Color ink=lit ? 0xffedb9 : 0x100f20;
    switch (layer.boundary) {
    case Boundary::Field: amount=13; break;
    case Boundary::Step: amount=20; break;
    case Boundary::Road: amount=lit?28:36; break;
    case Boundary::Bank: amount=lit?33:40; ink=lit?0x7ef5dd:0x0b1c3f; break;
    case Boundary::Canopy: amount=lit?25:30; ink=lit?0xd3ec77:0x071527; break;
    case Boundary::Structure:
        amount=lit?29:37;
        if (pixel.detail==D::Flag || pixel.detail==D::Beam || pixel.detail==D::Marker)
            amount=12;
        break;
    case Boundary::None: break;
    }
    return tint(pixel.color,ink,amount);
}

bool sameTree(const Pixel& a,const Pixel& b) {
    return a.detail==D::Crown && b.detail==D::Crown && a.source==b.source;
}
} // namespace

lab::Cell isolate(const Scene& scene,Point p,Pass pass,Color bg) {
    auto& top=scene.layer(p);
    auto& bottom=scene.layer(below(p));
    if (pass==Pass::Edges) {
        unsigned mask=wire(top.sides,false)|wire(bottom.sides,true);
        if (!mask) return {U' ',lab::white,bg};
        constexpr Color inks[]={0,0xb1aa72,0xd79ee6,0xffc775,0x68d9ed,0xf2e7cf,0x82d89a};
        return {char32_t(0x2800+mask),inks[int(std::max(top.boundary,bottom.boundary))],bg};
    }
    if (pass==Pass::Ground) return {U'▀',top.ground,bottom.ground};
    if (pass==Pass::Shadows) {
        auto mask=[](unsigned shade) { return tint(0x101827,0xb4d5ff,shade*2); };
        return {U'▀',mask(top.shade),mask(bottom.shade)};
    }
    // An isolated solid cannot use the terminal's background as foreground ink.
    const auto& a=scene.at(p);
    const auto& b=scene.at(below(p));
    if (!a.raised() && !b.raised()) return {U' ',lab::white,bg};
    if (!a.raised()) return {U'▄',b.color,bg};
    return {U'▀',a.color,b.raised()?b.color:bg};
}

lab::Cell mosaic(const Scene& scene,Point p,int strength) {
    auto& a=scene.at(p);
    auto& b=scene.at(below(p));
    if (!strength) return {U'▀',a.color,b.color};
    auto& upper=scene.layer(p);
    auto& lower=scene.layer(below(p));
    Color top=shadeEdge(a,upper), bottom=shadeEdge(b,lower);
    unsigned mask=wire(upper.sides,false)|wire(lower.sides,true);
    if (strength==2 && mask && mask!=255) {
        // Choose the encoding by material. A luminance cutoff would make
        // the outline flicker whenever a bright ripple crossed a bank.
        auto kind=std::max(upper.boundary,lower.boundary);
        bool sharedFill=a.raised()==b.raised() && a.detail!=D::Bloom && b.detail!=D::Bloom &&
                        a.detail!=D::Window && b.detail!=D::Window;
        if (sharedFill) {
            constexpr Color inks[]={0,0x624a2a,0x53384e,0x6c402c,0xb1ede3,0x27212b,0x0b2a26};
            Color fill=tint(top,bottom,50);
            Color ink=tint(inks[int(kind)],fill,kind==Boundary::Bank ? 30 : 15);
            return {char32_t(0x2800+mask),ink,fill};
        }
        top=tint(top,0x121222,upper.sides?15:0);
        bottom=tint(bottom,0x121222,lower.sides?15:0);
    }
    return {U'▀',top,bottom};
}

lab::Cell foliage(const Scene& scene,Point p,const Pixel& mark,Cell cell) {
    // Use the visible sample for an uncovered half and the actual previous
    // surface where a branch was painted. The gaps can reveal another tree.
    auto& a=scene.at(p);
    auto& b=scene.at(below(p));
    auto exposed=[&](const Pixel& sample) {
        bool covered=(sample.detail==D::Crown || sample.detail==D::Trunk || sample.detail==D::Branch) &&
                     sample.source==mark.source;
        return covered ? sample.behind : sample.color;
    };
    Color under=tint(exposed(a),exposed(b),50);
    if (mark.detail==D::Trunk || mark.detail==D::Branch) {
        cell.bg=under;
        cell.fg=mark.color;
        return cell;
    }
    // Only build up deeper foliage inside a crown. Exterior cells expose
    // the wall, crop, river or nearer shadow right up to the glyph.
    bool interior=true;
    for (int dx:{-1,1}) {
        Point side{p.x+dx,p.y};
        if (!inside(side) || !(sameTree(scene.at(side),mark) ||
            sameTree(scene.at(below(side)),mark))) interior=false;
    }
    Color shade=tint(mark.color,0x062331,55);
    cell.bg=interior ? tint(under,shade,77) : under;
    cell.fg=interior ? tint(mark.color,0x9adb62,22) : tint(mark.color,0x06251e,20);
    return cell;
}

lab::Cell flowers(const Scene& scene,Point p,const Pixel& mark,Cell cell,bool hybrid) {
    // Let a few blossoms lead each cluster. Rank in world space so wind,
    // shadows and camera movement never promote a dot to a full flower.
    if (hybrid) {
        auto src=mark.source;
        for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
            Point q{src.x+dx,src.y+dy};
            if (inside(q) && scene.at(q).detail==D::Bloom && rank(q)<rank(src))
                cell.glyph=U'·';
        }
        auto ground=[](const Pixel& sample) {
            return sample.detail==D::Bloom ? sample.behind : sample.color;
        };
        cell.bg=tint(ground(scene.at(p)),ground(scene.at(below(p))),50);
    }
    // Reflected green light softens the petals. Lift sunlit poppies
    // towards peach so their red stays legible against bright grass.
    int green=(mark.behind>>8)&255;
    Color petal=tint(mark.color,0xffeed1,std::clamp((green-65)/2,0,46));
    cell.fg=tint(petal,mark.behind,cell.glyph==U'·' ? 24 : 9);
    if (!hybrid) cell.fg=tint(cell.fg,cell.bg==lab::clear ? lab::paper : cell.bg,
                              cell.glyph==U'·' ? 34 : 16);
    return cell;
}

lab::Cell simplify(const Map& map,const Scene& scene,Point p,const Pixel& mark,
                   Cell cell,int density,bool oldFlowers) {
    if (cell.glyph==U' ') return cell;
    bool detail=mark.detail==D::Soil || mark.detail==D::Grass;
    auto ground=map.at(mark.source).ground;
    // Keep silhouettes, banks, flowers and crossing points legible. Fade
    // decorative texture consistently in map space, even when scrolling.
    int weight=rank(p);
    int fade=0;
    bool thin=false;
    if (detail && ground==Ground::River) {
        fade=32;
        thin=density==0 || (density==1 && weight>61);
    } else if (detail && ground==Ground::Sand) fade=26;
    else if (detail || (mark.detail==D::Brick && cell.glyph==U'·')) {
        bool near=std::abs(map.you.x-p.x)<=2 && std::abs(map.you.y-p.y)<=2;
        for (int j=-1;j<=2 && !near;++j) for (int i=-1;i<=1;++i) {
            Point q{p.x+i,p.y+j};
            if (inside(q) && (scene.layer(q).sides || scene.at(q).raised())) near=true;
        }
        constexpr int limits[]={12,42,100};
        thin=weight>=limits[density] || (near && density<2);
        fade=near ? 68 : 46;
    } else if (mark.detail==D::Bloom) {
        // Every flower still has a mark. Reserve full blossoms for accents.
        if (weight>=12+43*density) cell.glyph=U'·';
        if (!oldFlowers) return flowers(scene,p,mark,cell,false);
        fade=19;
    } else if (mark.detail==D::Crown) fade=10;
    else if (mark.detail==D::Board || mark.detail==D::Rail) fade=8;
    if (thin) return {U' ',lab::white,cell.bg};
    if (fade) {
        Color base=cell.bg==lab::clear ? lab::paper : cell.bg;
        cell.fg=tint(cell.fg,base,fade+(1-density)*8);
    }
    return cell;
}
} // namespace road
