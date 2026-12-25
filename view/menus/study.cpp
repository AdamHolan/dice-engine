#include "study.hpp"
#include "../sheet/aldric.hpp"

namespace menus {
using namespace lab;
Study::Study() {
    using namespace sheet::aldric;
    panels[0]=false;
    auto& card=menu.card;
    card.name=hero;
    card.vocation=vocation;
    card.hp="HP "+std::to_string(current)+"/"+std::to_string(maximum);
    card.ac="AC "+std::string(profile[Armor].value);
    for (int page=0;page<3;++page) {
        auto fields=page==0 ? profile:page==1 ? skills:pack;
        for (int i=0;i<sheet::fieldCount(page);++i) {
            if (page==0 && i==Conditions) continue;
            auto& f=fields[i];
            Row r{std::string(f.label),std::string(f.context),std::string(f.value),std::string(f.detail)};
            r.ability=page==0 && i<Health;
            r.showContext=r.ability || page==1 || i==Passive || i==HitDice;
            r.group=page==0 ? i==Health || i==HitDice || i==Conditions+1 : page==2 && (i==5 || i==13);
            card.pages[page].push_back(std::move(r));
        }
    }
}

void Study::advance() {
    if (!menu.controls && !menu.reading) Visit::advance();
}

void Study::key(char k,Caps caps) {
    if (menu.key(k)) return;
    if (k=='\b' || k==127) k='c';
    if (k=='1' || k=='2') {
        ink=k=='1';
        Visit::key('1',caps);
    } else if (k=='w') Visit::key('s',caps);
    else if (k=='z') wide=!wide;
    else if (k!='b') Visit::key(k,caps);
}

Screen Study::frame(Caps caps,int cols,int rows) const {
    Screen out(cols,rows,clear);
    if (cols<minCols || rows<minRows) {
        out.label(0,0,"42 x 18",white,clear);
        return out;
    }
    if (!menu.controls && (!menu.reading || menu.mode==Mode::Pocket)) {
        auto art=rich(caps)?style:road::Style::Survey;
        drawMap(out,art);
        if (!rich(caps) || (ink && art==road::Style::Glyph))
            for (auto& cell:out.cells) cell={cell.glyph,white,clear};
    }
    std::string inspection;
    if (focus) {
        inspection=village::describe(*this,*focus);
        if (style!=road::Style::Survey && rich(caps)) inspection.erase(0,inspection.find("   ")+3);
    }
    sheet::LayoutView view(*this,cols,rows);
    auto p=focus.value_or(map.you);
    bool right=Box{1,1,13,4}.contains(view.col(p.x),view.row(p.y));
    draw(out,menu,rich(caps),plan.indoors?"Copper Finch":"Emberford",inspection,right,false);
    return out;
}

void Study::click(int col,int row,const Screen& s,Caps caps) {
    if (s.cols<minCols || s.rows<minRows || menu.click(col,row,s)) return;
    sheet::LayoutView v(*this,s.cols,s.rows);
    if (v.shows(map.you) && v.col(map.you.x)==col && v.row(map.you.y)==row) {
        key('s',caps);
        return;
    }
    Companion::click(col,row,s,caps);
}
} // namespace menus
