#pragma once
#include "plan.hpp"
#include "../road/view.hpp"

namespace village {
struct Mark {
    lab::Cell cell;
    Point source;
};
struct Visit : road::View {
    Visit();
    Plan plan;
    int step=0;
    bool playing=false;
    unsigned delay=0;

    void seek(int target);
    void advance() override;
    lab::Screen frame(lab::Caps,int cols,int rows) const override;
    void key(char k,lab::Caps) override;
    void click(int col,int row,const lab::Screen&,lab::Caps) override;
};

std::string describe(const Visit&,Point);

// Camera rows always start at the first parcel of a pair.
road::Viewport viewport(int cols,int rows,Point center);
struct Drawing {
    const Visit& visit;
    road::Style mode;
    road::Light light;
    road::Scene scene;
    lab::Color bg;
    Drawing(const Visit&,road::Style);
    Mark at(Point p) const;
};
} // namespace village
