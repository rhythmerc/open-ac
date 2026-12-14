#pragma once
// The procedural clouds' weather from one of AC's weathers (docs/CLOUDS.md): ours, read off its keys as they show in
// its own sky (how many clouds and how strong its sun is), not anything AC does with them.

#include "openac/formats/ac/weather.h"
#include "openac/render/clouds.h"

#include <optional>

namespace openac::light {

// A weather's clouds: none where it has none ([CLOUDS] NUMBER 0: the clear and foggy ones). Otherwise as much of the
// sky as its sun is weak (its [SUN] HIGH strength against 3_clear's 20): broken heaps under a full sun (4_mid_clear:
// 0.35 of the sky, cumulus), more and flatter as it weakens, and an overcast sheet without one (6_mid_clouds,
// 7_heavy_clouds), thicker as its ambient light is weaker. Their drift from BASE_SPEED_MULT (0.0015: 4 m/s; 0.004:
// 10 m/s).
// None of AC's weathers rains (CloudWeather::rain 0).
render::CloudWeather cloud_weather(const ac::Weather& weather);

// How much of the sky is cloud while a thunderstorm rains `rain` (light::RainState::intensity; light::sky_cover) at
// least: 0.85 in a drizzle (a sheet with thin places and a few gaps), 0.95 in light rain (0.3), overcast from heavy
// rain (0.5) on; 0 without rain.
float rain_cover(float rain);

// The weather's clouds made ones that rain `rain`, at the cover they have (rain falls from any sky, light::sky_cover):
// denser, so darker underneath, the harder it rains; the more of the sky they cover the more they become a low sheet
// (nimbostratus: lower and flatter the harder it rains, its kind at most 0.3, 0.4 in heavy rain, lumpy underneath),
// while a sky with gaps keeps its heaps (a shower's cumulus, the sun out between them); as it is for no rain.
void raining_clouds(render::CloudWeather& w, float rain);

// The weather's knobs set by hand (flags, the debug panel): each one given replaces the weather's.
struct CloudOverrides {
    std::optional<float> coverage, type, density, base, thickness, wind, wind_heading, rain;
    void apply(render::CloudWeather& w) const;
    bool any() const { return coverage || type || density || base || thickness || wind || wind_heading || rain; }
};

// How a drive has them (DriveOptions::clouds; flags --cloud-*): the knobs set by hand, the cache's face (texels) and
// its slices (render::CloudSky) and whether they are marched temporally, whether they shade the sun on the car (cheaply: one ray towards it a frame).
struct CloudOptions {
    CloudOverrides weather;
    int size = 256, slices = 32;
    bool temporal = true; // render::CloudSky::temporal (on at 32 slices: 0.23 ms on the Quest at Magione, off at 16 0.46)
    bool shadows = true;
    bool follow = true;   // render::CloudSky::follow (--cloud-follow)
};

} // namespace openac::light
