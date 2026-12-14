#pragma once
// The day's light around the clock (docs/LIGHTING.md): from 8:00 to 18:00 the weather's own, as Assetto Corsa draws it;
// past them the sun carried on along the track's path, the weather's low-sun colours going into the night's and out
// of it again, a moon opposite the sun and stars.

#include "openac/formats/ac/track.h"
#include "openac/formats/ac/weather.h"
#include "openac/render/forward.h"

namespace openac::light {

namespace gr = gt3r::render;

// The sun's angle (race.ini SUN_ANGLE's degrees) at a time of day (hours since midnight, taken around the day): AC's 16
// degrees an hour from 8:00 (-80) to 18:00 (80), and the rest of the circle, 200 degrees, evenly over the 14 hours
// from 18:00 to 8:00 (the sun sets at 90, about 18:42, and rises at 270, about 7:18).
float sun_angle_at(float hours);
// The time of day (8 to 18) for a sun angle within AC's -80..80.
float hours_at(float sun_angle);
// A time taken around the day, into 0 <= hours < 24.
float day_hours(float hours);

// How the night looks (display space): its colours under a clear sky and an overcast one (between them by how strong
// the weather's low sun is: 3_clear's 40 and more is clear, the overcast's 0 is overcast; fog counts as cloud), each
// times its tint; how far below the horizon the sun is when it is full night; the moon's light on a clear night.
struct NightLook {
    float ambient_clear = 0.16f, ambient_overcast = 0.10f;
    float horizon_clear = 0.05f, horizon_overcast = 0.06f;
    float overhead_clear = 0.012f, overhead_overcast = 0.035f;
    gr::Vec3 tint_clear{0.7f, 0.9f, 1.4f}, tint_overcast{0.9f, 0.95f, 1.1f};
    float full_night = 12;              // degrees below the horizon
    gr::Vec3 moon{0.45f, 0.53f, 0.72f}; // its light under a clear sky
    float stars = 0.7f;                 // their brightness on a clear night
};

// What lights the scene at `hours` (display space, as ac::weather_light gives it; the caller turns it to linear light
// after, as for any weather). From 8:00 to 18:00 (the sun above the horizon) exactly the weather's at the sun's
// height; with the sun below it, its low-sun colours going towards the night's, the sun's light gone 2 degrees down
// and the moon's (opposite it) taking its place in `sun`.
render::Lighting day_light(const ac::Weather& weather, const ac::SunPath& path, float hours, const NightLook& night = {});

// The sun's height at `hours`, degrees.
float sun_elevation(const ac::SunPath& path, float hours);
// When the sun rises and sets on `path` (hours, the elevation crossing 0; on the game's paths about 7:18 and 18:42
// whatever their pitch and heading).
struct Daylight {
    float rise = 0, set = 24;
};
Daylight daylight(const ac::SunPath& path = {});
// The share of night at a sun height (degrees): 0 with the sun up, 1 from `full_night` below.
float night_share(float elevation, float full_night = 12);

} // namespace openac::light
