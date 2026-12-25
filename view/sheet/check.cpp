#include "companion.hpp"
#include <clocale>
#include <cwchar>
#include <iostream>
#include <stdexcept>

namespace {
using namespace lab;
using namespace sheet;
constexpr Caps rgb{true,Depth::RGB}, ascii{false,Depth::Mono};
void check(bool ok,const char* what) {
    if (!ok) throw std::runtime_error(what);
}
std::string text(const Screen& s) {
    std::string output;
    for (auto c:s.cells) output+=c.glyph<128?char(c.glyph):' ';
    return output;
}

void click(Companion& c,const Screen& s,int x,int y) {
    char k=s.hit(x,y);
    if (k) c.key(k,rgb);
    else c.click(x,y,s,rgb);
}

void buttons(const Screen& s) {
    for (auto b:s.buttons) {
        check(b.x>=0 && b.y>=0 && b.x+b.length<=s.cols && b.y<s.rows,"control clipped");
        for (int i=0;i<b.length;++i)
            check(s.hit(b.x+i,b.y)==b.key,"controls overlap");
    }
}

void mapFrames() {
    int count=0;
    Companion c;
    c.panels[2]=true;
    for (int i=0;i<=village::last;++i) {
        c.seek(i);
        for (char style:{'1','3','4'}) {
            c.key(style,rgb);
            for (char layout:{'5','6','7'}) {
                c.key(layout,rgb);
                for (bool wide:{false,true}) {
                    c.wide=wide;
                    for (Point size:{Point{42,18},Point{54,37},Point{68,37},Point{82,38}}) {
                        LayoutView view(c,size.x,size.y);
                        auto s=c.frame(rgb,size.x,size.y);
                        buttons(s);
                        auto you=c.map.you;
                        check(view.shows(you) && s.at(view.col(you.x),view.row(you.y)).glyph=='@',
                              "marker hidden");
                        check(view.panel.contains(view.panel.x,view.panel.y),"no panel");
                        check(c.step==i && !c.focus && c.style==road::Style(style-'1'),"visit lost");
                        auto labels=text(s);
                        for (auto word:{"Aldric Vale","32 / 38","AC 17","STR","CHA","I Sheet"})
                            check(labels.find(word)!=std::string::npos,"missing character data");
                        for (auto cell:s.cells) check(wcwidth(cell.glyph)==1,"wrong glyph width");
                        ++count;
                    }
                }
            }
        }
    }
    std::cout<<count<<" visit frames passed across views, layouts, scales and pane sizes\n";
}

void panels() {
    // Check each width and height around the responsive breakpoints.
    for (int w=42;w<=85;++w) for (int h=18;h<=40;++h) {
        for (auto layout:{Layout::Folio,Layout::Ledger,Layout::Veil}) {
            Companion c;
            c.layout=layout;
            c.panels[2]=true;
            LayoutView view(c,w,h);
            auto b=view.panel;
            Screen s(w,h,clear);
            check(b.x>=0 && b.y>=1 && b.x+b.w<=w && b.y+b.h<=h-2,"panel clipped");
            panel(s,b,layout,true);
            buttons(s);
            auto labels=text(s);
            if (layout==Layout::Folio && b.h>=26) {
                check(labels.find("Wind ")!=std::string::npos && labels.find("Surge ")!=std::string::npos,
                      "resource names clipped");
                check(labels.find("K Skills ")!=std::string::npos,"panel actions overlap");
            }
        }
    }
}

void pages() {
    Companion c;
    int count=0;
    c.key('i',rgb);
    for (char page:{'1','2','3'}) {
        c.key(page,rgb);
        for (int i=0;i<fieldCount(c.page);++i) {
            for (auto size:{Point{42,18},Point{54,26},Point{68,37},Point{100,48}}) {
                auto s=c.frame(rgb,size.x,size.y);
                buttons(s);
                auto label=std::to_string(i+1)+" / "+std::to_string(fieldCount(c.page));
                check(text(s).find(label)!=std::string::npos,"row index missing");
                check(c.selected[c.page]==i,"lost cursor");
                auto plain=c.frame(ascii,size.x,size.y);
                for (auto cell:plain.cells) check(cell.glyph<128,"Unicode in fallback");
                ++count;
            }
            c.key('v',rgb);
        }
        check(c.selected[c.page]==0,"cursor did not wrap");
        c.key('^',rgb);
        check(c.selected[c.page]==fieldCount(c.page)-1,"reverse wrap");
    }
    auto s=c.frame(rgb,54,37);
    click(c,s,27,3);
    check(c.page==1 && c.selected[1]==17,"tab click lost skill position");
    click(c,c.frame(rgb,54,37),8,11);
    check(c.selected[1]==3 && text(c.frame(rgb,54,37)).find("Climbing")!=std::string::npos,
          "mouse did not inspect Athletics");
    c.key('>',rgb);
    check(c.page==2 && c.selected[2]==14,"pack selection lost");
    check(text(c.frame(rgb,42,18)).find("Coin purse")!=std::string::npos,"pack item missing");
    c.key('i',rgb);
    check(!c.reading,"sheet did not close");
    for (auto k:{'i','k','p'}) {
        c.key(k,rgb);
        check(c.reading && c.page==(k=='k'?1:2),"sheet shortcut");
        c.key('i',rgb);
    }
    std::cout<<count<<" sheet positions passed with RGB and ASCII\n";
}

void windows() {
    Companion c;
    c.key('3',rgb);
    c.panels[2]=true;
    for (auto size:{Point{42,18},Point{54,37},Point{68,37}}) {
        for (char layout:{'5','6','7'}) {
            c.key(layout,rgb);
            auto w=size.x,h=size.y;
            LayoutView view(c,w,h);
            auto b=view.panel;
            auto s=c.frame(rgb,w,h);
            check(s.at(b.x,b.y).glyph==U'╭' && s.at(b.x+b.w-1,b.y+b.h-1).glyph==U'╯',
                  "broken character window");
            for (int y=0;y<b.h;++y) for (int x=0;x<b.w;++x) {
                if (layout=='7' && !inFolio(b.h,y)) continue;
                check(s.at(b.x+x,b.y+y).bg==clear,"opaque menu cell");
            }
            check(paint(s,nullptr,Depth::RGB).find("\033[49m")!=std::string::npos,
                  "terminal background never restored after terrain");
            c.key('i',rgb);
            for (char page:{'1','2','3'}) {
                c.key(page,rgb);
                auto sheet=c.frame(rgb,w,h);
                int pointers=0;
                for (auto cell:sheet.cells) {
                    check(cell.bg==clear && wcwidth(cell.glyph)==1,"opaque or wide sheet cell");
                    pointers+=cell.glyph==U'▶';
                }
                check(pointers==1,"missing or duplicate pointer");
                check(paint(sheet,&s,Depth::RGB).find("[48;")==std::string::npos,
                      "sheet painted a background");
                for (auto back:{road::Back::Midnight,road::Back::Black,road::Back::Terminal}) {
                    c.key('b',rgb);
                    auto changed=c.frame(rgb,w,h);
                    for (auto cell:changed.cells)
                        check(cell.bg==road::backgrounds[int(back)],"sheet ignored background setting");
                }
            }
            c.key('i',rgb);
            check(c.frame(rgb,w,h).cells==s.cells,"reading changed map or panel");
        }
    }
    auto veil=c.frame(rgb,54,37);
    auto box=LayoutView(c,54,37).panel;
    c.key('m',rgb);
    auto underneath=c.frame(rgb,54,37);
    c.key('m',rgb);
    int gap=box.y+6;
    check(!inFolio(box.h,6) && veil.at(40,gap)==underneath.at(40,gap),"gap covered scenery");
    click(c,veil,40,gap);
    check(c.focus && !c.reading,"gap swallowed inspection");
    std::cout<<"Window borders, transparency, selection and background controls passed\n";
}

void visit() {
    Companion c;
    for (char k:std::string("3ng")) c.key(k,rgb);
    for (int i=0;i<12;++i) c.advance();
    auto before=c.frame(rgb,54,37);
    c.key('i',rgb);
    for (int i=0;i<30;++i) c.advance();
    c.key('i',rgb);
    check(c.playing && c.frame(rgb,54,37).cells==before.cells,"reading moved the walk");
    for (char k:std::string("67mm5zz")) c.key(k,rgb);
    check(c.frame(rgb,54,37).cells==before.cells,"layout changed visit");
    for (int i=0;i<150;++i) c.advance();
    check(c.step==village::last && !c.playing,"walk did not finish");
    c.key('?',rgb);
    check(text(c.frame(rgb,42,18)).find("Controls")!=std::string::npos,"help missing");
    c.key('?',rgb);
    check(text(c.frame(rgb,20,12)).find("Resize")!=std::string::npos,"resize warning");
    for (auto k:{'5','6','7'}) {
        c.key(k,rgb);
        c.panels[int(c.layout)]=true;
        auto plain=c.frame(ascii,54,37);
        for (auto cell:plain.cells) check(cell.glyph<128,"fallback map not ASCII");
        check(text(plain).find("ASCII fallback")!=std::string::npos,"missing fallback notice");
    }
}

void inspection() {
    for (char layout:{'5','6','7'}) for (char style:{'1','3','4'}) for (bool wide:{false,true}) {
        Companion c;
        c.key(layout,rgb);
        c.panels[2]=true;
        c.key(style,rgb);
        c.wide=wide;
        LayoutView view(c,68,37);
        auto s=c.frame(rgb,68,37);
        click(c,s,view.col(40),view.row(30));
        check(c.focus && *c.focus==Point{40,30},"door missing");
        for (char k:std::string("z5674")) {
            c.key(k,rgb);
            LayoutView moved(c,42,18);
            auto now=c.frame(rgb,42,18);
            check(now.at(moved.col(40),moved.row(30)).glyph=='X',"selection moved");
            check(text(now).find("Copper Finch   /   Door")!=std::string::npos,"door name missing");
        }
        c.key(layout,rgb);
        c.key(style,rgb);
        c.wide=wide;
        c.seek(village::fireside);
        LayoutView room(c,68,37);
        auto interior=c.frame(rgb,68,37);
        click(c,interior,room.col(32),room.row(14));
        check(c.focus && *c.focus==village::flue,"hearth missing");
        auto chosen=c.frame(rgb,68,37);
        auto b=LayoutView(c,68,37).panel;
        click(c,chosen,b.x+3,b.y+1);
        check(c.reading && c.page==0 && c.focus==village::flue,"panel click hit map");
        c.key('i',rgb);
        check(c.frame(rgb,68,37).cells==chosen.cells,"return from sheet");
    }
    Companion c;
    c.key('7',rgb);
    c.focus=Point{60,20};
    auto s=c.frame(rgb,54,37);
    c.key('m',rgb);
    auto overlay=c.frame(rgb,54,37);
    LayoutView view(c,54,37);
    check(view.panel.x==0,"Veil obscures right-hand focus");
    for (int j=1;j<35;++j) for (int i=0;i<54;++i)
        if (!view.panel.contains(i,j)) check(s.at(i,j)==overlay.at(i,j),"overlay moved scene");
}
} // namespace

int main() try {
    std::setlocale(LC_CTYPE,"C.UTF-8");
    panels();
    pages();
    windows();
    visit();
    inspection();
    mapFrames();
    std::cout<<"Panel bounds, help, picking, resume and fallback passed\n";
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
