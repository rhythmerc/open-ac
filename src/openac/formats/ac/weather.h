#pragma once
// An Assetto Corsa weather (`content/weather/<name>`): its sky, sun and ambient colours by the sun's height
// (colorCurves.ini), its clouds and its fog (weather.ini). docs/formats/assetto_corsa.md "Weather".

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openac::ac {

struct Weather {
    // A colour at a low sun and at a high one: r, g, b (0..255) and a strength.
    struct Curve {
        std::array<float, 4> low{}, high{};
    };
    Curve horizon, sky, sun, ambient; // colorCurves.ini [HORIZON], [SKY], [SUN], [AMBIENT]
    float angle_gamma = 1;            // [HEADER] ANGLE_GAMMA
    float hdr_off_mult = 1;           // [HEADER] HDR_OFF_MULT
    std::array<float, 3> fog_color{}; // weather.ini [FOG] COLOR
    float fog_blend = 0;              // [FOG] BLEND
    float fog_distance = 0;           // [FOG] DISTANCE, metres
    // [CLOUDS]: NUMBER pictures, each on a WIDTH x HEIGHT quad RADIUS away from the eyes; how much of the sky they
    // hide (COVER); their colour, CUTOFF of it their own (COLOR) and the rest the sun's and the ambient light's; their
    // drift (BASE_SPEED_MULT, 0.0015 .. 0.004; AC's own units).
    struct Clouds {
        float cover = 0, cutoff = 0, color = 0;
        float width = 0, height = 0, radius = 1;
        int number = 0;
        float speed = 0;
    } clouds;
};

// The two files' text; none when colorCurves.ini has none of the four colours.
std::optional<Weather> parse_weather(std::string_view color_curves_ini, std::string_view weather_ini);
// A weather folder's.
std::optional<Weather> read_weather(const std::string& folder);

// What a weather lights the scene with at a sun `elevation` degrees above the horizon, in linear light (1: a white
// surface's full brightness): each colour from its low to its high value as the sun climbs to 90 degrees, a share
// 1 - (1 - sin elevation)^ANGLE_GAMMA of the way (a higher gamma: the low colours only near the horizon), as
// rgb / 255 times its strength times HDR_OFF_MULT.
// sky_fog: the share of the sky the fog hides, min(1, 900 / the fog's distance) (0 without one); BLEND has no part.
struct WeatherLight {
    std::array<float, 3> horizon{}, sky{}, sun{}, ambient{}, fog{};
    float fog_blend = 0, fog_distance = 0;
    float sky_fog = 0;
};
WeatherLight weather_light(const Weather& w, float elevation);

// Where a weather's clouds are: each a picture (one of `pictures`, chosen at random) on a quad facing the eyes at
// infinity, its middle towards `centre` (unit; y up), WIDTH / RADIUS wide and HEIGHT / RADIUS tall one unit away. The
// middles between 12 degrees above the horizon and straight up, evenly over that part of the sphere: each cloud in
// its own equal slice of the way around (anywhere in it), at a height chosen at random; drawn in a random order (each
// over those before it). The same `seed` gives the same sky.
struct CloudPlace {
    std::array<float, 3> centre{};
    float width = 0, height = 0;
    int picture = 0;
};
std::vector<CloudPlace> cloud_places(const Weather::Clouds& clouds, int pictures, unsigned seed = 1);

} // namespace openac::ac
