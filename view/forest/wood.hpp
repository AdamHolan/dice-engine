#pragma once
#include "../road/map.hpp"

namespace forest {
using road::Map;
using road::Point;
constexpr int last=40;
enum class Sight { Unknown, Remembered, Current };
enum class Sketch { Blank, Glade, Wood, Trail, Water, Bank, Crossing };
struct Knowledge {
    Sight sight=Sight::Unknown;
    Sketch sketch=Sketch::Blank;
};
struct Observation {
    Map visible{};
    std::array<Knowledge,road::width*road::height> known{};
    std::vector<Point> fireflies;
    Knowledge at(Point p) const { return known[road::offset(p)]; }
};

// Only the disposable fixture constructs the observations.
Observation observe(int step);
} // namespace forest
