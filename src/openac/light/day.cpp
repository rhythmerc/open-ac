#include "openac/light/day.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

namespace {

constexpr float kDeg = 3.14159265f / 180.0f;

gr::Vec3 vec(const std::array<float, 3>& a) { return {a[0], a[1], a[2]}; }
float smooth(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}
// From `day` towards `night` by `n`, each channel's brightness evenly in its logarithm (the twilight's light falls by
// the same share each degree), so the low sun's hues fade into the night's.
gr::Vec3 towards(const gr::Vec3& day, const gr::Vec3& night, float n) {
    if (n <= 0) return day;
    auto one = [n](float d, float t) {
        constexpr float kFloor = 1e-5f;
        return std::exp(std::log(std::max(d, kFloor)) * (1 - n) + std::log(std::max(t, kFloor)) * n);
    };
    return {one(day.x, night.x), one(day.y, night.y), one(day.z, night.z)};
}

} // namespace

float day_hours(float hours) {
    const float h = std::fmod(hours, 24.0f);
    return h < 0 ? h + 24 : h;
}

float sun_angle_at(float hours) {
    const float h = day_hours(hours);
    if (h >= 8 && h <= 18) return 16 * (h - 13);
    const float after = h > 18 ? h - 18 : h + 6; // hours since 18:00
    float a = 80 + after * (200.0f / 14.0f);
    return a > 180 ? a - 360 : a;
}

float hours_at(float sun_angle) { return 13 + std::clamp(sun_angle, -80.0f, 80.0f) / 16; }

float sun_elevation(const ac::SunPath& path, float hours) {
    return std::asin(std::clamp(path.at(sun_angle_at(hours))[1], -1.0f, 1.0f)) / kDeg;
}

Daylight daylight(const ac::SunPath& path) {
    // The first hour each way from noon (13:00, AC's) where the sun is down, found to a few seconds.
    const auto edge = [&](float step) {
        float up = 13, down = 13;
        while (std::fabs(down - 13) < 12 && sun_elevation(path, down) >= 0) down += step;
        if (sun_elevation(path, down) >= 0) return step > 0 ? 24.0f + 13 : 13.0f - 13; // (never down)
        for (int i = 0; i < 24; ++i) {
            const float mid = (up + down) / 2;
            (sun_elevation(path, mid) >= 0 ? up : down) = mid;
        }
        return up;
    };
    return {day_hours(edge(-0.25f)), std::min(edge(0.25f), 24.0f)};
}

float night_share(float elevation, float full_night) { return elevation >= 0 ? 0.0f : smooth(-elevation / std::max(full_night, 1.0f)); }

render::Lighting day_light(const ac::Weather& weather, const ac::SunPath& path, float hours, const NightLook& night) {
    const float angle = sun_angle_at(hours);
    const gr::Vec3 sun = vec(path.at(angle));
    const float elevation = std::asin(std::clamp(sun.y, -1.0f, 1.0f)) / kDeg;
    const ac::WeatherLight l = ac::weather_light(weather, elevation); // (its low colours with the sun below)
    render::Lighting lt;
    lt.sun = sun;
    lt.sun_strength = 1, lt.sun_color = vec(l.sun), lt.ambient = vec(l.ambient);
    lt.sky = {vec(l.horizon), vec(l.sky), vec(l.sun), vec(l.ambient), l.sky_fog};
    lt.fog = vec(l.fog);
    lt.fog_blend = l.fog_blend, lt.fog_distance = l.fog_distance;
    lt.sky.cloud_cover = weather.clouds.cover, lt.sky.cloud_cutoff = weather.clouds.cutoff, lt.sky.cloud_color = weather.clouds.color;
    lt.sky.cloud_light = lt.sun_color, lt.sky.cloud_light_dir = sun; // (procedural clouds: the sun's light, display space)
    if (elevation >= 0) return lt; // the weather's own day

    // The sun below the horizon: its light gone 2 degrees down, the rest going to the night's colours, its glow
    // fading with them. How clear the night is: as strong as the weather's low sun is (fog as cloud).
    const float cover = weather.clouds.number > 0 ? weather.clouds.cover : 0.0f; // (3_clear's COVER is 0.9, with no clouds)
    const float clear = std::clamp(weather.sun.low[3] / 20.0f, 0.0f, 1.0f) * (1 - std::min(1.0f, 2 * l.sky_fog));
    const float n = night_share(elevation, night.full_night);
    lt.sky.night = n;
    const gr::Vec3 tint = night.tint_overcast + (night.tint_clear - night.tint_overcast) * clear;
    auto dark = [&](float overcast, float clear_sky) { return tint * (overcast + (clear_sky - overcast) * clear); };
    const gr::Vec3 ambient = dark(night.ambient_overcast, night.ambient_clear), horizon = dark(night.horizon_overcast, night.horizon_clear);
    lt.ambient = towards(lt.ambient, ambient, n);
    lt.sky.ambient = towards(lt.sky.ambient, ambient, n);
    lt.sky.horizon = towards(lt.sky.horizon, horizon, n);
    lt.sky.overhead = towards(lt.sky.overhead, dark(night.overhead_overcast, night.overhead_clear), n);
    lt.sky.sun = towards(lt.sky.sun, lt.sky.sun * 1e-3f, n);
    lt.fog = towards(lt.fog, horizon, n);
    lt.sun_color = lt.sun_color * std::clamp(1 + elevation / 2, 0.0f, 1.0f);

    // The moon opposite the sun (a full moon, risen as the sun sets), its light coming in from 4 degrees down as the
    // sun's is gone, as clear as the night is.
    const gr::Vec3 moon = vec(path.at(angle + 180));
    const float moon_up = std::clamp(moon.y / std::sin(10 * kDeg), 0.0f, 1.0f);
    lt.sky.glow = sun;
    lt.sky.moon = moon;
    lt.sky.moon_color = gr::Vec3{1.0f, 1.0f, 1.05f} * (smooth((-elevation - 2) / 4) * (1 - 0.8f * cover));
    if (elevation < -2) {
        lt.sun = moon;
        lt.sun_color = night.moon * (clear * moon_up * smooth((-elevation - 4) / 8));
    }
    lt.sky.cloud_light = lt.sun_color, lt.sky.cloud_light_dir = lt.sun; // (the sun's going, then the moon's)
    // The stars, and the sky's turn with the day (about the sun's path's axis) that carries them.
    lt.sky.stars = night.stars * smooth((-elevation - 8) / 8) * (1 - cover) * (1 - std::min(1.0f, 2 * l.sky_fog));
    lt.sky.turn_axis = vec(path.axis());
    lt.sky.turn = angle * kDeg;
    return lt;
}

} // namespace openac::light
