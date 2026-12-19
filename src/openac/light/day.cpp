#include "openac/light/day.h"

#include "openac/light/time_zones.h"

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

namespace {

// The sun at a place on 20 March (measured against CSP: docs/LIGHTING.md "The sun's place"): its declination and the
// sun's time against the clock's, as fitted to CSP's sun at four tracks (within 0.06 degrees).
constexpr double kDeclination = -0.05; // degrees
constexpr double kSolarShift = -10.5;  // minutes
constexpr double kPi = 3.14159265358979323846;

// The sun's hour angle (radians, 0 at its highest, growing through the day) at the clock's `hours`.
double hour_angle(const SunPlace& p, float hours) {
    const double solar = double(hours) * 60 + 4 * p.longitude - p.utc_minutes + kSolarShift; // minutes
    return (solar / 4 - 180) * kPi / 180;
}
// A direction given east, north and up, in the world (+X east and -Z north with no heading).
gr::Vec3 world(const SunPlace& p, double east, double north, double up) {
    const double h = p.heading * kPi / 180;
    // The compass reads atan2(x, -z) + heading: the world's azimuth is the compass's less the heading.
    const double x = east * std::cos(h) - north * std::sin(h), z = -(north * std::cos(h) + east * std::sin(h));
    return {float(x), float(up), float(z)};
}

} // namespace

gr::Vec3 SkyPath::sun(float hours) const {
    if (!place) return vec(game.at(sun_angle_at(hours)));
    const double ha = hour_angle(*place, hours), lat = place->latitude * kPi / 180, d = kDeclination * kPi / 180;
    return world(*place, -std::cos(d) * std::sin(ha), std::cos(lat) * std::sin(d) - std::sin(lat) * std::cos(d) * std::cos(ha),
                 std::sin(lat) * std::sin(d) + std::cos(lat) * std::cos(d) * std::cos(ha));
}

gr::Vec3 SkyPath::moon(float hours, float north) const {
    const gr::Vec3 opposite = place ? sun(hours) * -1.0f : vec(game.at(sun_angle_at(hours) + 180));
    if (north == 0) return opposite;
    gr::Vec3 pole{0, 1, 0};
    if (place) pole = axis(), pole = pole.y < 0 ? pole * -1.0f : pole;
    return gr::normalize(opposite * std::cos(north * kDeg) + pole * std::sin(north * kDeg));
}

gr::Vec3 SkyPath::axis() const {
    if (!place) return vec(game.axis());
    // The sky turns westwards: about the south celestial pole, right-handed (the north one below the horizon).
    const double lat = place->latitude * kPi / 180;
    return world(*place, 0, -std::cos(lat), -std::sin(lat));
}

float SkyPath::turn(float hours) const { return place ? float(hour_angle(*place, hours)) : sun_angle_at(hours) * kDeg; }

SunPlace sun_place(const std::optional<csp::TrackPlace>& at, float lighting_heading) {
    SunPlace p;
    p.heading = lighting_heading;
    if (!at) return p;
    p.latitude = at->latitude, p.longitude = at->longitude;
    // The zone's offset on 20 March; a zone not known: the longitude's hour (our choice: CSP's not measured).
    if (const std::optional<int> m = equinox_utc_offset(at->time_zone)) p.utc_minutes = float(*m);
    else p.utc_minutes = float(std::lround(at->longitude / 15) * 60);
    if (at->heading) p.heading = *at->heading;
    return p;
}

float sun_elevation(const SkyPath& path, float hours) { return std::asin(std::clamp(path.sun(hours).y, -1.0f, 1.0f)) / kDeg; }

