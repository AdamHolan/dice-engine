#pragma once
#include "scene.hpp"

namespace road {
// The four isolated passes can be inspected without changing the art settings.
enum class Pass { Composite, Ground, Shadows, Objects, Edges };
lab::Cell isolate(const Scene& scene, Point p, Pass pass, Color bg);
lab::Cell mosaic(const Scene& scene, Point p, int strength);
lab::Cell foliage(const Scene& scene, Point p, const Pixel& mark, lab::Cell symbol);
lab::Cell flowers(const Scene& scene, Point p, const Pixel& mark, lab::Cell symbol, bool hybrid);
lab::Cell simplify(const Map& map, const Scene& scene, Point p, const Pixel& mark,
                   lab::Cell symbol, int density, bool oldFlowers);
} // namespace road
