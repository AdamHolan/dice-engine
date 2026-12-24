#include "visit.hpp"

namespace village {
using namespace road;
using namespace lab;
namespace {
constexpr Point square{40,28};
constexpr int stops[]={0,threshold,threshold+1,fireside,last-threshold-1,last-threshold,last};

void guide(Screen& out,Color bg) {
    constexpr std::string_view lines[]={
        "G        Play or hold the visit",
        "[ / ]    Previous or next viewpoint",
        "H        Back to the bridge",
        "1 3 4    Glyph / Hybrid / Map",
        "Tab / T  Swap views / Glyph density",
        "Click    Inspect a footprint",
        "Arrows   Pan and inspect, C recenters",
        "D E Y    Outdoor time, weather, season",
        "A / N    Day cycle / night rain",
        "R        Clear summer noon",
        "B / S    Background / shadows",
        "Space    Pause all motion, . steps",
        "? / Q    Close help / quit"
    };
    int x=(out.cols-38)/2,y=(out.rows-int(std::size(lines)))/2;
    out.label(x,y-2,"Emberford    /    Controls",gold,bg);
    for (auto line:lines) {
        out.label(x,y,line.substr(0,9),gold,bg);
        out.label(x+9,y++,line.substr(9),white,bg);
    }
    out.label(x,y+1,"Map   + door   # covered   F hearth",dim,bg);
}

} // namespace

std::string describe(const Visit& v,Point p) {
    std::string s=std::to_string(p.x)+","+std::to_string(p.y)+"   ";
    auto house=lot(p);
    if (v.plan.indoors && !inn.covers(p))
        return s+"Remembered "+std::string(name(remembered(v.map,p)));
    if (house) return s+std::string(house->name)+"   /   "+std::string(name(v.plan.at(p)));
    auto obj=v.map.object(p);
    return s+std::string(obj ? name(obj->kind) : name(v.map.at(p).ground));
}

namespace {
std::string_view location(const Visit& v) {
    if (v.step==0) return "G visits the Copper Finch";
    if (v.step==last) return "Back at the bridge   /   G replay";
    if (v.plan.at(v.map.you)==Part::Door) return "Copper Finch   /   Door at 40,30";
    if (v.plan.indoors) return "Copper Finch   /   Common room";
    return "Emberford   /   Mill Lane";
}
} // namespace

Viewport viewport(int cols,int rows,Point center) {
    Viewport port(cols,rows,center);
    port.y0&=~1;
    return port;
}

Visit::Visit() : View(street()) {
    sky.time=Conditions::quarter;
    seek(0);
}

void Visit::seek(int target) {
    plan=observe(map,target);
    step=target;
    delay=0;
    focus.reset();
    // Keep the threshold fixed through the cut even on short terminals.
    center=square;
    center.y=std::clamp(center.y,map.you.y-6,map.you.y+6);
    if (step==last) playing=false;
}

void Visit::advance() {
    View::advance();
    int hold=step==fireside ? 24 : plan.at(map.you)==Part::Door ? 9:3;
    if (playing && ++delay>=unsigned(hold)) seek(step+1);
}

Screen Visit::frame(Caps caps,int cols,int rows) const {
    Color bg=backgrounds[int(back)];
    Screen out(cols,rows,bg);
    if (cols<minCols || rows<minRows) {
        out.label(0,0,"Resize to 42 x 18 or larger. Q quits.",gold,bg);
        return out;
    }
    if (help) { guide(out,bg); return out; }
    Style mode=rich(caps) ? style:Style::Survey;
    out.label(2,1,"Emberford",gold,bg);
    std::string state=std::to_string(step+1)+"/"+std::to_string(last+1)+
                      (paused?"   paused":playing?"   walking":"   live");
    out.label(cols-2-int(state.size()),1,state,dim,bg);
    if (rich(caps)) {
        std::string action=mode==Style::Glyph ? "T "+std::string(densities[density]) :
                                               "B "+std::string(bgNames[int(back)]);
        out.label(14,1,action,dim,bg);
        out.buttons.push_back({14,1,int(action.size()),mode==Style::Glyph?'t':'b'});
        auto tab=[&](Style s,std::string title) {
            return mode==s ? "["+title+"]":" "+title+" ";
        };
        toolbar(out,3,bg,"134",{tab(Style::Glyph,"1 Glyph"),tab(Style::Hybrid,"3 Hybrid"),
                                tab(Style::Survey,"4 Map")},char('1'+int(mode)));
    } else out.label(2,3,"Map   /   ASCII fallback",white,bg);

    auto port=viewport(cols,rows,center);
    Drawing drawing(*this,mode);
    for (int j=0;j<port.rows;++j) for (int i=0;i<port.cols;++i)
        out.at(port.left+i,port.top+j)=drawing.at({port.x0+i,port.y0+2*j}).cell;
    if (port.shows(map.you)) out.at(port.col(map.you.x),port.row(map.you.y))={U'@',0xfff6c4,0x402234};
    if (focus && port.shows(*focus)) out.at(port.col(focus->x),port.row(focus->y))={U'X',0x18202e,0xffdf94};
    std::string note=focus?describe(*this,*focus):std::string(location(*this));
    out.label((cols-int(note.size()))/2,rows-4,note,focus?white:gold,bg);
    if (plan.indoors || mode==Style::Survey) {
        std::string_view label=mode==Style::Survey ? "+ door   # covered   F hearth":"Dim ground recalls the village";
        out.label((cols-int(label.size()))/2,rows-3,label,dim,bg);
    } else skyControls(out,rows-3,bg,sky);
    toolbar(out,rows-1,bg,"[g]h?q",{"[ Back",playing?"G Hold":"G Visit","] Next","H Start","?","Q"},'g');
    return out;
}

void Visit::key(char k,Caps caps) {
    if (help || k=='?') { View::key(k,caps); return; }
    if (k=='g') {
        if (step==last) seek(0);
        playing=!playing;
        if (playing) { paused=false; seek(step); }
    } else if (k=='[' || k==']' || k=='h') {
        playing=false;
        int next=k==']'?last:0;
        for (int s:stops) {
            if (k=='[' && s<step) next=s;
            if (k==']' && s>step) { next=s; break; }
        }
        seek(next);
    } else if (k=='c') seek(step);
    else if (std::string_view("<>^v").find(k)!=std::string_view::npos) {
        playing=false;
        View::key(k,caps);
    } else if (std::string_view("134\ttbdsneayr .").find(k)!=std::string_view::npos)
        View::key(k,caps);
}

void Visit::click(int col,int row,const Screen& screen,Caps caps) {
    if (screen.cols<minCols || screen.rows<minRows) return;
    auto port=viewport(screen.cols,screen.rows,center);
    int x=col-port.left,y=row-port.top;
    if (x<0 || x>=port.cols || y<0 || y>=port.rows) return;
    playing=false;
    Point p{port.x0+x,port.y0+2*y};
    if (focus && port.shows(*focus) && port.col(focus->x)==col && port.row(focus->y)==row)
        focus.reset();
    else {
        Drawing drawing(*this,rich(caps)?style:Style::Survey);
        focus=p==map.you ? p:drawing.at(p).source;
        if (!port.shows(*focus)) center=*focus;
    }
}
} // namespace village
