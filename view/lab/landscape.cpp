#include "study.hpp"
#include <array>
#include <cmath>

namespace lab {
Projection::Projection(const Study& s, int w, int h) : cols(w), rows(h) {
    // At the normal setting one cell is twice as tall as it is wide.
    dx = std::max(48.0/w, 22.0/h) * (s.zoom ? .68 : 1);
    dy = dx * (s.square ? 1 : 2);
}

namespace {
enum Material { Grass, Sand, Water, Foam, Bark, Pine, Plank, Rail, Stone, Moss };
struct Pixel {
    Color color;
    Material kind;
};
struct Swatch {
    Color land, sand, deep, stream, crest, wood, needles, tips, rock;
};

constexpr Swatch palettes[] = {
    {0x264344,0x91846a,0x142346,0x237080,0x8ad4c6,0x985a39,0x060f20,0x5ab28d,0x626179},
    {0x25264c,0x6a668a,0x151737,0x394583,0xabb8fd,0x634257,0x080921,0x65649a,0x494472},
    {0x658748,0xd9c47f,0x154865,0x29a49f,0xb5f5d8,0xb6683a,0x0d4138,0x8abc57,0x979985},
    {0x345860,0xae9369,0x195174,0x195174,0x85c7ce,0xa66c40,0x15313a,0x539478,0x676779}
};

double unit(double t) { return std::clamp(t,0.,1.); }
double sq(double v) { return v*v; }
Color mix(Color a, Color b, double strength) {
    int t = int(256*unit(strength));
    auto channel = [&](int shift) {
        return ((((a>>shift)&255)*(256-t) + ((b>>shift)&255)*t)>>8)<<shift;
    };
    return channel(16) | channel(8) | channel(0);
}
double grain(double x, double y) {
    uint32_t n = uint32_t(int(std::floor(x)))*0x28a35f1du ^ uint32_t(int(std::floor(y)))*0x981f351bu;
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    return double(n&255)/255.;
}

// A fixed, entirely visible miniature. All modes sample this same geometry.
struct Tree { double x, base, h; };
constexpr Tree grove[] = {
    {-21,-11,11}, {-13,-14,8}, {-18,-6,14}, {-9,-8,9}, {-23,-3,8},
    {17,-9,12}, {21,-5,10}, {-20,13,9}, {-17,20,13}, {-23,23,12},
    {11,14,8}, {19,14,13}, {14,21,12}, {6,24,9}, {23,26,16}
};
struct Rock { double x,y,r; };
constexpr Rock stones[] = {
    {-7,-10,1.5},{-5,-12,.8},{12,-9,1.8},{13,-6,1.1},{-11,6,1.6},
    {-14,7,.9},{-10,12,1.3},{4,8,1.6},{5,10,.8},{-1,17,1.3},{2,18,.7}
};

struct Bend {
    const Swatch& p;
    bool flat;
    double phase, flicker;

    explicit Bend(const Study& s)
        : p(palettes[int(s.light)]), flat(s.light == Light::Flat),
          phase(s.tick*6.283185307179586/period),
          flicker(.97+.025*std::sin(phase*7)+.018*std::cos(phase*11)) {}

