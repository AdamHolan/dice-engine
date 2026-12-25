#include "reader.hpp"
#include <stdexcept>

namespace menus {
using namespace lab;

namespace {
constexpr Text tabs[]={"Status","Skills","Inventory"};
constexpr Text modes[]={"5 Pocket","6 Line","7 Record"};
constexpr int valueWidth=8, inventoryWidth=18+valueWidth;
struct Ink {
    Screen& s;
    bool unicode;
    void mark(int x,int y,char32_t symbol) const {
        if (x<0 || y<0 || x>=s.cols || y>=s.rows)
            throw std::logic_error("Mark exceeds menu bounds");
        s.at(x,y)={symbol,white,clear};
    }
    void put(int x,int y,Text t,char key=0) const {
        if (x<0 || x+int(t.size())>s.cols || y<0 || y>=s.rows)
            throw std::logic_error("Text exceeds menu bounds");
        s.label(x,y,t,white,clear);
        if (key) s.buttons.push_back({x,y,int(t.size()),key});
    }
    void right(int end,int y,Text t,char key=0) const {
        put(end-int(t.size()),y,t,key);
    }
    void erase(Box box) const {
        for (int y=box.y;y<box.y+box.h;++y)
            for (int x=box.x;x<box.x+box.w;++x) mark(x,y,U' ');
    }
    void frame(Box b) const {
        erase(b);
        int x=b.x,y=b.y,r=x+b.w-1,base=y+b.h-1;
        for (int i=x+1;i<r;++i) for (int j:{y,base}) mark(i,j,unicode?U'─':U'-');
        for (int j=y+1;j<base;++j) for (int i:{x,r}) mark(i,j,unicode?U'│':U'|');
        mark(x,y,unicode?U'╭':U'+');
        mark(r,y,unicode?U'╮':U'+');
        mark(x,base,unicode?U'╰':U'+');
        mark(r,base,unicode?U'╯':U'+');
    }
    void cursor(int x,int y) const { mark(x,y,unicode?U'▶':U'>'); }
};

void controls(const Ink& ui,const Reader& c,bool snapshot,bool marks) {
    int x=(ui.s.cols-40)/2,y=(ui.s.rows-18)/2;
    for (int i=0;i<3;++i) {
        if (c.mode==Mode(i)) ui.cursor(x,y);
        ui.put(x+2,y,modes[i],char('5'+i));
        constexpr Text intent[]={"Corner window","Status line","Map alone"};
        ui.put(x+15,y++,intent[i],char('5'+i));
    }
    ++y;
    constexpr Text lines[]={
        "S Status     K Skills     I Inventory",
        "Repeat to close",
        "",
        "Left / right   Change window",
        "Up / down      Select row",
        "Enter          Show / hide detail",
        "",
        "1 2  Ink / colour Glyph",
        "3 4  Hybrid / footprint map",
        "G H  Visit / home     Space  Pause",
        "[ ]  Previous / next landmark",
        "Z C  Zoom / recenter  W  Shadows",
        "D E  Time / weather, N night rain",
        "?    Back                     Q Quit"
    };
    constexpr Text replay[]={"Arrows / click   Inspect", "C   Clear selection",
                              "Space   Pause animation", ".   Advance one frame"};
    for (int i=0;i<int(std::size(lines));++i) {
        auto line=snapshot && i>=9 && i<13 ? replay[i-9]:lines[i];
        if (marks && i==6) line="Tab   Next object or entrance";
        ui.put(x+1,y++,line);
    }
}

void subjects(const Ink& ui,const Reader& c,int x,int y) {
    for (int i=0;i<3;++i) {
        if (c.page==i) ui.cursor(x,y+i);
        ui.put(x+2,y+i,tabs[i],subjectKeys[i]);
    }
}

void pocket(const Ink& ui,const Reader& c,bool right) {
    Box b{1,1,13,4};
    if (!c.reading && right) b.x=ui.s.cols-b.w-1;
    Text hero=c.card.name;
    ui.frame(b);
    ui.put(b.x+3,b.y," "+std::string(hero.substr(0,std::min<size_t>(7,hero.find(' '))))+" ");
    ui.put(b.x+2,b.y+1,c.card.hp);
    ui.put(b.x+2,b.y+2,c.card.ac);
    for (int i=0;i<b.h;++i) ui.s.buttons.push_back({b.x,b.y+i,b.w,'s'});
    if (!c.reading) return;
    ui.frame({b.x,b.y+5,b.w,5});
    subjects(ui,c,b.x+1,b.y+6);
}

void line(const Ink& ui,const Reader& c,Text place) {
    int w=ui.s.cols,y=ui.s.rows-1;
    ui.put(1,y,place);
    ui.put(int(place.size())+4,y,c.card.hp);
    ui.right(w-1,y,c.card.ac);
    ui.s.buttons.push_back({0,y,w,'s'});
}

void record(const Ink& ui,const Reader& c,Box list) {
    int left=list.x-15;
    ui.put(left,list.y-3,c.card.name);
    ui.put(left,list.y-2,c.card.vocation);
    subjects(ui,c,left,list.y);
    if (c.page==1 && std::any_of(c.card.pages[1].begin(),c.card.pages[1].end(),
            [](const Row& r){ return r.context.find('*')!=Text::npos; }))
        ui.put(left,list.y+5,"* trained");
}

void entries(const Ink& ui,const Reader& c,List list) {
    auto b=list.box;
    if (!list.rows) { ui.put(b.x+2,b.y,"-"); return; }
    int last=b.x+b.w;
    for (int i=list.first;i<list.first+list.rows;++i) {
        int y=list.y(i);
        Entry e{c.page,i};
        auto& a=c.card.field(e);
        if (c.current()==e) ui.cursor(b.x,y);
        ui.put(b.x+2,y,a.label);
        if (c.page==2) {
            ui.put(last-valueWidth,y,a.value);
            continue;
        }
        bool ability=a.ability;
        if (b.w>=34) {
            if (a.showContext)
                ui.put(b.x+18,y,a.context);
        } else if (c.page==1 && !a.context.empty() && a.context.back()=='*' &&
                   a.label.size()+a.value.size()<=size_t(b.w-6))
            ui.put(last-int(a.value.size())-2,y,"*");
        ui.right(last,y,ability && b.w<34 ? a.context:a.value);
    }
    if (list.first) ui.mark(last-1,b.y-1,ui.unicode?U'▲':U'^');
    if (list.first+list.rows<c.card.count(c.page)) ui.mark(last-1,b.y+b.h,ui.unicode?U'▼':U'v');
}

void note(const Ink& ui,const Reader& c) {
    auto entry=c.current();
    auto& field=c.card.field(entry);
    int w=ui.s.cols,h=ui.s.rows;
    Text context=field.ability ? field.value:field.context;
    int content=std::max(int(field.detail.size()),int(field.label.size()+context.size())+2);
    int pad=content+4>w ? 1:2;
    int len=content+pad*2;
    Box b{(w-len)/2,h-4,len,4};
    ui.frame(b);
    ui.put(b.x+pad,b.y+1,field.label);
    ui.right(b.x+len-pad,b.y+1,context);
    ui.put(b.x+pad,b.y+2,field.detail);
}
} // namespace

// Spend rows on group breaks only when every entry fits.
static int breaks(const std::vector<Row>& rows,int n) {
    return std::count_if(rows.begin(),rows.begin()+n,[](const Row& r){return r.group;});
}

int List::y(int index) const {
    return box.y+index-first+(rows && box.h>rows ? breaks(fields,index+1):0);
}

List::List(const Reader& c,int w,int h) : fields(c.card.pages[c.page]) {
    int page=c.page,n=c.card.count(page);
    int bottom=h-(c.detail?4:0);
    int available=c.mode==Mode::Pocket ? bottom-5:bottom-6;
    rows=std::min(n,available);
    int grouped=n+breaks(fields,n);
    int height=std::max(1,grouped<=available ? grouped:rows);
    if (c.mode==Mode::Pocket) {
        box={17,3,std::min(37,w-19),height};
    } else {
        // Anchor all subjects to the biggest sheet with its detail open.
        int width=std::min(39,w-17);
        int fullHeight=10;
        for (auto& data:c.card.pages)
            fullHeight=std::max(fullHeight,10+int(data.size())+breaks(data,int(data.size())));
        box={(w-width-15)/2+15,3+std::max(0,(h-fullHeight)/2),width,height};
    }
    if (page==2) box.w=std::min(box.w,inventoryWidth);
    first=std::clamp(c.selected[page]-rows/2,0,n-rows);
}

void draw(Screen& out,const Reader& c,bool unicode,Text place,Text inspection,bool right,bool snapshot,bool marks) {
    Ink ui{out,unicode};
    if (c.controls) { controls(ui,c,snapshot,marks); return; }
    if (c.mode==Mode::Pocket) pocket(ui,c,right);
    if (!c.reading) {
        if (!inspection.empty()) ui.put((out.cols-int(inspection.size()))/2,out.rows-1,inspection,'c');
        else if (c.mode==Mode::Line) line(ui,c,place);
        return;
    }
    List list(c,out.cols,out.rows);
    Box b=list.box;
    if (c.mode==Mode::Pocket) ui.frame({b.x-2,b.y-1,b.w+4,b.h+2});
    else record(ui,c,b);
    entries(ui,c,list);
    if (c.detail) note(ui,c);
}
} // namespace menus
