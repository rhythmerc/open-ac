#pragma once
// The daytime sky simulated (docs/LIGHTING.md "The simulated sky"): the sun's light scattered by the air, by its haze and
// again and again, less what the ozone takes, worked out once for every height of the sun into a table the sky is drawn
// from with one read a pixel. After Bruneton and Neyret ("Precomputed Atmospheric Scattering", 2008: the air's numbers,
// the haze's part kept apart so its glare about the sun stays sharp) and Hillaire ("A Scalable and Production Ready Sky
// and Atmosphere Rendering Technique", 2020: light scattered many times from one small table). The code is our own.

#include "openac/render/forward.h"

#include <vector>

namespace openac::light {

namespace gr = gt3r::render;

// The table: kAcross by kUp by kSuns texels, across the angle from the sun around the horizon, up the sky and through the
// sun's heights, each four floats: the light but for the haze's straight from the sun (rgb), and that (a: its red,
// before its phase). Each sun height's are over their own mean brightness (the geometric mean of the sky's), so one
// level fits them all.
class Atmosphere {
public:
    static constexpr int kAcross = 32, kUp = 32, kSuns = 48;
    static constexpr float kHaze = 0.8f; // how far forwards the haze throws light (Henyey and Greenstein's g)
    Atmosphere();
    const std::vector<float>& table() const { return table_; }
    // Where the sun's height (its sine) is in the table, 0 to 1 (the texels' middles at (i + 0.5) / kSuns).
    static float sun_at(float height);
    // The haze's colour for that sun, its red 1.
    gr::Vec3 haze_colour(float sun_height) const;
    // The sky towards a height (its sine, 0 and below: the horizon) at `around` (the cosine of the angle from the sun
    // around the horizon), in linear light, over its mean brightness: what the shader draws, before its level.
    gr::Vec3 sky(float sun_height, float height, float around) const;
    // How much of the sunlight comes through the air from a height (its sine) down to the ground.
    gr::Vec3 sunlight(float sun_height) const;

private:
    std::vector<float> table_, haze_;
};

// The one the sky is drawn from (made the first time it is asked for: some tens of milliseconds).
const Atmosphere& atmosphere();

// A clear day's sky simulated: the sky, the haze far things go into and the light on the clouds take their colours from
// the air's, as bright on the whole as the weather has them. As far as the weather is clear (its sun strong: none under an
// overcast or a fog: `clear`, 1 to 0, and the sky's fog) and it is day (its going into the night's colours left as they are). Before the colours are decoded.
void simulate_sky(render::Lighting& light, float clear);

} // namespace openac::light
