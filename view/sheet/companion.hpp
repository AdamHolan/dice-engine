#pragma once
#include "../village/visit.hpp"

namespace sheet {
using road::Point;
struct Box {
    int x=0,y=0,w=0,h=0;
    bool contains(int col,int row) const {
        return col>=x && col<x+w && row>=y && row<y+h;
    }
};

enum class Layout { Folio, Ledger, Veil };
struct Companion : village::Visit {
    Layout layout=Layout::Folio;
    bool panels[3]={true,true,false};
    bool wide=false, reading=false;
    int page=0;
    int selected[3]={};
    bool visible() const { return panels[int(layout)]; }
    void drawMap(lab::Screen&,road::Style) const;
    void advance() override;
    lab::Screen frame(lab::Caps,int cols,int rows) const override;
    void key(char,lab::Caps) override;
    void click(int col,int row,const lab::Screen&,lab::Caps) override;
};

// The same integer grid maps the visible mark back to its source on click.
struct LayoutView {
    Box map,panel;
    int scale,x0,y0;
    LayoutView(const Companion&,int cols,int rows);
    int col(int x) const { return map.x+(x-x0)/scale; }
    int row(int y) const { return map.y+(y-y0)/(2*scale); }
    bool shows(Point p) const {
        return p.x>=x0 && p.y>=y0 && p.x<x0+map.w*scale && p.y<y0+map.h*scale*2;
    }
    village::Mark mark(const village::Drawing&,int col,int row) const;
};

void guide(lab::Screen&,lab::Color,bool rich);
bool inFolio(int height,int row);
void panel(lab::Screen&,Box,Layout,bool rich,lab::Color bg=lab::clear);
void sheetPage(lab::Screen&,const Companion&,bool rich);
int fieldCount(int page);
void selectField(Companion&,int col,int row,const lab::Screen&);
} // namespace sheet
