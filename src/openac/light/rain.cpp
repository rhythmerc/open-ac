#include "openac/light/rain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace openac::light {

namespace {

namespace gr = gt3r::render;

float clamp01(float x) { return std::clamp(x, 0.0f, 1.0f); }
float smoothstep(float a, float b, float x) {
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
float lerp(float a, float b, float t) { return a + (b - a) * t; }
float luminance(const gr::Vec3& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }
gr::Vec3 grey(float y) { return {y, y, y}; }
gr::Vec3 mix(const gr::Vec3& a, const gr::Vec3& b, float t) { return a + (b - a) * t; }
gr::Vec3 decode(const gr::Vec3& c) { return {std::pow(c.x, 2.2f), std::pow(c.y, 2.2f), std::pow(c.z, 2.2f)}; }

} // namespace

float rain_from_clouds(float rain, float cover) { return std::max(rain, 0.0f) * smoothstep(0.6f, 0.9f, cover); }

// The rates at which the surfaces get wet and dry and standing water gathers and drains are those of
// plugin-dynamic-conditions by Custom Shaders Patch's contributors (Unlicense):
// https://github.com/ac-custom-shaders-patch/plugin-dynamic-conditions
// - while it rains, the wetness rises at lerp(0.3, 1.7, intensity) a 3 minutes; else it falls at lerp(0.3, 1.7, the
//   road's temperature from 10 to 35 degrees) a 15 minutes;
// - the water goes towards the intensity, up at the first rate a 30 minutes, down at the second a 120 minutes.
// The intensity's own easing towards the rain falling (about half a minute) is ours.
void step_rain(RainState& s, float target, double seconds, float road_c) {
    const float dt = float(std::max(seconds, 0.0));
    target = std::max(target, 0.0f);
    s.intensity += (target - s.intensity) * (1 - std::exp(-dt / 10.0f));
    if (target <= 0 && s.intensity < 1e-3f) s.intensity = 0;
    const float wetting = lerp(0.3f, 1.7f, clamp01(s.intensity)), drying = lerp(0.3f, 1.7f, clamp01((road_c - 10) / 25));
    if (s.intensity > 0.01f) s.wetness = std::min(1.0f, s.wetness + wetting / 180 * dt);
    else s.wetness = std::max(0.0f, s.wetness - drying / 900 * dt);
    if (s.water < s.intensity) s.water = std::min(s.intensity, s.water + wetting / 1800 * dt);
    else s.water = std::max(s.intensity, s.water - drying / 7200 * dt);
}

float rain_overcast(float intensity) { return smoothstep(0.0f, 0.2f, intensity); }

render::Lighting rain_light(const render::Lighting& c, float intensity) {
    if (intensity <= 0) return c;
    render::Lighting l = c;
    const float o = rain_overcast(intensity);
    const float heavy = smoothstep(0.1f, 0.7f, intensity); // the darker the harder it rains
    // The sun hidden; a part of its light scattered down through the cloud, from all over the sky, grey.
    const float sunlight = luminance(c.sun_color) * c.sun_strength * (c.linear ? 0.06f : 0.1f);
    // (Its highlights go with its strength. Lighting::highlight is left: it weighs the lamps' highlights too.)
    l.sun_strength = c.sun_strength * (1 - o);
    const float sky_light = luminance(c.ambient) + sunlight * o;
    l.ambient = mix(c.ambient, grey(sky_light * lerp(1.0f, 0.6f, heavy)), o);
    // The sky: grey, its horizon about as bright as before and its top a little less, dimmer the harder it rains; no
    // glow about the sun, no moon or stars.
    render::Lighting::Sky& sky = l.sky;
    const float horizon = luminance(c.sky.horizon) * lerp(1.0f, 0.55f, heavy);
    sky.horizon = mix(c.sky.horizon, grey(horizon), o);
    sky.overhead = mix(c.sky.overhead, grey(horizon * 0.85f), o);
    sky.ambient = mix(c.sky.ambient, grey(luminance(c.sky.ambient) * lerp(1.0f, 0.6f, heavy)), o);
    sky.sun = c.sky.sun * (1 - o);
    sky.moon_color = c.sky.moon_color * (1 - o), sky.stars = c.sky.stars * (1 - o);
    sky.cloud_light = c.sky.cloud_light * (1 - 0.7f * o);
    sky.cloud_color = c.sky.cloud_color * lerp(1.0f, 0.6f, heavy * o);
    // The fog: the rain's haze, grey as the horizon, closer the harder it rains (about 3 km to see through in light
    // rain, a few hundred metres in heavy).
    const gr::Vec3 haze = c.linear ? decode(sky.horizon) : sky.horizon;
    const float thick = smoothstep(0.0f, 0.6f, intensity);
    l.fog = mix(c.fog, haze, o);
    l.fog_blend = std::max(c.fog_blend, lerp(0.35f, 0.9f, thick) * o);
    const float rain_reach = lerp(8000.0f, 1200.0f, thick), was = c.fog_blend > 0 ? c.fog_distance : rain_reach;
    l.fog_distance = lerp(was, std::min(was, rain_reach), o);
    return l;
}

void spray_fog(render::Lighting& l, float thickness) {
    const float s = std::clamp(thickness, 0.0f, 1.0f);
    if (s <= 0) return;
    const float grey = 1.1f * (0.3f * l.fog.x + 0.59f * l.fog.y + 0.11f * l.fog.z);
    l.fog = l.fog + (gr::Vec3{grey, grey, grey} - l.fog) * (0.7f * s);
    l.fog_blend += (std::max(l.fog_blend, 0.92f) - l.fog_blend) * s;
    l.fog_distance += (std::min(l.fog_distance, 50.0f) - l.fog_distance) * s;
}

void copy_rain_light(const render::Lighting& f, render::Lighting& t) {
    t.sun_strength = f.sun_strength, t.highlight = f.highlight, t.ambient = f.ambient;
    t.sky.horizon = f.sky.horizon, t.sky.overhead = f.sky.overhead, t.sky.ambient = f.sky.ambient, t.sky.sun = f.sky.sun;
    t.sky.moon_color = f.sky.moon_color, t.sky.stars = f.sky.stars, t.sky.cloud_light = f.sky.cloud_light, t.sky.cloud_color = f.sky.cloud_color;
    t.fog = f.fog, t.fog_blend = f.fog_blend, t.fog_distance = f.fog_distance;
}

std::optional<RainState> rain_named(const char* text) {
    float v[3] = {};
    const int n = text ? std::sscanf(text, "%f,%f,%f", &v[0], &v[1], &v[2]) : 0;
    if (n < 1) return std::nullopt;
    RainState s;
    s.intensity = std::clamp(v[0], 0.0f, 1.0f);
    s.wetness = n >= 2 ? clamp01(v[1]) : s.intensity > 0 ? 1.0f : 0.0f;
    s.water = n >= 3 ? clamp01(v[2]) : s.intensity;
    return s;
}

} // namespace openac::light