Daylight daylight(const SkyPath& path) {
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

void scale_night_sky(render::Lighting& light, float level) {
    render::Lighting::Sky& s = light.sky;
    if (s.night <= 0 || level == 1) return;
    const float shown = std::pow(std::max(level, 1e-4f), s.night / 2.2f);
    s.horizon = s.horizon * shown, s.overhead = s.overhead * shown, s.ambient = s.ambient * shown;
    s.cloud_level *= shown;
    light.fog = light.fog * shown;
}

MoonlitSky moonlit_sky(float moon_height, float clear) {
    MoonlitSky s;
    s.moon = (1 - s.own) * std::clamp(moon_height, 0.0f, 1.0f) * (0.35f + 0.65f * std::clamp(clear, 0.0f, 1.0f));
    return s;
}

float moonlight(float moon_height) {
    const auto through = [](float up) {
        const float air = 1 / std::sqrt(1 - 0.96f * (1 - up * up)); // (5 at the horizon)
        return std::pow(10.0f, -0.4f * 0.172f * air);
    };
    return through(std::clamp(moon_height, 0.0f, 1.0f)) / through(std::sin(15 * kDeg));
}

gr::Vec3 sun_glow(const render::Lighting::Sky& sky) {
    const float most = std::max({sky.sun.x, sky.sun.y, sky.sun.z});
    return most <= 0 ? gr::Vec3{0, 0, 0} : sky.sun * (std::min(most / 4, 1.0f) / most); // (3_clear's: 4 at noon, 11 low)
}

gr::Vec3 sky_shade(const render::Lighting::Sky& sky) {
    constexpr float kShare = 0.3f; // (by eye: the red 0.87, the blue 1.33 at noon under 3_clear)
    const auto light = [](float horizon, float overhead) { return std::pow(std::clamp(0.75f * (horizon + overhead), 1e-3f, 1.0f), 2.2f); };
    const gr::Vec3 c{light(sky.horizon.x, sky.overhead.x), light(sky.horizon.y, sky.overhead.y), light(sky.horizon.z, sky.overhead.z)};
    const float bright = 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
    return gr::Vec3{1, 1, 1} * (1 - kShare) + c * (kShare / bright);
}

gr::Vec3 moon_tint(float moon_height) {
    const float up = std::clamp(moon_height, 0.0f, 1.0f), degrees = std::asin(up) / kDeg;
    const float air = std::max(1 / (up + 0.50572f * std::pow(degrees + 6.07995f, -1.6364f)) - 2, 0.0f); // (past 30 degrees' 2)
    const auto left = [&](float magnitudes) { return std::pow(10.0f, -0.4f * magnitudes * air / 2.2f); };
    return {1, left(0.09f), left(0.3f)};
}

float star_limit(float level) {
    const float sky = 18 - 2.5f * std::log10(std::max(level, 1e-3f)); // magnitudes a square arcsecond
    return 0.3834f * sky - 1.4400f - 2.5f * std::log10(1.4f);
}

float moon_glow(float angle) {
    // f = 10^5.36 (1.06 + cos^2) + 10^(6.15 - angle / 40 degrees), over its mean, 378,600; the angle by the chord, as the
    // shader has it (within 4% to 60 degrees, where the haze's part is seen).
    const float c = std::cos(angle), chord = std::sqrt(std::max(2 - 2 * c, 0.0f));
    return 0.605f * (1.06f + c * c) + 3.73f * std::exp2(-4.757f * chord);
}

render::Lighting day_light(const ac::Weather& weather, const SkyPath& path, float hours, const NightLook& night) {
    const gr::Vec3 sun = path.sun(hours);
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
    const float cover = weather.clouds.number > 0 ? weather.clouds.cover : 0.0f; // (3_clear's COVER is 0.9, with no clouds)
    const gr::Vec3 moon = path.moon(hours, night.by_moon ? night.moon_north : 0);
    const gr::Vec3 moon_seen = night.by_moon ? moon_tint(moon.y) : gr::Vec3{1, 1, 1};
    if (night.by_moon && elevation < 6) {
        // The moon from before sunset until after sunrise: pale in the bright sky (its light added to it), full with the sun
        // 2 degrees down, as it clears the horizon; its glare as the sky darkens.
        const float risen = smooth((std::asin(std::clamp(moon.y, -1.0f, 1.0f)) / kDeg + 1.5f) / 1.5f);
        const gr::Vec3 white{1.0f, 1.0f, 1.05f};
        lt.sky.moon = moon;
        lt.sky.moon_color = gr::Vec3{white.x * moon_seen.x, white.y * moon_seen.y, white.z * moon_seen.z} * (smooth((6 - elevation) / 8) * risen * (1 - 0.8f * cover));
        lt.sky.moon_glare = std::max(smooth((2 - elevation) / 8), 1e-4f);
        lt.sky.turn_axis = path.axis();
    }
    if (elevation >= 0) return lt; // the weather's own day

    // The sun below the horizon: its light gone 2 degrees down, the rest going to the night's colours, its glow
    // fading with them. How clear the night is: as strong as the weather's low sun is (fog as cloud).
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
    const float moon_up = std::clamp(moon.y / std::sin(10 * kDeg), 0.0f, 1.0f);
    lt.sky.glow = sun;
    if (!night.by_moon) {
        lt.sky.moon = moon;
        lt.sky.moon_color = gr::Vec3{1.0f, 1.0f, 1.05f} * (smooth((-elevation - 2) / 4) * (1 - 0.8f * cover));
    }
    if (elevation < -2) {
        lt.sun = moon;
        lt.sun_color = night.moon * (clear * moon_up * smooth((-elevation - 4) / 8));
    }
    float level = 1; // (of the night sky: the stars' below)
    if (night.by_moon) {
        const MoonlitSky m = moonlit_sky(moon.y, clear);
        level = m.level();
        scale_night_sky(lt, m.level());
        lt.sky.moonlit = m.share() * n * clear; // (an overcast's light comes from all of it alike)
        if (elevation < -2) lt.sun_color = lt.sun_color * std::pow(night.moon_level * moonlight(moon.y), 1 / 2.2f);
    }
    lt.sky.cloud_light = lt.sun_color, lt.sky.cloud_light_dir = lt.sun; // (the sun's going, then the moon's)
    if (night.by_moon && elevation < -2) {
        // Its colour on the clouds, a third of the way on the scene.
        const auto tinted = [&](gr::Vec3 c, float share) {
            return gr::Vec3{c.x * (1 + (moon_seen.x - 1) * share), c.y * (1 + (moon_seen.y - 1) * share), c.z * (1 + (moon_seen.z - 1) * share)};
        };
        lt.sky.cloud_light = tinted(lt.sky.cloud_light, 1), lt.sun_color = tinted(lt.sun_color, 0.33f);
    }
    // The stars, the brightest out first (about magnitude 1 with the sun 6 degrees down, all 16 down), and the sky's turn
    // with the day (about the sun's path's axis) that carries them.
    lt.sky.star_limit = star_limit(level) - 4 * (1 - std::clamp((-elevation - 6) / 10, 0.0f, 1.0f));
    lt.sky.stars = night.stars * smooth((-elevation - 4) / 4) * (1 - cover) * (1 - std::min(1.0f, 2 * l.sky_fog));
    lt.sky.turn_axis = path.axis();
    lt.sky.turn = path.turn(hours);
    return lt;
}

} // namespace openac::light
