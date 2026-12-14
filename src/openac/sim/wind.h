#pragma once
// The wind (docs/PHYSICS.md "Wind"): the air's motion near the ground, which every car's wings meet (CarSim::set_wind),
// swayed by slow gusts; the clouds aloft drift with it times a plain profile factor (kWindAloft). The Enhanced weather's
// alone (docs/LIGHTING.md "The Enhanced weather"): the game's own weathers have none.

#include "openac/sim/math.h"

namespace openac::sim {

struct Wind {
    double speed = 0;    // its mean near the ground, m/s
    double heading = 60; // the way it blows towards, degrees from +z towards +x (the clouds' CloudWeather::wind_heading)
    bool gusts = true;   // its speed swayed by gust() (false: steady)
    // The air's velocity (m/s, level) `seconds` after the drive began.
    V3 at(double seconds) const;
    bool operator==(const Wind&) const = default;
};

// How much the gusts sway the wind's speed: about 1 +- kGusts, smooth (three slow waves, 6 to 37 s long, summed), the
// same at the same time in every session (the drive's physics clock, so a race's is the same however it is drawn).
inline constexpr double kGusts = 0.25;
double gust(double seconds);

// The wind at the clouds' base (a kilometre or two up) over the ground's: ours, a plain profile (docs/CLOUDS.md "Wind").
inline constexpr double kWindAloft = 2.5;

inline constexpr double kmh_of(double ms) { return ms * 3.6; }
inline constexpr double ms_of(double kmh) { return kmh / 3.6; }

} // namespace openac::sim
