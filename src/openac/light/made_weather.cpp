#include "openac/light/made_weather.h"

#include "openac/light/clouds.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace openac::light {

namespace {

float clamp01(float x) { return std::clamp(x, 0.0f, 1.0f); }
float lerp(float a, float b, float t) { return a + (b - a) * t; }
float smoothstep(float a, float b, float x) {
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}

// Along points (x rising, y), straight between them, held at the ends.
float along(std::initializer_list<std::pair<float, float>> points, float x) {
    const std::pair<float, float>* p = points.begin();
    if (x <= p->first) return p->second;
    for (; p + 1 != points.end(); ++p)
        if (x <= p[1].first) return lerp(p->second, p[1].second, (x - p->first) / (p[1].first - p->first));
    return p->second;
}

// One colour of each weather (r, g, b 0..255 and a strength, with each one's HDR_OFF_MULT), blended by `t` as the
// light it gives: the strength in between, the rgb what gives the blended light at it.
std::array<float, 4> blend(const std::array<float, 4>& a, float a_mult, const std::array<float, 4>& b, float b_mult, float mult, float t) {
    std::array<float, 4> out{};
    out[3] = lerp(a[3], b[3], t);
    const float scale = out[3] * mult;
    for (int k = 0; k < 3; ++k) {
        const float light = lerp(a[k] * a[3] * a_mult, b[k] * b[3] * b_mult, t); // (x 1/255 on both sides)
        out[k] = scale > 0 ? light / scale : lerp(a[k], b[k], t);
    }
    return out;
}

} // namespace

FogModel fog_at(float km) {
    const float v = std::clamp(km, kThickestFog, kClearestFog);
    // The game's weathers: the cloudy ones see 12 km at BLEND 0.6, the clear ones 8 at 0.75, the light fog 2.7 at
    // 0.85, the heavy fog 0.9 at 1 (BLEND's most); thicker than that, the same blend closer.
    const float blend = along({{std::log(0.9f), 1.0f}, {std::log(2.7f), 0.85f}, {std::log(8.0f), 0.75f}, {std::log(12.0f), 0.6f}}, std::log(v));
    return {blend, v * 1000};
}

void set_fog(ac::Weather& w, float km) {
    const FogModel f = fog_at(km);
    w.fog_blend = f.blend, w.fog_distance = f.distance;
    const float white = smoothstep(std::log(8.0f), std::log(2.7f), std::log(std::clamp(km, kThickestFog, kClearestFog)));
    const float grey = std::max({w.fog_color[0], w.fog_color[1], w.fog_color[2]});
    for (float& c : w.fog_color) c = lerp(c, grey, white);
}

float overcast_share(float cover) { return clamp01((cover - 0.35f) / (0.9f - 0.35f)); }

float sky_cover(float cover, float rain, float storm) { return rain > 0 && storm > 0 ? std::max(clamp01(cover), rain_cover(rain)) : clamp01(cover); }

ac::Weather made_weather(const ac::Weather& clear, const ac::Weather& overcast, float cover) {
    const float t = overcast_share(cover);
    ac::Weather w = t <= 0 ? clear : t >= 1 ? overcast : ac::Weather{};
    if (t > 0 && t < 1) {
        w.hdr_off_mult = lerp(clear.hdr_off_mult, overcast.hdr_off_mult, t);
        w.angle_gamma = lerp(clear.angle_gamma, overcast.angle_gamma, t);
        const auto curve = [&](const ac::Weather::Curve& a, const ac::Weather::Curve& b) {
            return ac::Weather::Curve{blend(a.low, clear.hdr_off_mult, b.low, overcast.hdr_off_mult, w.hdr_off_mult, t),
                                      blend(a.high, clear.hdr_off_mult, b.high, overcast.hdr_off_mult, w.hdr_off_mult, t)};
        };
        w.horizon = curve(clear.horizon, overcast.horizon), w.sky = curve(clear.sky, overcast.sky);
        w.sun = curve(clear.sun, overcast.sun), w.ambient = curve(clear.ambient, overcast.ambient);
        for (int k = 0; k < 3; ++k)
            w.fog_color[size_t(k)] = lerp(clear.fog_color[size_t(k)] * clear.hdr_off_mult, overcast.fog_color[size_t(k)] * overcast.hdr_off_mult, t) /
                                     std::max(w.hdr_off_mult, 1e-6f);
        w.fog_blend = lerp(clear.fog_blend, overcast.fog_blend, t);
        w.fog_distance = lerp(clear.fog_distance, overcast.fog_distance, t);
    }
    w.clouds = {}; // (the procedural clouds are its clouds)
    w.clouds.speed = overcast.clouds.speed;
    return w;
}

render::CloudWeather made_clouds(float cover, float wind) {
    render::CloudWeather w;
    w.coverage = clamp01(cover);
    w.wind = std::clamp(wind, 0.0f, 50.0f);
    if (w.coverage <= 0) return w;
    const float c = w.coverage;
    // The game's weathers as light::cloud_weather has them: 4_mid_clear 0.35 (type 0.9), 5_light_clouds 0.77 (0.48),
    // 6_mid_clouds 0.9 (a sheet: 0.15, 900 m up), 7_heavy_clouds 1 (twice as dense, 700 m up).
    w.type = along({{0.35f, 0.9f}, {0.77f, 0.48f}, {0.9f, 0.15f}}, c);
    w.density = along({{0.9f, 1.0f}, {1.0f, 2.0f}}, c);
    w.base = along({{0.77f, 1500.0f}, {0.9f, 900.0f}, {1.0f, 700.0f}}, c);
    w.thickness = along({{0.77f, 1800.0f}, {0.9f, 1200.0f}}, c);
    return w;
}

std::optional<WeatherLook> weather_look_named(std::string_view name) {
    if (name == "vanilla") return WeatherLook::Vanilla;
    if (name == "enhanced") return WeatherLook::Enhanced;
    return std::nullopt;
}

const char* name_of(WeatherLook w) { return w == WeatherLook::Enhanced ? "enhanced" : "vanilla"; }

} // namespace openac::light
