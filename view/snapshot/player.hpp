#pragma once
#include "../menus/reader.hpp"
#include "../lab/terminal.hpp"
#include <treedale.h>
#include <optional>

namespace player {
constexpr int width=TD_BOARD_WIDTH,height=TD_BOARD_HEIGHT;
struct Position {
    int x,y; // Engine squares are one-based.
    int index() const { return (y-1)*width+x-1; }
    bool operator==(Position p) const { return x==p.x && y==p.y; }
};
struct Square {
    char surface='?';
    std::string appearance;
};
struct Board {
    Position from;
    int round;
    std::array<Square,width*height> squares;
    const Square& at(Position p) const { return squares.at(p.index()); }
};
struct Area {
    std::string name;
    std::vector<std::string> routes;
};
// A disclosure belongs to this observation only. Its ordinal distinguishes
// repeated labels, including two things in the same square.
constexpr int areaOnly=width*height, maxMarks=64;
static_assert(areaOnly<=UINT8_MAX);
struct Mark {
    uint8_t square=areaOnly;
    bool entrance=false;
    char label[25]{};
};
struct Snapshot {
    std::string place;
    menus::Card card;
    std::optional<Board> board;
    Area area;
    std::vector<Mark> marks;
};
Snapshot decode(std::string_view);
Snapshot load(const char* path);

struct Grid {
    int x,y,w,h;
    Grid(int cols,int rows);
    std::optional<Position> pick(int col,int row) const;
};
enum class Style { Ink, Glyph, Hybrid, Survey };
class Viewer final : public lab::TerminalApp {
    const std::string place;
    const std::optional<Board> board;
    const Area area;
    const std::vector<Mark> marks;
    menus::Reader reader;
    Style style=Style::Hybrid;
    std::optional<Position> focus;
    int selected=-1;
    void inspect(std::optional<Position>);
public:
    explicit Viewer(Snapshot);
    void advance() override;
    void key(char,lab::Caps) override;
    void click(int,int,const lab::Screen&,lab::Caps) override;
    lab::Screen frame(lab::Caps,int,int) const override;
};
} // namespace player
