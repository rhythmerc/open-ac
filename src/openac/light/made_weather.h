#pragma once
// The Enhanced weather (docs/LIGHTING.md "The Enhanced weather"): made from settings instead of taken from one of the
// game's weathers by name. How much of the sky is cloud sets the sky's, the sun's and the ambient light's colours, a
// blend of the game's clear weather and its overcast one (the install's 3_clear and 7_heavy_clouds, read where the
// player has them), and the procedural clouds' cover; how far one sees sets the fog, in the game's own fog model
// (docs/formats/assetto_corsa.md "Weather"); the rain (light/rain.h) falls from a sky it covers.

#include "openac/formats/ac/weather.h"
#include "openac/render/clouds.h"

#include <optional>
#include <string_view>

namespace openac::light {

// The settings the weather is made from beside the fog and the rain (DriveOptions::made).
struct MadeWeather {
    float cover = 0.35f; // the sky's cloud: 0 none, 1 overcast
    bool operator==(const MadeWeather&) const = default;
};

// The wind near the ground unless one is set (DriveOptions::wind, --wind, the launcher's and the pause screen's Wind),
// km/h: the drift the made clouds had before it could be set (7_heavy_clouds' BASE_SPEED_MULT 0.004 x 2500: 10 m/s
// aloft) brought down by sim::kWindAloft, 4 m/s. Its range on the screens: none to kMostWind. Its way: towards
// kWindHeading (degrees from +z towards +x) unless set (--wind <km/h>,<degrees>), the same all session.
constexpr float kMadeWind = 14.4f, kMostWind = 60, kWindHeading = 60;

// How far one sees through the fog, km, the launcher's range: 12 (the game's clearest, its cloudy weathers') down
// to 0.5 (past its heaviest fog, 0.9).
constexpr float kClearestFog = 12, kThickestFog = 0.5f;

// The game's fog model at a visibility of `km`: DISTANCE the visibility in metres, BLEND from the game's weathers' by
// the visibility's logarithm (12 km 0.6, 8 km 0.75, 2.7 km 0.85, 0.9 km and less 1); held to the range above.
struct FogModel {
    float blend = 0, distance = 0;
};
FogModel fog_at(float km);
// `w`'s fog at `km`: its BLEND and DISTANCE as fog_at gives them, its colour whitening as it thickens (the game's
// foggy weathers' fog is white): its own at 8 km and above, a grey of its brightest channel at 2.7 km and below.
void set_fog(ac::Weather& w, float km);

// The share of the way from the clear colours to the overcast ones at a cover: as the game's own weathers go, none
// up to 0.35 of the sky (4_mid_clear's heaps under 3_clear's colours), all of it from 0.9 (6_mid_clouds: no sun),
// evenly between.
float overcast_share(float cover);
// The cover the sky has at the Clouds setting `cover` while it rains `rain` (light::RainState::intensity) in a
// thunderstorm of `storm` (light/storm.h, 0 none): `cover` itself, rain or not (a shower can fall from a sky with
// gaps, the sun out: before 2026-12-14 any rain held the sky overcast); a storm's rain alone holds it covered as
// hard as it rains (light::rain_cover: 0.85 in a drizzle, overcast from heavy rain), lightning from a sky with clouds.
float sky_cover(float cover, float rain, float storm);

// The weather made at `cover`: each of `clear`'s and `overcast`'s colours (each one's rgb / 255 x strength x
// HDR_OFF_MULT) blended by overcast_share, its strength and HDR_OFF_MULT by the same share (so what reads the
// strengths, the night's clearness, finds them in between), ANGLE_GAMMA likewise; the fog's colour, BLEND and DISTANCE
// blended so too. No cloud pictures (the procedural clouds are its clouds: made_clouds); `clear` itself at a share of
// 0 and `overcast` at 1.
ac::Weather made_weather(const ac::Weather& clear, const ac::Weather& overcast, float cover);

// The procedural clouds at `cover`, as light::cloud_weather has the game's weathers at theirs: heaps (cumulus) up to
// 0.35 of the sky, flatter to 0.77 (5_light_clouds), a sheet from 0.9, lower and denser to an overcast 1
// (7_heavy_clouds); none at 0. Their drift `wind` m/s (the wind aloft: up to 50).
render::CloudWeather made_clouds(float cover, float wind);

// --weather-look's names: "vanilla" (the game's weather by name, its cloud pictures), "enhanced" (made, the
// procedural clouds); none for another.
enum class WeatherLook { Vanilla, Enhanced };
std::optional<WeatherLook> weather_look_named(std::string_view name);
const char* name_of(WeatherLook w);

} // namespace openac::light
