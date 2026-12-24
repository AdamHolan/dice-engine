#pragma once
#include "scene.hpp"

namespace road {
inline constexpr std::string_view weatherNames[]={"Clear","Rain","Fog","Snow","Wind","Overcast"};
inline constexpr std::string_view seasonNames[]={"Summer","Autumn","Winter","Spring"};

// Weights for the same instant are shared by the terrain, silhouettes and ink.
struct Light {
    Conditions sky;
    int dusk=0, night=0, dawn=0, cloud=0;
    explicit Light(Conditions conditions);
    Color surface(Color color, Detail detail, Ground ground, Point p) const;
    lab::Cell air(lab::Cell cell, const Pixel& mark, Point p, unsigned tick, bool glyph) const;
};
} // namespace road