    Pixel surface(double x, double y) const {
        // Cedar tiers are tested front to back. Trunks anchor their raised silhouettes.
        for (auto it = std::rbegin(grove); it != std::rend(grove); ++it) {
            double u = (x-it->x)/it->h, v = 1+(y-it->base)/it->h;
            if (v < 0 || v > 1 || std::abs(u) > .36) continue;
            for (int j = 0; j < 3; ++j) {
                double t = v-j*.205;
                if (t < 0 || t > .375+j*.043 || std::abs(u) > t*(.54+.075*j)) continue;
                if (t > .32+j*.04+std::abs(u)*.23) continue;
                double light = flat ? .35 : .09+.37*(u<0)+.11*grain(x*2,y*2)-t*.42;
                return {mix(p.needles,p.tips,light),Pine};
            }
            if (std::abs(u)<.04 && v>.6) return {mix(p.wood,0,.52),Bark};
        }
        if (std::abs(x) < 10 && std::abs(y) < 2.55) {
            if (std::abs(y) > 1.97) return {mix(p.wood,0,.52),Rail};
            double seam = (x+10)/1.34;
            double shade = flat ? .5 : grain(std::floor(seam),0);
            return {seam-std::floor(seam) < .16 ? mix(p.wood,0,.55)
                    : mix(p.wood,0xffce86,.4*shade), Plank};
        }
        for (auto r : stones) {
            double u = (x-r.x)/r.r, v = (y-r.y)/r.r;
            if (sq(u)+sq(v*1.1) < 1)
                return {mix(p.rock,0x161928,flat ? .1 : .35+.38*(u+v)),Stone};
        }
        double center = -5.2*std::sin(y*.14)-.9*std::sin(y*.41);
        double across = x-center;
        double edge = 7.7+.94*std::sin(.6*y)+.45*std::sin(y*1.4)-std::abs(across);
        double n = grain(x*.91,y*1.24);
        if (edge > 0) {
            double wave = std::sin(y*2.6+.58*std::sin(x*1.5)-phase*3);
            if (edge < .52 || (wave > .81 && std::cos(x*.88-y*.39+phase*2) > .60))
                return {mix(p.stream,p.crest,edge < .52 ? .66 : .82),Foam};
            double depth = flat ? .5 : .2+.7*unit(1-edge/6)+.08*n;
            return {mix(p.deep,p.stream,depth),Water};
        }
        if (edge > -1.3-.56*n) return {mix(p.sand,p.land,flat ? 0 : n*.38),Sand};
        if (n > .87) return {mix(p.land,p.tips,.78),Moss};
        double shade = flat ? 0 : .19*std::sin(x*.41+y*.32)+.22*n;
        return {mix(p.land,p.needles,.12+shade),Grass};
    }

