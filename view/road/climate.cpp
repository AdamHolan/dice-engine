#include "climate.hpp"
#include <cmath>
#include <cstdio>

namespace road {
namespace {
using D=Detail;
using W=Weather;
constexpr unsigned midnight=2*Conditions::quarter;
constexpr double turn=6.283185307179586;

int brightness(Color c) {
    return int(3*(c>>16)+6*((c>>8)&255)+(c&255))/10;
}

int weight(unsigned time,unsigned peak) {
    int distance=std::abs(int(time)-int(peak));
    distance=std::min(distance,int(Conditions::day)-distance);
    if (distance>=int(Conditions::quarter)) return 0;
    double t=1.-double(distance)/Conditions::quarter;
    return int(std::round(100*t*t*(3-2*t)));
}

// Translate a repeating field in world space. Neither camera movement nor a
// switch between renderers reseeds the showers.
unsigned scatter(int x,int y) {
    unsigned n=unsigned(x&127)*0x9e3779b1u + unsigned(y&63)*0x85ebca6bu;
    n=(n^(n>>16))*0x7feb352du;
    return n^(n>>15);
}
} // namespace

bool Conditions::key(char k) {
    switch (k) {
    case 'd': time=((time/quarter+1)*quarter)%day; cycling=false; break;
    case 'e': weather=W((int(weather)+1)%std::size(weatherNames)); break;
    case 'y': season=Season((int(season)+1)%std::size(seasonNames)); break;
    case 'a': cycling=!cycling; break;
    case 'n': time=midnight; weather=W::Rain; cycling=false; break;
    case 'r': *this={}; break;
    default: return false;
    }
    return true;
}

std::string Conditions::timeLabel() const {
    constexpr const char* names[]={"Noon","Sunset","Night","Dawn"};
    if (!cycling && time%quarter==0) return names[time/quarter];
    unsigned minutes=(time*1440/day+720)%1440;
    char label[6];
    std::snprintf(label,sizeof label,"%02u:%02u",minutes/60,minutes%60);
    return label;
}

Light::Light(Conditions c) : sky(c),dusk(weight(c.time,c.quarter)),
    night(weight(c.time,midnight)),dawn(weight(c.time,3*c.quarter)) {
    switch (c.weather) {
    case W::Rain: cloud=78; break;
    case W::Fog: cloud=46; break;
    case W::Snow: cloud=55; break;
    case W::Overcast: cloud=64; break;
    default: break;
    }
}

Color Light::surface(Color c,Detail d,Ground g,Point p) const {
    if (!cloud && !dusk && !dawn && !night) return c;
    bool water=g==Ground::River && d<D::Rail;
    bool road=(g==Ground::Dirt || g==Ground::Rut || g==Ground::Paving) && d<D::Rail;
    int value=brightness(c);
    int level=std::clamp((value-25)*100/205,0,100);
    if (cloud) {
        // Wet earth deepens more than stone. Overcast light is diffuse.
        Color shade=tint(0x18253a,0xc6d8e4,level);
        if (sky.weather==W::Rain) shade=tint(shade,0x142747,road?42:28);
        c=tint(c,shade,cloud*2/3);
    }
    int low=dusk+dawn;
    if (low) {
        Color shade=dawn ? 0x413c6b : 0x452349;
        Color sun=dawn ? 0xffdd9f : 0xff9151;
        int exposure=level+(p.x-width/2)*(dawn?1:-1)/3;
        Color warm=tint(shade,sun,exposure);
        if (water) {
            int glint=std::max(0,100-std::abs(p.x-(dawn?57:24))*5);
            warm=tint(dawn?0x557fb0:0x714069,dawn?0xffdeac:0xff875e,glint*level/75);
        }
        if (road) warm=tint(warm,0xffdb99,40);
        c=tint(c,warm,low*((water?78:65)-cloud/3)/100);
    }
    if (night) {
        Color moon=tint(0x101431,0x847bcc,level);
        if (water) {
            int reflection=std::max(0,100-std::abs(p.x-53)*6);
            moon=tint(0x0c2349,0x6fc8e0,level*(45+reflection)/120);
        } else if (road) moon=tint(0x302e53,0xb9a3c4,level);
        else if (d==D::Crown) moon=tint(0x070f26,0x638fc6,level);
        else if (d==D::Board || d==D::Rail) moon=tint(0x201930,0xc08274,level);
        else if (d==D::Brick || d==D::Merlon) moon=tint(0x100f2b,0x8088c0,level);
        else if (d==D::Flag || d==D::Bloom) moon=tint(c,0x625591,52);
        else if (sky.season==Season::Winter) moon=tint(0x171937,0x8ba3dc,level);
        c=tint(c,tint(moon,0x101732,cloud/5),night);
    }
    if (d==D::Window) c=tint(c,0xffce73,night+low/2);
    return c;
}

lab::Cell Light::air(lab::Cell cell,const Pixel& mark,Point p,unsigned tick,bool glyph) const {
    auto weather=sky.weather;
    auto d=mark.detail;
    if (glyph && cell.glyph!=U' ') {
        // Glyph has no painted ground. Keep moonlit fine strokes above black.
        if (night && d!=D::Window) {
            Color ink=d==D::Crown ? 0x91afff : d==D::Ripple ? 0x8ce7ff : 0xb4a2e1;
            cell.fg=tint(cell.fg,ink,night*(d==D::Crown ? 47:28)/100);
        }
        if (dawn+dusk && d==D::Crown)
            cell.fg=tint(cell.fg,dawn ? 0xe7b797:0xff966a,(dawn+dusk)/4);
    }
    if (night && !glyph) {
        if (d==D::Crown) {
            cell.fg=tint(cell.fg,tint(mark.color,0x89aeff,25),night*2/3);
        } else if (d==D::Grass || d==D::Rail) cell.fg=tint(cell.fg,0x818fcb,night/2);
        else if (d==D::Bloom) cell.fg=tint(cell.fg,0xeeb2cb,night/3);
        else if (d==D::Branch) cell.fg=tint(cell.fg,0x18142c,night);
    }
    if (d==D::Window) return cell;
    // Thin banks of mist drift across the river and recede into the distance.
    double phase=turn*tick/64;
    if (weather==W::Fog || dawn) {
        double bank=std::sin(p.y*.48+std::sin(p.x*.14-phase)*1.6+phase);
        double drift=std::cos(p.x*.16-phase*2+p.y*.23);
        int amount=std::clamp(int(26+19*bank+10*drift+(30-p.y)*.48),4,72);
        if (weather!=W::Fog) amount=amount*dawn/350;
        Color mist=tint(tint(0xd5eced,0xffddcd,dawn),0x6d77aa,night);
        if (glyph) {
            // Let fog take a little colour out of the ink without painting
            // the terminal background or changing clear dawn's light haze.
            if (cell.glyph==U' ' && amount>34 && scatter(p.x,p.y)%11==0)
                cell={U'⠤',tint(lab::paper,mist,amount/2),cell.bg};
            else if (cell.glyph!=U' ') cell.fg=tint(cell.fg,0x545975,amount);
            if (weather==W::Fog && cell.glyph!=U' ')
                cell.fg=tint(cell.fg,0x999999,10+amount/3);
        } else {
            cell.fg=tint(cell.fg,mist,amount);
            cell.bg=tint(cell.bg,mist,amount);
        }
    }
    if (weather!=W::Rain && weather!=W::Snow) return cell;
    if (mark.raised() || d==D::Bloom || (glyph && cell.glyph!=U' ')) return cell;
    int t=int(tick);
    bool rain=weather==W::Rain;
    int row=p.y/2-(rain ? t*2 : t);
    int shift=rain ? t*2 : int(std::round(2*std::sin(phase*2+turn*(row&63)/16)));
    unsigned seed=scatter(p.x+shift,row);
    if (seed%1000 >= (rain?28u:39u)) return cell;
    Color bg=cell.glyph==U'▀' ? tint(cell.fg,cell.bg,50) : cell.bg;
    Color ink=rain ? 0x9ad7f2 : 0xffffff;
    if (!rain && !glyph && brightness(bg)>175) ink=0x7791b1;
    int alpha=(rain?42:72)+int(seed/1000%22);
    if (glyph) alpha-=14;
    char32_t stroke=rain ? U'╱' : (seed%5==0 ? U'✦' : U'·');
    if (rain && d==D::Ripple) stroke=U'⠤';
    return {stroke,tint(glyph?lab::paper:bg,ink,alpha),bg};
}
} // namespace road
