#pragma once
// The tyres' grip on a wet road (docs/RAIN.md "Physics and gameplay"): a multiplier on the surface's friction from the
// road's wetness and its standing water (light::RainState), by the kind of tyre. A first, simple model: one figure for
// the whole track, no water film per wheel and no aquaplaning yet. The kinds are those Custom Shaders Patch's wiki
// documents (Tyre Types: road tyres are good on water, slicks terrible); the figures are ours, to be fitted to the game
// driven in the rain (docs/APPROACH.md).

#include <string_view>

namespace openac::sim {

struct CarSpec;

enum class TyreKind { Treaded, Semislick, Slick, Rain };

// From a compound's name (tyres.ini NAME): "Rain", "Wet" or "Intermediate"; "Semislick"; "Slick" (and "Hard", "Medium",
// "Soft" alone, a racing car's); anything else road tyres.
TyreKind tyre_kind(std::string_view name);

// The grip left, 0..1, at a road's wetness and standing water (each 0..1) for that kind of tyre; a kerb's paint
// (`kerb`) a little less.
double wet_grip(double wetness, double water, TyreKind kind, bool kerb = false);
// A car's: the lesser of its two axles' (each its own compound's), as the driver plans for it (sim/pace.h).
double wet_grip(const CarSpec& spec, double wetness, double water, bool kerb = false);

} // namespace openac::sim
