#pragma once
#include "../road/map.hpp"

namespace village {
using road::Point;
struct House {
    std::string_view name;
    int x, north, span, south, rise;
    int middle() const { return x+span/2; }
    bool covers(Point p) const {
        return p.x>=x && p.x<x+span && p.y>=north && p.y<south+2;
    }
};

inline constexpr House houses[]={
    {"Copper Finch",27,12,27,30,6},
    {"Bakery",6,16,17,26,4},
    {"Dye house",58,18,17,28,4}
};
inline constexpr auto& inn=houses[0];
inline constexpr Point flue{32,14};
inline constexpr int threshold=6, fireside=17, last=2*fireside;

// Each terminal cell represents a pair of parcels in the village plan.
enum class Part { Street, Covered, Wall, Pane, Door, Boards, Rug, Hearth, Bar, Table, Stool, Chimney };
struct Plan {
    bool indoors=false;
    std::array<Part,road::width*road::height/2> cells{};
    static int index(Point p) {
        if (!road::inside(p)) throw std::out_of_range("Outside village");
        return p.y/2*road::width+p.x;
    }
    Part& at(Point p) { return cells[index(p)]; }
    Part at(Point p) const { return cells[index(p)]; }
};
enum class Memory { Ground, House, Bridge, Water, Lane };
Memory remembered(const road::Map&,Point p);
std::string_view name(Memory);
const House* lot(Point p);
std::string_view name(Part part);
road::Map street();
Plan observe(road::Map&,int step);
} // namespace village
