#pragma once
// An Assetto Corsa weather (`content/weather/<name>`): its sky, sun and ambient colours by the sun's height
// (colorCurves.ini) and its fog (weather.ini). docs/formats/assetto_corsa.md "Weather".

#include <array>
#include <optional>
#include <string>
#include <string_view>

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

} // namespace openac::ac
