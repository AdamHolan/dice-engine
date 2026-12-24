#pragma once
#include "layers.hpp"
#include "climate.hpp"
#include "../lab/terminal.hpp"
#include <optional>
#include <utility>

namespace road {
enum class Style { Glyph, Mosaic, Hybrid, Survey };
enum class Back { Midnight, Black, Terminal };

inline constexpr lab::Color backgrounds[]={0x0b1420,0x000000,lab::clear};
inline constexpr std::string_view bgNames[]={"Midnight","Black","Terminal"};
inline constexpr std::string_view densities[]={"Sparse","Quiet","Rich"};

void toolbar(lab::Screen&,int y,Color bg,std::string_view keys,
             std::initializer_list<std::string> labels,char active=0);
void skyControls(lab::Screen&,int y,Color bg,Conditions sky);
Point plot(const Map&,const Scene&,Style,Point);

struct Viewport {
    int left, top, cols, rows, x0, y0;
    Viewport(int w,int h,Point center);
    int col(int x) const { return left+x-x0; }
    int row(int y) const { return top+(y-y0)/2; }
    bool shows(Point p) const {
        return p.x>=x0 && p.x<x0+cols && p.y>=y0 && p.y<y0+2*rows;
    }
};

struct View : lab::TerminalApp {
    explicit View(Map example=kingsRoad()) : map(std::move(example)) {}
    Map map;
    Style style=Style::Glyph, previous=Style::Hybrid;
    Back back=Back::Terminal;
    Conditions sky;
    bool path=false;
    bool oldFlowers=false, shadows=true;
    Pass pass=Pass::Composite;
    int density=0, contours=1;
    Point center{width/2,38};
    std::optional<Point> focus;

    lab::Cell sample(const Scene&,const Light&,Style,Point,Color bg) const;
    void advance() override;
    lab::Screen frame(lab::Caps caps,int cols,int rows) const override;
    void key(char k, lab::Caps caps) override;
    void click(int col,int row,const lab::Screen& screen,lab::Caps caps) override;
    void reset();
};
} // namespace road
