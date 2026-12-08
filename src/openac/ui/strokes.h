#pragma once
// Lines, discs and bars for elements that draw their own shapes (<hud-map>, <start-map>): SDL's geometry has no
// antialiasing, so each has a soft edge outside it.

#include <RmlUi/Core/Mesh.h>

#include <vector>

namespace openac::ui {

using Colour = Rml::ColourbPremultiplied;

constexpr float kFeather = 1; // the soft edge, target pixels

Rml::Vector2f unit(Rml::Vector2f v); // (0, 0) for one of no length

// A line `width` wide through `pts` (closed: round to the first again), mitred at its corners, with a soft edge of
// `feather` outside it.
void stroke(Rml::Mesh& m, const std::vector<Rml::Vector2f>& pts, bool closed, float width, float feather, Colour c);
// A disc of `radius` with a soft edge.
void disc(Rml::Mesh& m, Rml::Vector2f at, float radius, float feather, Colour c);
// A rectangle `along` long in the direction `u` and `across` wide, about `at`, with a soft edge along its sides.
void bar(Rml::Mesh& m, Rml::Vector2f at, Rml::Vector2f u, float along, float across, float feather, Colour c);

} // namespace openac::ui
