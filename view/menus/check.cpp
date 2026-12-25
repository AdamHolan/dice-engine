#include "study.hpp"
#include <clocale>
#include <cwchar>
#include <iostream>
#include <stdexcept>

namespace {
using namespace lab;
using namespace menus;
using sheet::LayoutView;
constexpr Caps rgb{true,Depth::RGB},plain{false,Depth::Mono};

void check(bool ok,const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
std::string inspect(const Screen& s,bool ascii=false) {
    std::string out;
    for (auto cell:s.cells) {
        check(cell.fg==white && cell.bg==clear,"extra ink or background");
        check(wcwidth(cell.glyph)==1 && (!ascii || cell.glyph<128),"invalid width or fallback");
        out+=cell.glyph<128 ? char(cell.glyph):' ';
    }
    for (auto b:s.buttons) {
        check(b.x>=0 && b.x+b.length<=s.cols && b.y>=0 && b.y<s.rows,"clipped control");
        for (int x=b.x;x<b.x+b.length;++x) check(s.hit(x,b.y)==b.key,"overlapping controls");
    }
    return out;
}
void click(Study& c,const Screen& s,int x,int y) {
    if (auto k=s.hit(x,y)) c.key(k,rgb);
    else c.click(x,y,s,rgb);
}
void visits() {
    Study c;
    int frames=0;
    for (int step=0;step<=village::last;++step) {
        c.seek(step);
        for (bool wide:{false,true}) for (auto size:{road::Point{42,18},road::Point{54,37},road::Point{68,37}}) {
            int w=size.x,h=size.y;
            c.wide=wide;
            LayoutView view(c,w,h);
            Screen map(w,h,clear);
            c.drawMap(map,road::Style::Glyph);
            for (auto& cell:map.cells) cell={cell.glyph,white,clear};
            for (char k:{'5','6','7'}) {
                c.key(k,rgb);
                auto s=c.frame(rgb,w,h);
                auto text=inspect(s);
                check(text.find("Pocket")==text.npos && text.find("Help")==text.npos,"study controls visible");
                check((k=='7')==(s.cells==map.cells),"Record should leave map intact");
                check((k!='7')==(text.find("HP 32/38")!=text.npos),"health");
                if (k=='6') check(text.find(c.plan.indoors?"Copper Finch":"Emberford")!=text.npos,"location");
                auto p=c.map.you;
                int x=view.col(p.x),y=view.row(p.y);
                check(view.shows(p) && s.at(x,y).glyph=='@',"marker hidden");
                click(c,s,x,y);
                check(c.menu.reading && c.menu.page==0,"status from marker");
                c.key('s',rgb);
                check(s.cells==c.frame(rgb,w,h).cells,"opening changed map");
                ++frames;
            }
        }
    }
    std::cout<<frames<<" visit frames passed, including marker clicks and return\n";
}

void rows() {
    int cases=0;
    for (auto caps:{rgb,plain}) for (char mode:{'5','6','7'}) {
        Study c;
        c.key(mode,caps);
        for (int page=0;page<3;++page) {
            c.key(subjectKeys[page],caps);
            for (int i=0;i<c.menu.card.count(page);++i) {
                Entry e{page,i};
                check(c.menu.current()==e,"navigation");
                auto& field=c.menu.card.field(e);
                for (auto size:{road::Point{42,18},road::Point{54,37},road::Point{82,38}}) {
                    int w=size.x,h=size.y;
                    for (bool detail:{false,true}) {
                        auto s=c.frame(caps,w,h);
                        auto text=inspect(s,!rich(caps));
                        List list(c.menu,w,h);
                        auto b=list.box;
                        int y=list.y(i);
                        check(b.contains(b.x,y) && s.at(b.x,y).glyph==(rich(caps)?U'▶':U'>'),"lost cursor");
                        check(text.substr(y*w+b.x+2,field.label.size())==field.label,"row label");
                        check(text.find("Conditions")==text.npos,"empty condition");
                        check((text.find(field.detail)!=text.npos)==detail,"detail visibility");
                        if (page==2) {
                            auto line=text.substr(y*w+b.x,b.w);
                            check(line.find(field.context)==line.npos,"location in inventory list");
                            int column=std::min(18,b.w-8);
                            check(line.substr(column,field.value.size())==field.value,"inventory value");
                            if (detail) check(text.substr((h-3)*w,w).find(field.context)!=text.npos,
                                              "missing carry location");
                        }
                        click(c,s,b.x+2,y);
                        check(c.menu.detail!=detail && c.menu.current()==e,"detail click");
                        ++cases;
                    }
                }
                c.key('v',caps);
            }
            check(c.menu.current()==Entry{page,0},"wrap");
            c.key(subjectKeys[page],caps);
            check(!c.menu.reading,"repeat to close");
        }
    }
    std::cout<<cases<<" row and detail cases passed in ink and ASCII\n";
}

void toggles() {
    for (auto size:{road::Point{42,18},road::Point{54,37},road::Point{82,38}}) {
        Study c;
        auto key=[&](char k){ c.key(k,rgb); };
        auto frame=[&](){ return c.frame(rgb,size.x,size.y); };
        key('3'); key('n'); key(']'); key(']'); key(']');
        for (char mode:{'5','6','7'}) {
            key(mode);
            auto map=frame();
            key('s');
            auto anchor=List(c.menu,size.x,size.y).box;
            for (int i=0;i<3;++i) {
                char k="ski"[i];
                check(c.menu.reading && c.menu.page==i && !c.menu.detail,"direct subject switch");
                key('v'); key('\r');
                auto b=List(c.menu,size.x,size.y).box;
                check(b.x==anchor.x && b.y==anchor.y,"moving subject selector");
                auto s=frame();
                if (mode!='5') {
                    inspect(s);
                    key(mode=='6'?'7':'6');
                    check(s.cells==frame().cells,"Line and Record sheets differ");
                    key(mode);
                }
                key(k);
                check(!c.menu.reading && !c.menu.detail && frame().cells==map.cells,"close from detail");
                key(k);
                check(c.menu.selected[i]==1 && c.menu.reading && !c.menu.detail,"reopen at selection");
                key('^');
                key('\r');
                key("kis"[i]);
            }
            auto s=frame();
            auto choice=std::find_if(s.buttons.begin(),s.buttons.end(),[](auto b){return b.key=='s';});
            check(choice!=s.buttons.end(),"missing status choice");
            click(c,s,choice->x,choice->y);
            check(!c.menu.reading,"close from active subject");
        }
        key('w');
        check(!c.shadows,"shadow shortcut");
    }
    std::cout<<"Subject keys, focus, full-screen parity and selection memory passed\n";
}

void interaction() {
    Study c;
    auto key=[&](char k){c.key(k,rgb);};
    auto frame=[&](){return c.frame(rgb,54,37);};
    check(c.frame(rgb,41,17).buttons.empty(),"undersize");
    auto s=frame();
    click(c,s,2,2);
    s=frame();
    auto b=List(c.menu,54,37).box;
    click(c,s,b.x+1,b.y+6);
    check(c.menu.current()==Entry{0,0} && !c.menu.detail,"gap selected");
    click(c,s,b.x,b.y+7);
    check(c.menu.current()==Entry{0,6},"grouped row");
    click(c,s,5,8);
    check(c.menu.page==1,"skills button");
    key('^'); key('^'); key('\r');
    auto row=c.menu.current();
    check(c.menu.card.field(row).label=="Stealth" && c.menu.detail,"skill detail");
    key('?');
    s=frame();
    inspect(s);
    auto button=std::find_if(s.buttons.begin(),s.buttons.end(),[](auto b){return b.key=='6';});
    check(button!=s.buttons.end(),"missing Line button");
    click(c,s,button->x,button->y);
    check(!c.menu.controls && c.menu.mode==Mode::Line && c.menu.detail && c.menu.current()==row,"switch while reading");
    key('k');
    check(!c.menu.reading && inspect(frame()).find("AC 17")!=std::string::npos,"return to Line");
    key('7'); key('p'); key('^'); key('\t'); key('>');
    check(c.menu.current()==row,"page memory");
    key('6'); key('k'); key('3'); key('n'); key(']'); key(']'); key(']');
    s=frame();
    check(c.plan.indoors && c.style==road::Style::Hybrid,"inn");
    LayoutView view(c,s.cols,s.rows);
    click(c,s,view.col(village::flue.x),view.row(village::flue.y));
    check(c.focus && village::describe(c,*c.focus).find("Hearth")!=std::string::npos,"hearth");
    key('c'); key('h'); key('g');
    s=frame();
    key('i');
    for (int i=0;i<30;++i) c.advance();
    key('i');
    check(c.step==0 && frame().cells==s.cells,"reading did not hold visit");
    key('?');
    for (int i=0;i<30;++i) c.advance();
    key('?');
    check(frame().cells==s.cells,"help did not hold visit");
    for (int i=0;i<3;++i) c.advance();
    check(c.step==1,"resume");
    key('2');
    s=frame();
    check(std::any_of(s.cells.begin(),s.cells.end(),[](auto cell){return cell.fg!=white;}),"colour Glyph");
    key('1');
    inspect(frame());
    std::cout<<"Grouping, tabs, inspection, help and replay passed\n";
}
} // namespace

int main() try {
    std::setlocale(LC_CTYPE,"C.UTF-8");
    visits();
    rows();
    toggles();
    interaction();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
