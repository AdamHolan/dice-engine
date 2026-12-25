#include "aldric.hpp"
#include "companion.hpp"

namespace sheet {
using namespace lab;
namespace {
using namespace aldric;
constexpr Color ivory=0xfff8e6, silver=0xc4cbd8, amber=0xffdb83, spent=0xff9675;

struct Page {
    Text title,middle,end;
    const Field* data;
    int count;
};
constexpr Page pages[]={
    {"1 Profile","Score / mod","Value",profile,int(std::size(profile))},
    {"2 Skills","Ability *","Bonus",skills,int(std::size(skills))},
    {"3 Pack","Location","Value",pack,int(std::size(pack))}
};
// Every window uses the chosen background, including its blank cells.
// In Veil this clears the covered scenery before drawing the lettering.
struct Window {
    Screen& out;
    Box box;
    bool rich;
    Color bg;

    void symbol(int x,int y,char32_t ch,Color color=ivory) const {
        out.at(box.x+x,box.y+y)={ch,color,bg};
    }
    void print(int x,int y,Text text,Color fg=ivory) const {
        if (x<0 || y<0 || y>=box.h || x+int(text.size())>box.w)
            throw std::logic_error("Sheet text exceeds its window");
        out.label(x+box.x,y+box.y,text,fg,bg);
    }
    void right(int pad,int y,Text text,Color fg=ivory) const {
        print(box.w-pad-int(text.size()),y,text,fg);
    }
    void rule(int y,char32_t left=U'├',char32_t right=U'┤') const {
        symbol(0,y,rich?left:U'+');
        for (int x=1;x<box.w-1;++x) symbol(x,y,rich?U'─':U'-');
        symbol(box.w-1,y,rich?right:U'+');
    }
    void frame(int top,int bottom,Text title={}) const {
        rule(top,U'╭',U'╮');
        rule(bottom,U'╰',U'╯');
        for (int y=top+1;y<bottom;++y) {
            for (int x=1;x<box.w-1;++x) symbol(x,y,U' ');
            symbol(0,y,rich?U'│':U'|');
            symbol(box.w-1,y,rich?U'│':U'|');
        }
        if (!title.empty()) {
            int x=(box.w-int(title.size()))/2;
            print(x-1,top," "+std::string(title)+" ",amber);
        }
    }
    void button(int x,int y,Text text,char key,Color color=ivory) const {
        print(x,y,text,color);
        out.buttons.push_back({x+box.x,y+box.y,int(text.size()),key});
    }
};

// Veil leaves the map visible and clickable between windows. Short
// panes join the first two windows so all six scores still fit.
struct Stack {
    int first,stats,menu,status=0,count=0,equipment=0;
    explicit Stack(int height) {
        first=height>=18?6:5;
        stats=height<17 ? 4:first+(height>=24);
        menu=height-3;
        int y=stats+8;
        if (menu-y<4) return;
        status=y+(menu-y>=8);
        count=menu-status>=7 ? 5:menu-status>=6 ? 4:2;
        y=status+count+2;
        if (menu-y>=5) equipment=y+(menu-y>5);
    }
};

void folio(const Window& p) {
    int w=p.box.w;
    Stack s(p.box.h);
    if (s.stats>=s.first) {
        p.frame(0,s.first-1,hero);
        p.frame(s.stats,s.stats+7);
    } else {
        p.frame(0,s.stats+7,hero);
        p.rule(s.stats);
    }
    p.print(2,1,vocation);
    p.print(2,2,"HP");
    p.right(2,2,health);
    p.print(2,3,"AC "+std::string(profile[Armor].value));
    p.right(2,3,"Init "+std::string(profile[Initiative].value));
    if (s.first==6) {
        p.print(2,4,"Speed");
        p.right(2,4,profile[Speed].value);
    }
    p.print(2,s.stats," Stats ",amber);
    p.right(2,s.stats," Save ",amber);
    for (int i=0;i<6;++i) {
        int y=s.stats+1+i;
        p.print(2,y,shortName[i]);
        p.print(w/2-3,y,score(i));
        p.print(w/2+1,y,modifier(i),silver);
        p.right(2,y,profile[i].value.substr(0,2));
    }
    if (s.status) {
        int y=s.status;
        p.frame(y,y+s.count+1,"Status");
        for (int i=0;i<s.count;++i) {
            auto& trait=profile[Passive+i];
            Text label=trait.label;
            if (i==0) label="Passive";
            if (i==1) label="Hit dice";
            if (i==2 && w<21) label="Wind";
            if (i==3 && w<22) label="Surge";
            if (i==4 && w<19) label="Effects";
            p.print(2,y+1+i,label);
            p.right(2,y+1+i,trait.value,i==3?spent:ivory);
        }
    }
    if (s.equipment) {
        p.frame(s.equipment,s.equipment+4,"Equipped");
        for (int i=0;i<3;++i) p.print(2,s.equipment+1+i,pack[i].label);
    }
    p.frame(s.menu,s.menu+2,"Menu");
    p.button(w>=20?2:1,s.menu+1,"K Skills",'k');
    p.button(w-7,s.menu+1,"P Pack",'p');
}

void ledger(const Window& p) {
    int w=p.box.w,h=p.box.h;
    p.frame(0,h-1);
    p.print(2,0," "+std::string(hero)+" ",amber);
    p.right(2,0," "+std::string(vocation)+" ",amber);
    p.print(2,1,"HP "+health);
    p.print(w/2-3,1,"AC "+std::string(profile[Armor].value));
    p.right(2,1,"Init "+std::string(profile[Initiative].value));
    int y=h==7?3:2;
    if (h==7) p.rule(2);
    for (int i=0;i<6;++i) {
        int x=1+(2*i+1)*(w-2)/12-2;
        p.print(x+1,y,shortName[i],silver);
        p.print(x,y+1,score(i));
        p.print(x+3,y+1,modifier(i));
    }
    if (h==7) {
        p.print(2,5,"Speed "+std::string(profile[Speed].value));
        if (w>=52) p.print(16,5,"Passive "+std::string(profile[Passive].value));
        p.button(w-19,5,"K Skills",'k',amber);
        p.button(w-9,5,"P Pack",'p',amber);
    }
}

struct Table {
    Box box;
    int top,first,visible;
    Table(const Companion& c,int w,int h) {
        int width=std::min(60,w);
        box={(w-width)/2,0,width,h};
        top=h>=27?8:7;
        int count=fieldCount(c.page);
        visible=std::min(count,h-top-5);
        first=std::clamp(c.selected[c.page]-visible/2,0,count-visible);
    }
};
} // namespace

bool inFolio(int height,int row) {
    Stack s(height);
    return row<s.first || (row>=s.stats && row<s.stats+8) ||
           (s.status && row>=s.status && row<s.status+s.count+2) ||
           (s.equipment && row>=s.equipment && row<s.equipment+5) || row>=s.menu;
}

void guide(Screen& out,Color bg,bool rich) {
    constexpr Text lines[]={
        "5 6 7   Folio / Ledger / Veil",
        "M / B   Panel / background",
        "I       Open or close full sheet",
        "K / P   Skills / pack",
        "Sheet",
        "1 2 3   Profile / skills / pack",
        "Arrows  Up/down rows, left/right tabs",
        "Click   Read a row or choose a tab",
        "Map",
        "Z       Wide or detailed map",
        "1 3 4   Glyph / Hybrid / footprint",
        "Tab / T Swap styles / Glyph density",
        "G [ ] H Visit / back / next / start",
        "D E Y N Time / weather / season / rain",
        "Click   Inspect, arrows pan, C center",
        "Space   Pause     ? Back     Q Quit"
    };
    int width=std::min(46,out.cols);
    int height=std::size(lines)+2;
    Window p{out,{(out.cols-width)/2,(out.rows-height)/2,width,height},rich,bg};
    p.frame(0,height-1,"Controls");
    int y=1;
    for (auto line:lines) {
        if (line.size()<8) {
            p.rule(y);
            p.print(2,y," "+std::string(line)+" ",amber);
        } else {
            p.print(2,y,line.substr(0,8),amber);
            p.print(10,y,line.substr(8));
        }
        ++y;
    }
}

void panel(Screen& out,Box box,Layout layout,bool rich,Color bg) {
    Window window{out,box,rich,bg};
    if (layout==Layout::Ledger) ledger(window);
    else folio(window);
}

int fieldCount(int page) { return pages[page].count; }

void selectField(Companion& c,int col,int row,const Screen& out) {
    Table t(c,out.cols,out.rows);
    if (t.box.contains(col,row) && row>=t.top && row<t.top+t.visible)
        c.selected[c.page]=t.first+row-t.top;
}

void sheetPage(Screen& out,const Companion& c,bool rich) {
    Table t(c,out.cols,out.rows);
    Window p{out,t.box,rich,road::backgrounds[int(c.back)]};
    int w=t.box.w,h=t.box.h;
    auto& page=pages[c.page];
    int n=c.selected[c.page];
    auto& chosen=page.data[n];
    p.frame(0,2);
    p.print(2,0," "+std::string(hero)+" ",amber);
    p.right(2,0," Human / "+std::string(vocation)+" ",amber);
    p.print(2,1,"HP "+health);
    p.print(w/2-3,1,"AC "+std::string(profile[Armor].value));
    p.right(2,1,"Speed "+std::string(profile[Speed].value));

    for (int i=0;i<3;++i) {
        auto title=std::string(pages[i].title);
        if (c.page==i) title="["+title+"]";
        p.button((2*i+1)*w/6-int(title.size())/2,3,title,char('1'+i),c.page==i?amber:ivory);
    }
    int mid=w/2;
    int bottom=t.top+t.visible;
    constexpr Text headings[]={"Status","Skills","Inventory"};
    p.frame(t.top-3,bottom,headings[c.page]);
    p.print(3,t.top-2,c.page==0?"Trait":c.page==1?"Skill":"Item",silver);
    p.print(mid-1,t.top-2,page.middle,silver);
    p.right(3,t.top-2,page.end,silver);
    p.rule(t.top-1);
    for (int i=0;i<t.visible;++i) {
        int y=t.top+i,index=t.first+i;
        const auto& a=page.data[index];
        bool active=index==n;
        if (active) p.symbol(1,y,rich?U'▶':U'>',amber);
        p.print(3,y,a.label,active?amber:ivory);
        p.print(mid,y,a.context,active?amber:silver);
        p.right(3,y,a.value,active?amber:ivory);
    }
    if (t.first) p.symbol(w-3,t.top-3,rich?U'▲':U'^',amber);
    if (t.first+t.visible<page.count) p.symbol(w-3,bottom,rich?U'▼':U'v',amber);
    if (c.page==1) p.print(2,bottom," * Trained ",silver);

    // The last window reads like a line of dialogue about the selection.
    int y=bottom+1+(h-bottom>=6);
    int pad=h-y>=6?1:0;
    p.frame(y,y+2+2*pad);
    p.print(2,y," "+std::string(chosen.label)+" ",amber);
    p.right(2,y," "+std::to_string(n+1)+" / "+std::to_string(page.count)+" ",silver);
    p.print(2,y+1+pad,chosen.detail);
    int commands=y+3+2*pad;
    p.button(2,commands,"I Back",'i',amber);
    p.button(w/2-9,commands,"<",'<',amber);
    p.print(w/2-7,commands,"Page");
    p.button(w/2-2,commands,">",'>',amber);
    p.button(w/2+1,commands,"^",'^',amber);
    p.print(w/2+3,commands,"Row");
    p.button(w/2+7,commands,"v",'v',amber);
    p.button(w-10,commands,"?",'?',ivory);
    p.button(w-6,commands,"Q",'q',ivory);
}
} // namespace sheet
