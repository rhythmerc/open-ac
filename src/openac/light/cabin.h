#pragma once
// The light inside the cars by day (docs/LIGHTING.md "Cabins"): under a roof little sky is seen, and what lights a cabin
// in the sun is the sunlight thrown back by the road about the car and by the cabin itself. Assetto Corsa has none of
// it: ours, behind light::Look::cabin_bounce, in linear light alone.

#include "openac/render/forward.h"
#include "openac/render/rain_drops.h"

namespace openac::light {

// How much of the road about a car at `at`, facing `ahead`, lies under the open sky: 0 all under a roof (a tunnel, a
// bridge) to 1 none, from the heights of what is over it (`cover`'s grid, as the rain's shelter; none there: 1). What
// stands beside the road hides none. (Not by rays to the sun against the collision: tracks have walls of it nobody
// sees, tens of metres high.)
float open_road(const render::RainDrops& cover, const gt3r::render::Vec3& at, const gt3r::render::Vec3& ahead);

// render::Lighting::cabin_bounce under `light` (its sun as the clouds and the rain leave it), `open` of the road about
// the car under the sky.
gt3r::render::Vec3 cabin_bounce(const render::Lighting& light, float open);

// render::Lighting::ground_light under `light`: what the ground and the walls under the open sky throw back, `share` of the
// light on them.
gt3r::render::Vec3 ground_light(const render::Lighting& light, float share);

// render::Lighting::cabin_ambient by the share of night (light::night_share): all of the ambient light by day, as AC has
// it; by night, ours, 0.55 (a cabin darker than the street about it).
float cabin_ambient(float night);

} // namespace openac::light
