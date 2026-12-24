#include "companion.hpp"

namespace sheet {
using namespace lab;
using namespace road;
using village::Mark;
using village::Part;

LayoutView::LayoutView(const Companion& c,int cols,int rows) {
    int w=cols,h=rows-3;
    int side=std::clamp(cols/3,18,26);
    if (c.visible() && c.layout==Layout::Folio) {
        w-=side;
        panel={w,1,side,h};
    } else if (c.visible() && c.layout==Layout::Ledger) {
        int strip=rows>=30 ? 7:5;
        h-=strip;
        panel={0,1+h,w,strip};
    }
    scale=c.wide?2:1;
    map.w=std::min(w-2,width/scale);
    map.h=std::min(h,height/(2*scale));
    map.x=(w-map.w)/2;
    map.y=1+(h-map.h)/2;

    // Align blocks to the world, including while panning a short split.
    Point target=c.focus.value_or(c.map.you);
    auto origin=[](int pos,int cells,int total,int unit) {
        int start=std::clamp(total/2-cells/2,0,total-cells);
        int index=pos/unit;
        start=std::clamp(start,index-cells+2,index-1);
        return std::clamp(start,0,total-cells)*unit;
    };
    x0=origin(target.x,map.w,width/scale,scale);
    y0=origin(target.y,map.h,height/(scale*2),scale*2);

    if (c.visible() && c.layout==Layout::Veil) {
        int tall=std::min(h,26);
        panel={cols-side,1+(h-tall)/2,side,tall};
        if (panel.contains(col(target.x),row(target.y))) panel.x=0;
    }
}

namespace {
// At half scale, rank four visible marks by structure. The chosen mark
// supplies both the symbol and the pick. Terrain never wins over a door.
int importance(const village::Drawing& drawing,const Mark& m) {
    auto& v=drawing.visit;
    auto p=m.source;
    if (v.plan.indoors && !village::inn.covers(p)) return 0;
    switch (v.plan.at(p)) {
    case Part::Door: return 12;
    case Part::Hearth: case Part::Chimney: return 11;
    case Part::Pane: return 10;
    case Part::Wall: return 9;
    case Part::Table: case Part::Bar: return 8;
    case Part::Stool: return 7;
    case Part::Rug: return 6;
    case Part::Street: return v.map.object(p)?5:0;
    default: return 1;
    }
}

void guide(Screen& out,Color bg,bool reading) {
    constexpr std::string_view lines[]={
        "5 6 7   Folio / Ledger / Veil",
        "M       Hide or show the panel",
        "I       Open or close full sheet",
        "K / P   Skills / pack",
        "In sheet",
        "1 2 3   Profile / skills / pack",
        "Arrows  Up/down rows, left/right tabs",
        "Click   Read a row or choose a tab",
        "On map",
        "Z       Wide or detailed map",
        "1 3 4   Glyph / Hybrid / footprint",
        "Tab / T Swap styles / Glyph density",
        "G [ ] H Visit / back / next / start",
        "D E Y N Time / weather / season / rain",
        "Click   Inspect, arrows pan, C center",
        "Space   Pause     ? Back     Q Quit"
    };
    int x=(out.cols-38)/2,y=(out.rows-18)/2;
    out.label(x,y++,reading?"Character sheet   /   Controls":"Emberford   /   Controls",gold,bg);
    for (auto line:lines) {
        out.label(x,y,line.substr(0,8),gold,bg);
        if (line.size()>8) out.label(x+8,y,line.substr(8),white,bg);
        ++y;
    }
}

void header(Screen& out,Layout layout,Color bg) {
    out.label(1,0,"Emberford",gold,bg);
    int x=out.cols-30;
    constexpr std::string_view names[]={"5 Folio","6 Ledger","7 Veil"};
    for (int i=0;i<3;++i) {
        bool chosen=i==int(layout);
        std::string label=(chosen?"[":" ")+std::string(names[i])+(chosen?"]":" ");
        out.label(x,0,label,chosen?gold:dim,bg);
        out.buttons.push_back({x,0,int(label.size()),char('5'+i)});
        x+=int(label.size())+1;
    }
}

void footer(Screen& out,const Companion& c,Style mode,Color bg,bool color) {
    std::string state=std::to_string(c.step+1)+"/35"+(c.paused?" paused":c.playing?" walking":" live");
    std::string note=mode==Style::Glyph?"Glyph":mode==Style::Hybrid?"Hybrid":color?"Map":"ASCII fallback";
    if (c.focus) note=village::describe(c,*c.focus);
    else if (c.plan.indoors) note+="   Copper Finch";
    else if (mode!=Style::Survey) note+="   "+c.sky.timeLabel()+" / "+std::string(weatherNames[int(c.sky.weather)]);
    if (int(note.size()+state.size())>out.cols-3) state=c.paused?"paused":"";
    out.label(1,out.rows-2,note,c.focus?white:dim,bg);
    out.label(out.cols-1-int(state.size()),out.rows-2,state,dim,bg);
    toolbar(out,out.rows-1,bg,"mizg?q",{c.visible()?"M Hide":"M Show","I Sheet",c.wide?"Z Near":"Z Wide",
            c.playing?"G Hold":"G Visit",out.cols>=48?"? Help":"?","Q"},'i');
}
} // namespace

Mark LayoutView::mark(const village::Drawing& drawing,int x,int y) const {
    Point p{x0+(x-map.x)*scale,y0+(y-map.y)*2*scale};
    auto best=drawing.at(p);
    if (scale==1) return best;
    int rank=-1;
    for (int j=0;j<2;++j) for (int i=0;i<2;++i) {
        auto sample=drawing.at({p.x+i,p.y+j*2});
        int accent=sample.cell.glyph==U'┼' || sample.cell.glyph==U'✦' ? 4:0;
        int score=importance(drawing,sample)*8+accent+(sample.cell.glyph!=U' ')*2+j;
        if (score>rank) { rank=score; best=sample; }
    }
    return best;
}

void Companion::advance() {
    if (!reading) Visit::advance();
}

Screen Companion::frame(Caps caps,int cols,int rows) const {
    Color bg=backgrounds[int(back)];
    Screen out(cols,rows,bg);
    if (cols<minCols || rows<minRows) {
        out.label(0,0,"Resize to 42 x 18 or larger. Q quits.",gold,bg);
        return out;
    }
    if (help) { guide(out,bg,reading); return out; }
    if (reading) { sheetPage(out,*this,rich(caps)); return out; }
    header(out,layout,bg);
    LayoutView view(*this,cols,rows);
    Style mode=rich(caps)?style:Style::Survey;
    village::Drawing drawing(*this,mode);
    auto box=view.map;
    for (int y=box.y;y<box.y+box.h;++y) for (int x=box.x;x<box.x+box.w;++x)
        out.at(x,y)=view.mark(drawing,x,y).cell;
    if (view.shows(map.you)) out.at(view.col(map.you.x),view.row(map.you.y))={U'@',0xfff6c4,0x402234};
    if (focus && view.shows(*focus)) out.at(view.col(focus->x),view.row(focus->y))={U'X',0x18202e,0xffdf94};
    if (visible()) panel(out,view.panel,layout,rich(caps));
    footer(out,*this,mode,bg,rich(caps));
    return out;
}

void Companion::key(char k,Caps caps) {
    if (help || k=='?') { Visit::key(k,caps); return; }
    if (k>='5' && k<='7') { layout=Layout(k-'5'); reading=false; }
    else if (k=='i') reading=!reading;
    else if (k=='k' || k=='p') { reading=true; page=k=='k'?1:2; }
    else if (reading) {
        if (k>='1' && k<='3') page=k-'1';
        if (k=='<' || k=='>' || k=='\t') page=(page+(k=='<'?2:1))%3;
        if (k=='^' || k=='v') {
            int n=fieldCount(page);
            selected[page]=(selected[page]+(k=='^'?n-1:1))%n;
        }
    } else if (k=='m') panels[int(layout)]=!visible();
    else if (k=='z') wide=!wide;
    else Visit::key(k,caps);
}

void Companion::click(int col,int row,const Screen& out,Caps caps) {
    if (out.cols<minCols || out.rows<minRows || help) return;
    if (reading) { selectField(*this,col,row,out); return; }
    LayoutView view(*this,out.cols,out.rows);
    if (view.panel.contains(col,row)) { reading=true; page=0; return; }
    if (!view.map.contains(col,row)) return;
    playing=false;
    auto hit=[&](Point p) {
        return view.shows(p) && view.col(p.x)==col && view.row(p.y)==row;
    };
    if (focus && hit(*focus)) focus.reset();
    else if (hit(map.you)) focus=map.you;
    else focus=view.mark(village::Drawing(*this,rich(caps)?style:Style::Survey),col,row).source;
}
} // namespace sheet
