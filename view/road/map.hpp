#pragma once
#include <array>
#include <string_view>
#include <stdexcept>
#include <vector>

namespace road {
constexpr int width = 80, height = 56;
struct Point {
    int x, y;
    bool operator==(Point b) const { return x==b.x && y==b.y; }
};
constexpr bool inside(Point p) {
    return p.x>=0 && p.x<width && p.y>=0 && p.y<height;
}

enum class Ground { Grass, LongGrass, Rye, Sand, River, Dirt, Rut, Paving, Poppy, Daisy };
enum class Kind { Wall, Tower, Bridge, Fence, Pine, Oak, Boulder, Sign, Arch };

struct Object {
    Kind kind;
    Point origin; // northwest corner of footprint, independent of projected height
    int w, d, rise;
    bool contains(Point p) const {
        return p.x>=origin.x && p.x<origin.x+w && p.y>=origin.y && p.y<origin.y+d;
    }
};
struct Tile {
    Ground ground;
    int level;
    int object = -1;
};
inline int offset(Point p) {
    if (!inside(p)) throw std::out_of_range("Outside survey");
    return p.y*width+p.x;
}
struct Map {
    std::array<Tile,width*height> land{};
    std::vector<Object> objects;
    std::vector<Point> course; // surveyed centre line, south to north
    Point you{};

    Tile& at(Point p) { return land[offset(p)]; }
    const Tile& at(Point p) const { return land[offset(p)]; }
    const Object* object(Point p) const {
        int index = at(p).object;
        return index < 0 ? nullptr : &objects.at(index);
    }
    bool open(Point p) const;
    void place(Object obj);
    void validate() const;
};

Map kingsRoad();
std::string_view name(Ground g);
std::string_view name(Kind k);
} // namespace road
