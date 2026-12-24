#pragma once

#include <array>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace view {
using std::string_view;

struct Cell {
    int x, y;
    bool operator==(Cell b) const { return x == b.x && y == b.y; }
    Cell operator+(Cell b) const { return {x + b.x, y + b.y}; }
};

constexpr int side = 9;
constexpr Cell directions[] = {{1,0}, {0,1}, {-1,0}, {0,-1}};
constexpr string_view arrows = ">v<^";

struct Frame {
    Cell you;
    std::optional<Cell> scout;
};

// Only the supplied footprint is known. A link has a name, never a cell.
struct Example {
    string_view name, link;
    std::array<string_view, side> rows;
    std::array<Frame, 3> frames;

    char at(Cell c) const {
        if (c.y < 0 || c.y >= side || c.x < 0 || c.x >= side) return ' ';
        return rows[c.y][c.x];
    }

    void validate() const {
        for (auto row : rows)
            if (row.size() != side || row.find_first_not_of(" .#>v<^") != string_view::npos)
                throw std::logic_error("Invalid example row");
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                Cell c{x,y};
                auto i = arrows.find(at(c));
                if (i != string_view::npos && at(c + directions[i]) != ' ')
                    throw std::logic_error("Exit must face out");
            }
        for (auto f : frames)
            if (at(f.you) != '.' || (f.scout && (at(*f.scout) != '.' || f.you == *f.scout)))
                throw std::logic_error("Invalid actor placement");
    }
};

inline constexpr Example examples[] = {
    {"Cistern", "Lower hall", {
        "   .^.   ",
        "   ...   ",
        " ....... ",
        " .#...#. ",
        " .......>",
        " .#...#. ",
        " ....... ",
        "  ..     ",
        "  v.     ",
    }, {{{{3,6}, Cell{5,3}}, {{4,5}, Cell{6,4}}, {{4,4}, std::nullopt}}}},
    {"Clearing", "Old ford", {
        "     ^   ",
        "   ...#  ",
        "  .....  ",
        " ..#..#. ",
        "<....... ",
        "  .#.....",
        "  .....# ",
        "    ...  ",
        "     v   ",
    }, {{{{2,4}, Cell{5,2}}, {{3,4}, Cell{6,2}}, {{4,4}, std::nullopt}}}},
};

enum class Style { Plan, Tiles, Trace };
inline constexpr string_view names[] = {"Plan", "Tiles", "Trace"};
enum class Action { Plan, Tiles, Trace, Switch, Previous, Next, Distance, Idle };

struct State {
    Style style = Style::Plan;
    int scene = 0, step = 0;
    bool distance = false;

    const Example& example() const { return examples[scene]; }
    const Frame& frame() const { return example().frames[step]; }

    void apply(Action action) {
        switch (action) {
        case Action::Plan: style = Style::Plan; break;
        case Action::Tiles: style = Style::Tiles; break;
        case Action::Trace: style = Style::Trace; break;
        case Action::Switch: scene = 1 - scene; break;
        case Action::Previous: step = (step + 2) % 3; break;
        case Action::Next: step = (step + 1) % 3; break;
        case Action::Distance: distance = !distance; break;
        case Action::Idle: break;
        }
    }
};
} // namespace view
