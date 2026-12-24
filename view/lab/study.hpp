#pragma once
#include "terminal.hpp"

namespace lab {
enum class Mode { Text, Dots, Blocks, Mixed };
enum class Light { Dusk, Moon, Day, Flat };

struct Study : TerminalApp {
    Mode mode = Mode::Mixed;
    Mode previous = Mode::Text;
    Light light = Light::Dusk;
    bool bare = false, square = false, zoom = false;
    Screen frame(Caps caps, int cols, int rows) const override;
    void select(Mode next);
    void key(char k, Caps caps) override;
};

struct Projection {
    int cols, rows;
    double dx, dy;
    Projection(const Study& s, int w, int h);
    double x(double col) const { return (col-cols*.5)*dx; }
    double y(double row) const { return (row-rows*.5)*dy; }
    int col(double x) const { return int(cols*.5+x/dx); }
    int row(double y) const { return int(rows*.5+y/dy); }
};

void landscape(Screen& out, const Study& s, const Projection& p, int left, int top);
Screen render(const Study& s, Caps caps, int cols, int rows);
} // namespace lab