    Pixel sample(double x, double y) const {
        auto v = surface(x,y);
        if (flat) return v;
        // Fixed lantern at the near bank. Only its light and the ripples change.
        double d = sq(x+8)+sq(y+2);
        double glow = d < 160 ? sq(1-d/160)*flicker : 0;
        auto lit = mix(v.color,0xfc722f,glow*.48);
        v.color = mix(lit,0xffed89,unit(1-d/32)*.78*flicker);
        double falloff = unit((sq(x/25)+sq(y/24)-.42)*.59);
        v.color = mix(v.color,0x080e21,falloff*.68);
        return v;
    }
};

int brightness(Color c) { return 2*(c>>16)+4*((c>>8)&255)+(c&255); }

using Samples = std::array<Pixel,8>;
Color average(const Samples& samples, unsigned mask) {
    int r=0, g=0, b=0, count=0;
    for (int i=0; i<8; ++i) if (mask & (1u<<i)) {
        auto c = samples[i].color;
        r += c>>16; g += (c>>8)&255; b += c&255;
        ++count;
    }
    return count ? Color((r/count<<16)|(g/count<<8)|(b/count)) : paper;
}

Cell encode(const Samples& samples, const Study& s) {
    auto kind = samples[4].kind;
    auto base = average(samples,255);
    Color bg = s.bare ? clear : mix(base,paper,.45);
    if (s.mode == Mode::Text) {
        constexpr char symbols[] = " ,~=-^|#o'";
        Color ink = mix(base,0xe8f4da,kind == Grass ? .19 : .47);
        return {char32_t(symbols[kind]),ink,bg};
    }
    // Braille bit numbers differ from row-major sample order.
    constexpr unsigned bit[] = {1,8,2,16,4,32,64,128};
    int mean = brightness(base), lo = 1800, hi = 0;
    unsigned mask=0, dots=0;
    for (int i=0; i<8; ++i) {
        int y = brightness(samples[i].color);
        hi = std::max(hi,y);
        lo = std::min(lo,y);
        if (y > mean+12) { mask |= 1u<<i; dots |= bit[i]; }
    }
    bool timber = kind == Rail || kind == Plank || kind == Bark;
    if (s.mode == Mode::Dots || (s.mode == Mode::Mixed && hi-lo > 245 && dots && !timber && kind != Moss && kind != Grass)) {
        if (!dots || hi-lo < 68) return {U' ',white,bg};
        auto ink = mix(average(samples,mask),0xedfff5,s.mode == Mode::Dots ? .19 : .11);
        return {char32_t(0x2800+dots),ink,s.bare ? clear : average(samples,255^mask)};
    }
    if (s.mode == Mode::Mixed) {
        if (kind == Moss || kind == Water || timber) {
            char32_t ch = kind == Rail ? U'━' : timber ? U'│' : kind == Moss ? U'˙' : U'~';
            return {ch,mix(base,0xdaf6ef,kind == Water ? .10 : .26),s.bare ? clear : base};
        }
        if (s.bare) {
            constexpr char32_t marks[] = U" ·~≈│▲│━●˙";
            return {marks[kind],mix(base,0xedfff5,.21),clear};
        }
    }
    if (s.bare) return {U'█',base,clear};
    return {U'▀',average(samples,15),average(samples,240)};
}
} // namespace

void landscape(Screen& out, const Study& s, const Projection& p, int left, int top) {
    Bend bend(s);
    for (int y=0; y<p.rows; ++y) {
        for (int x=0; x<p.cols; ++x) {
            Samples samples;
            for (int i=0; i<8; ++i)
                samples[i] = bend.sample(p.x(x+(i%2+.5)/2),p.y(y+(i/2+.5)/4));
            out.at(left+x,top+y) = encode(samples,s);
        }
    }
    auto token = [&](double x, double y, char32_t symbol, Color ink, Color fill) {
        int col = p.col(x), row = p.row(y);
        if (col>=0 && col<p.cols && row>=0 && row<p.rows)
            out.at(left+col,top+row) = {symbol,ink,s.bare ? clear : fill};
    };
    bool text = s.mode == Mode::Text;
    // Retain distinct crowns and lit branch edges even at the narrow split.
    if (s.mode == Mode::Mixed && p.dy <= 2.8) {
        for (auto tree : grove) {
            int center = p.col(tree.x);
            int tip = int(std::floor(p.rows*.5+(tree.base-tree.h)/p.dy));
            int height = std::max(2,int(std::round(.86*tree.h/p.dy)));
            for (int i=0; i<height; ++i) {
                int y = tip+i;
                if (y < 0 || y >= p.rows) continue;
                double v = double(i)/(height-1);
                int reach = int(std::round((.31*v+.06*std::sin(5*3.14159*v))*tree.h/p.dx));
                for (int j=-reach; j<=reach; ++j) {
                    int x = center+j;
                    if (x < 0 || x >= p.cols) continue;
                    auto& cell = out.at(left+x,top+y);
                    bool edge = std::abs(j) == reach;
                    double light = (j<=0 ? .46 : .12)+.2*grain(x,y)+.21*edge-.12*v;
                    auto ink = mix(bend.p.needles,bend.p.tips,light);
                    auto shade = mix(bend.p.needles,bend.p.tips,edge ? .04 : light*.45);
                    char32_t ch = j == 0 ? U'▲' : j<0 ? U'◢' : U'◣';
                    cell = {ch,ink,s.bare ? clear : shade};
                }
            }
        }
    }
    for (int x : {-9,9}) for (int y : {-2,2})
        token(x,y,text ? U'+' : U'▪',0xf2b476,0x55332b);
    token(-8,-2,text ? U'*' : U'✦',0xfff7bd,0xdd712c);
    token(-3,0,U'@',0xfff5ca,0x4c2c2b);
}
} // namespace lab
