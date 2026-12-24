#include "walk.hpp"
#include <cmath>

namespace forest {
using namespace road;
using namespace lab;
Viewport viewport(int cols,int rows,Point center) {
    Viewport port(cols,rows,center);
    // Give the ends of the walk some breathing room in a tall split.
    port.x0=std::clamp(center.x-port.cols/2,-9,width-port.cols+9);
    port.y0=std::clamp(center.y-port.rows, -10,height-2*port.rows+10);
    port.y0&=~1;
    return port;
}

namespace {
std::string_view name(Sketch s) {
    constexpr std::string_view names[]={"","Clearing","Woods","Trail","Water","Bank","Crossing"};
    return names[int(s)];
}

Sketch prominent(Sketch upper,Sketch lower) {
    if (upper==Sketch::Trail || lower==Sketch::Trail) return Sketch::Trail;
    return std::max(upper,lower);
}

Cell memoryCell(Sketch upper,Sketch lower,Style mode,Color bg,Point p) {
    constexpr Color colours[]={0,0x242937,0x18232d,0x5a5360,0x23445a,0x394355,0x806252};
    if (mode==Style::Hybrid) {
        auto wash=[&](Sketch s,int y) {
            auto c=colours[int(s)];
            if (s==Sketch::Crossing) return tint(c,0x171729,y%2 ? 28:49);
            return tint(c,0x0b1320,(p.x*13+y*23)%16);
        };
        return {U'▀',wash(upper,p.y),wash(lower,p.y+1)};
    }
    auto s=prominent(upper,lower);
    constexpr char32_t marks[]=U" .^:~-=";
    if (mode==Style::Survey) return {marks[int(s)],0x647284,bg};
    int grain=(p.x*23+p.y*11+p.x*p.y)%17;
    if (s==Sketch::Trail && (p.x+p.y)%3==0) return {U' ',white,bg};
    if (s==Sketch::Wood && grain<13) return {U' ',white,bg};
    if (s==Sketch::Glade && grain<15) return {U' ',white,bg};
    if (s==Sketch::Water && grain<7) return {U' ',white,bg};
    constexpr char32_t strokes[]=U" ·˙⠂~⠤━";
    return {strokes[int(s)],tint(colours[int(s)],0x8092a6,25),bg};
}

bool pathTile(Ground g) {
    return g==Ground::Dirt || g==Ground::Rut;
}

// The observed trail can stop at any border. Derive its two shoulders
// locally, without asking for a line through terrain still to be discovered.
Cell shoulder(const Map& map,const Scene& scene,Point p,Cell base,Style mode,int night) {
    unsigned mask=0;
    for (int row=0;row<2;++row) {
        Point q{p.x,p.y+row};
        if (scene.at(q).raised() || !pathTile(map.at(q).ground)) continue;
        for (int dy:{-1,1}) {
            Point n{q.x,q.y+dy};
            if (!inside(n) || pathTile(map.at(n).ground) || map.object(n)) continue;
            mask|=dy<0 ? (row?36:9) : (row?192:18);
        }
        for (int dx:{-1,1}) {
            Point n{q.x+dx,q.y};
            if (!inside(n) || pathTile(map.at(n).ground)) continue;
            mask|=dx<0 ? (row?68:3) : (row?160:24);
        }
    }
    if (!mask || scene.at(p).raised() || scene.at({p.x,p.y+1}).raised()) return base;
    bool glyph=mode==Style::Glyph;
    Color bg=base.glyph==U'▀' ? tint(base.fg,base.bg,50):base.bg;
    Color ink=glyph ? tint(0xd7ac66,0xa6a5df,night) : tint(0x714931,0x292341,night);
    return {char32_t(0x2800+mask),ink,bg};
}

int glow(const Scene& scene,const Light& light,Point p) {
    if (light.sky.season==Season::Winter || light.sky.weather==Weather::Snow ||
        scene.at(p).raised() || scene.at({p.x,p.y^1}).raised()) return 0;
    int strength=std::max(light.night,light.dusk/2);
    if (light.sky.weather==Weather::Rain) strength/=3;
    return strength;
}

int pulseAt(const Walk& walk,const Scene& scene,const Light& light,Point p) {
    int strength=glow(scene,light,p);
    double phase=walk.tick*6.283185307179586/period;
    double wave=std::sin(phase*(1+p.x%3)+p.x*.9+p.y*1.43);
    int pulse=int((.5+.5*wave)*strength);
    return pulse<14 ? 0 : pulse;
}

void lights(Screen& out,const Walk& walk,const Scene& scene,const Viewport& port,const Light& light) {
    for (Point p:walk.fireflies) {
        int pulse=pulseAt(walk,scene,light,p);
        if (!pulse) continue;
        if (walk.style==Style::Hybrid) {
            for (int dy=-2;dy<=2;++dy) for (int dx=-4;dx<=4;++dx) {
                int r=dx*dx+4*dy*dy;
                Point q{p.x+dx,(p.y&~1)+2*dy};
                if (r>16 || !inside(q) || !port.shows(q) || walk.known[offset(q)].sight!=Sight::Current) continue;
                auto& c=out.at(port.col(q.x),port.row(q.y));
                int a=pulse*(17-r)/48;
                c.bg=tint(c.bg,0xffb744,a);
                c.fg=tint(c.fg,0xffd366,a);
            }
        }
        if (!port.shows(p)) continue;
        auto& cell=out.at(port.col(p.x),port.row(p.y));
        if (cell.glyph==U'▀') cell.bg=tint(cell.fg,cell.bg,50);
        if (walk.style==Style::Hybrid) cell.bg=tint(cell.bg,0xdca64b,pulse/3);
        cell.fg=tint(0x897240,0xfff09c,pulse);
        cell.glyph=pulse>74 ? U'✦' : U'·';
    }
}

void guide(Screen& out,Color bg) {
    constexpr std::string_view lines[]={
        "G        Play or hold the walk",
        "[ / ]    Back or ahead five samples",
        "H        Return to the first view",
        "M        Show or hide memory",
        "1 3 4    Glyph / Hybrid / Map",
        "Tab / T  Swap styles / Glyph density",
        "D E Y    Light / weather / season",
        "A / N    Day cycle / rain at night",
        "R        Restore clear summer noon",
        "B / S    Background / shadows",
        "Click    Inspect and hold the walk",
        "Arrows   Pan and inspect, C recenters",
        "Space    Pause all motion, . steps",
        "? / Q    Close help / quit"
    };
    int x=(out.cols-38)/2,y=(out.rows-int(std::size(lines)))/2;
    out.label(x,y-2,"Stillwater Wood    /    Controls",gold,bg);
    for (auto line:lines) {
        out.label(x,y,line.substr(0,9),gold,bg);
        out.label(x+9,y++,line.substr(9),white,bg);
    }
    out.label(x,y+1,"Dim marks recall ground already seen.",dim,bg);
}

std::string description(const Walk& walk,Point p,bool lit) {
    auto k=walk.known[offset(p)];
    if (k.sight==Sight::Unknown || (k.sight==Sight::Remembered && !walk.memory))
        return "Unexplored";
    if (k.sight==Sight::Remembered) return "Remembered   /   "+std::string(name(k.sketch));
    if (lit) return "In view   /   Fireflies";
    auto o=walk.map.object(p);
    return "In view   /   "+(o ? std::string(name(o->kind))+" on ":"")+
           std::string(name(walk.map.at(p).ground));
}
} // namespace

Walk::Walk() : View(Map{}) {
    sky.time=2*Conditions::quarter; // moonlight
    seek(0);
}

void Walk::seek(int target) {
    auto next=observe(target);
    step=target;
    map=std::move(next.visible);
    known=next.known;
    fireflies=std::move(next.fireflies);
    focus.reset();
    center=map.you;
    delay=0;
    if (step==last) playing=false;
}

void Walk::advance() {
    View::advance();
    if (playing && ++delay==4) seek(step+1);
}

Screen Walk::frame(Caps caps,int cols,int rows) const {
    Color bg=backgrounds[int(back)];
    Screen out(cols,rows,bg);
    if (cols<minCols || rows<minRows) {
        out.label(0,0,"Resize to 42 x 18 or larger. Q quits.",gold,bg);
        return out;
    }
    if (help) { guide(out,bg); return out; }
    Style mode=rich(caps)?style:Style::Survey;
    out.label(2,1,"Stillwater Wood",gold,bg);
    if (cols>=50) {
        std::string action=mode==Style::Glyph ? "T "+std::string(densities[density]) :
                                              "B "+std::string(bgNames[int(back)]);
        out.label(20,1,action,dim,bg);
        out.buttons.push_back({20,1,int(action.size()),mode==Style::Glyph?'t':'b'});
    }
    std::string state=std::to_string(step+1)+"/"+std::to_string(last+1)+
                      (paused?"   paused":playing?"   walking":"   live");
    out.label(cols-2-int(state.size()),1,state,dim,bg);
    if (rich(caps)) {
        auto tag=[&](Style s,std::string word) {
            return mode==s ? "["+word+"]" : " "+word+" ";
        };
        toolbar(out,3,bg,"134m",{tag(Style::Glyph,"1 Glyph"),tag(Style::Hybrid,"3 Hybrid"),
                tag(Style::Survey,"4 Map"),memory?"M Memory":"M Live"},char('1'+int(mode)));
    } else out.label(2,3,"Map   /   ASCII fallback",white,bg);

    auto port=viewport(cols,rows,center);
    Light light(sky);
    auto scene=mode==Style::Survey ? Scene{} : project(map,tick,shadows,sky);
    for (int y=0;y<port.rows;++y) for (int x=0;x<port.cols;++x) {
        Point p{port.x0+x,port.y0+y*2};
        if (!inside(p)) continue;
        auto k=known[offset(p)];
        auto& cell=out.at(port.left+x,port.top+y);
        if (k.sight==Sight::Unknown) continue;
        if (k.sight==Sight::Remembered) {
            if (memory) cell=memoryCell(k.sketch,known[offset({p.x,p.y+1})].sketch,mode,bg,p);
            continue;
        }
        cell=sample(scene,light,mode,p,bg);
        if (mode==Style::Survey) continue;
        cell=shoulder(map,scene,p,cell,mode,light.night);
        // Fade towards the rim using only the current observation mask.
        int shade=0;
        for (int r=1;r<=5;++r) {
            for (Point q:{Point{p.x+r,p.y},Point{p.x-r,p.y},Point{p.x,p.y+r},Point{p.x,p.y-r}})
                if (!inside(q) || known[offset(q)].sight!=Sight::Current) shade=std::max(shade,72-12*r);
        }
        cell.fg=tint(cell.fg,0x091129,shade);
        if (mode==Style::Hybrid) cell.bg=tint(cell.bg,0x091129,shade);
    }
    if (mode!=Style::Survey) lights(out,*this,scene,port,light);
    if (port.shows(map.you))
        out.at(port.col(map.you.x),port.row(map.you.y))={U'@',0xfff6c4,0x402234};
    if (focus && port.shows(*focus))
        out.at(port.col(focus->x),port.row(focus->y))={U'X',0x18202e,0xffdf94};
    std::string note=memory ? "Dim terrain is remembered" : "Current view only";
    if (!playing && step==0) note="G plays the walk   /   [ ] skip";
    if (step==last) note="End of walk   /   G replay";
    if (focus) {
        // The selected swarm's label stays still between flashes.
        bool lit=mode!=Style::Survey && std::find(fireflies.begin(),fireflies.end(),*focus)!=fireflies.end()
                 && glow(scene,light,*focus)>=14;
        note=description(*this,*focus,lit);
    }
    out.label((cols-int(note.size()))/2,rows-4,note,focus?white:dim,bg);
    if (mode!=Style::Survey) skyControls(out,rows-3,bg,sky);
    else toolbar(out,rows-3,bg,"mch",{memory?"M Memory":"M Live","C Center","H Start"});
    toolbar(out,rows-1,bg,"[g] ?q",{"[ Back",playing?"G Hold":"G Walk","] Next",
            paused?"Space play":"Space stop","?","Q"},'g');
    return out;
}

void Walk::key(char k,Caps caps) {
    if (help || k=='?') { View::key(k,caps); return; }
    if (k=='g') {
        if (step==last) seek(0);
        playing=!playing;
        if (playing) { paused=false; focus.reset(); center=map.you; }
    } else if (k=='[' || k==']' || k=='h') {
        playing=false;
        seek(k=='h' ? 0 : std::clamp(step+(k=='['?-5:5),0,last));
    } else if (k=='m') memory=!memory;
    else if (k=='c') { focus.reset(); center=map.you; }
    else if (std::string_view("<>^v").find(k)!=std::string_view::npos) {
        playing=false;
        View::key(k,caps);
    } else if (std::string_view("134\ttbdsneayr .").find(k)!=std::string_view::npos)
        View::key(k,caps);
}

void Walk::click(int col,int row,const Screen& screen,Caps caps) {
    if (screen.cols<minCols || screen.rows<minRows) return;
    auto port=viewport(screen.cols,screen.rows,center);
    int x=col-port.left,y=row-port.top;
    if (x<0 || y<0 || x>=port.cols || y>=port.rows) return;
    playing=false;
    Point p{port.x0+x,port.y0+y*2};
    if (!inside(p)) return;
    if (focus && port.shows(*focus) && port.col(focus->x)==col && port.row(focus->y)==row) {
        focus.reset();
        return;
    }
    focus=p;
    Point lower{p.x,p.y+1};
    if (known[offset(p)].sight!=Sight::Current) {
        auto upper=known[offset(p)].sketch;
        if (prominent(upper,known[offset(lower)].sketch)!=upper) focus=lower;
        return;
    }
    auto mode=rich(caps)?style:Style::Survey;
    auto scene=mode==Style::Survey?Scene{}:project(map,tick,shadows,sky);
    if (mode!=Style::Survey && !(map.you==p || map.you==lower)) {
        for (auto q:fireflies) if ((q==p || q==lower) && pulseAt(*this,scene,Light(sky),q)) {
            focus=q;
            return;
        }
    }
    focus=plot(map,scene,mode,p);
    if (!port.shows(*focus)) center=*focus;
}
} // namespace forest
