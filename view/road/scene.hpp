#pragma once
#include "map.hpp"
#include "../lab/screen.hpp"

namespace road {
using lab::Color;
enum class Weather { Clear, Rain, Fog, Snow, Wind, Overcast };
enum class Season { Summer, Autumn, Winter, Spring };
struct Conditions {
    static constexpr unsigned quarter=64, day=4*quarter;
    unsigned time=0; // presentation clock, starting at noon
    Weather weather=Weather::Clear;
    Season season=Season::Summer;
    bool cycling=false;
    bool key(char k);
    std::string timeLabel() const;
};

enum class Detail { Soil, Ripple, Grass, Bloom, Rail, Board, Crown, Trunk, Stone,
                    Brick, Merlon, Window, Door, Beam, Flag, Marker, Branch };

struct Pixel {
    Color color;
    Detail detail;
    Point source; // ground parcel or object footprint behind this mark
    Color behind = 0; // last surface covered, including other trees
    unsigned twigs = 0; // 2 by 2 coverage for bare oak branches
    bool raised() const { return detail>=Detail::Rail; }
};

enum Side : unsigned { North=1, East=2, South=4, West=8 };
enum class Boundary { None, Field, Step, Road, Bank, Structure, Canopy };
struct Layers {
    Color ground = 0;
    unsigned shade = 0; // cumulative cast shadow in percent
    unsigned sides = 0; // sides of this projected parcel owning a contour
    Boundary boundary = Boundary::None;
};
struct Scene {
    std::array<Pixel,width*height> image{};
    std::array<Layers,width*height> layers{};
    const Layers& layer(Point p) const { return layers[offset(p)]; }
    const Pixel& at(Point p) const { return image[offset(p)]; }
};

Scene project(const Map& map, unsigned tick, bool castShadows=true, Conditions sky={});
Color tint(Color from, Color to, int percent);
} // namespace road
