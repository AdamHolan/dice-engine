#pragma once
#include "wood.hpp"
#include "../road/view.hpp"

namespace forest {
road::Viewport viewport(int cols,int rows,Point center);

struct Walk final : road::View {
    Walk();
    int step=0;
    bool playing=false, memory=true;
    unsigned delay=0;
    std::array<Knowledge,road::width*road::height> known{};
    std::vector<Point> fireflies;

    void seek(int value);
    void advance() override;
    lab::Screen frame(lab::Caps caps,int cols,int rows) const override;
    void key(char k,lab::Caps caps) override;
    void click(int col,int row,const lab::Screen& screen,lab::Caps caps) override;
};
} // namespace forest
