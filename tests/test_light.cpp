// The day's light around the clock (src/openac/light/day.h).
#include "test_framework.h"

#include "openac/light/cabin.h"
#include "openac/light/atmosphere.h"
#include "openac/light/exposure.h"
#include "openac/light/look.h"
#include "openac/light/day.h"
#include "openac/light/time_zones.h"

#include <cmath>

using namespace openac;

namespace {

ac::Weather clear() {
    return *ac::parse_weather("[HEADER]\nHDR_OFF_MULT=0.25\nANGLE_GAMMA=2\n[HORIZON]\nLOW=255,138,34,1.9\nHIGH=150,170,220,3.5\n"
                              "[SKY]\nLOW=30,73,167,2.8\nHIGH=30,73,167,3.0\n[SUN]\nLOW=229.5,140,70,40\nHIGH=170,160,140,20\n"
                              "[AMBIENT]\nLOW=124,124,124,18\nHIGH=105,105,105,11\n",
                              "[FOG]\nCOLOR=2,2,2\nBLEND=0.8\nDISTANCE=8000\n");
}

bool same(const gt3r::render::Vec3& a, const std::array<float, 3>& b) { return a.x == b[0] && a.y == b[1] && a.z == b[2]; }

} // namespace

TEST(light_day_clock) {
    // AC's 16 degrees an hour from 8:00 to 18:00; the rest of the circle over the night, without a jump.
    CHECK(light::sun_angle_at(13) == 0 && light::sun_angle_at(8) == -80 && light::sun_angle_at(18) == 80);
    CHECK(light::sun_angle_at(10) == ac::sun_angle_at(10) && light::sun_angle_at(34) == light::sun_angle_at(10));
    CHECK(std::fabs(light::sun_angle_at(18.0001f) - 80) < 0.01f && std::fabs(light::sun_angle_at(7.9999f) + 80) < 0.01f);
    CHECK(std::fabs(std::fabs(light::sun_angle_at(1)) - 180) < 1e-3f); // 1:00, twelve hours from 13:00: the lowest
    CHECK(light::sun_angle_at(20) > 90 && light::sun_angle_at(6) < -90);
    CHECK(light::hours_at(-48) == 10 && light::day_hours(-1) == 23 && light::day_hours(25.5f) == 1.5f);
    // The sun sets near 18:42 and rises near 7:18 on any path.
    const ac::SunPath path = ac::sun_path("[LIGHTING]\nSUN_PITCH_ANGLE=35\nSUN_HEADING_ANGLE=240\n");
    CHECK(light::sun_elevation(path, 18.6f) > 0 && light::sun_elevation(path, 18.8f) < 0);
    CHECK(light::sun_elevation(path, 7.2f) < 0 && light::sun_elevation(path, 7.4f) > 0);
}

TEST(light_day_is_the_weathers) {
    // With the sun up, exactly what the weather gives at its height (AC's day, kept as it is).
    const ac::Weather w = clear();
    const ac::SunPath path;
    for (const float h : {8.0f, 10.0f, 13.0f, 17.75f, 18.0f, 18.5f}) {
        const render::Lighting lt = light::day_light(w, path, h);
        const auto sun = path.at(light::sun_angle_at(h));
        const ac::WeatherLight l = ac::weather_light(w, std::asin(sun[1]) * 57.2957795f);
        CHECK(same(lt.sun, sun) && same(lt.sun_color, l.sun) && same(lt.ambient, l.ambient) && same(lt.fog, l.fog));
        CHECK(same(lt.sky.horizon, l.horizon) && same(lt.sky.overhead, l.sky) && same(lt.sky.sun, l.sun) && lt.sky.fog == l.sky_fog);
        CHECK(lt.sky.stars == 0 && lt.sky.moon_color.x == 0 && lt.sky.glow.x == 0 && lt.sky.glow.y == 0 && lt.sky.glow.z == 0);
    }
}

TEST(light_night) {
    const ac::Weather w = clear();
    const ac::SunPath path;
    const render::Lighting dusk = light::day_light(w, path, 18.9f), night = light::day_light(w, path, 23), sunset = light::day_light(w, path, 18.7f);
    // Darker as the sun goes down, the sun's light gone; by night the moon's, from opposite it, and the stars out.
    CHECK(night.ambient.y < dusk.ambient.y && dusk.ambient.y < sunset.ambient.y && night.ambient.y < 0.1f * sunset.ambient.y);
    CHECK(night.ambient.z > night.ambient.x); // the night's blue
    CHECK(night.sun.y > 0 && night.sky.glow.y < 0 && night.sun_color.x > 0 && night.sky.stars > 0.5f && night.sky.moon_color.x > 0);
    CHECK(light::night_share(5) == 0 && light::night_share(-12) == 1 && light::night_share(-6) > 0.3f);
    // An overcast night: no moonlight, no stars.
    ac::Weather overcast = w;
    overcast.sun.low[3] = overcast.sun.high[3] = 0, overcast.clouds.cover = 1, overcast.clouds.number = 20;
    const render::Lighting dark = light::day_light(overcast, path, 23);
    CHECK(dark.sun_color.x == 0 && dark.sky.stars == 0);

    // The night sky darker by hand: the sky, its clouds and the haze alike, a quarter in linear light; what lights the scene,
    // the stars and the moon as they were. Less of it at dusk, none by day.
    const float quarter = std::pow(0.25f, 1 / 2.2f);
    render::Lighting l = night;
    light::scale_night_sky(l, 0.25f);
    CHECK(std::fabs(l.sky.horizon.y - quarter * night.sky.horizon.y) < 1e-6f && std::fabs(l.sky.overhead.z - quarter * night.sky.overhead.z) < 1e-6f);
    CHECK(std::fabs(l.fog.x - quarter * night.fog.x) < 1e-6f && std::fabs(l.sky.cloud_level - quarter) < 1e-6f);
    CHECK(l.ambient.y == night.ambient.y && l.sun_color.y == night.sun_color.y && l.sky.stars == night.sky.stars && l.sky.moon_color.x == night.sky.moon_color.x);
    render::Lighting d = dusk, noon = light::day_light(w, path, 13);
    const render::Lighting was = noon;
    light::scale_night_sky(d, 0.25f), light::scale_night_sky(noon, 0.25f);
    CHECK(d.sky.horizon.y < dusk.sky.horizon.y && d.sky.horizon.y > quarter * dusk.sky.horizon.y);
    CHECK(noon.sky.horizon.y == was.sky.horizon.y && noon.fog.y == was.fog.y && noon.sky.cloud_level == 1);
}

TEST(light_day_sun) {
    // The sun's light in the air: its hue, at most 1, dim as the weather's sun is; none without one.
    render::Lighting::Sky s;
    s.sun = {11.0f, 5.5f, 2.75f};
    CHECK(std::fabs(light::sun_glow(s).x - 1) < 1e-5f && std::fabs(light::sun_glow(s).y - 0.5f) < 1e-5f);
    s.sun = {1, 1, 1};
    CHECK(std::fabs(light::sun_glow(s).x - 0.25f) < 1e-5f);
    s.sun = {0, 0, 0};
    CHECK(light::sun_glow(s).x == 0);
    // The shade: bluer under a blue sky, as bright as before; a grey sky's, and a black one's, as it was.
    s.horizon = {0.5f, 0.56f, 0.7f}, s.overhead = {0.2f, 0.35f, 0.75f};
    const auto t = light::sky_shade(s);
    CHECK(t.x < 0.95f && t.z > 1.1f && t.z < 1.8f && std::fabs(0.2126f * t.x + 0.7152f * t.y + 0.0722f * t.z - 1) < 1e-4f);
    for (float g : {0.4f, 0.0f}) {
        s.horizon = s.overhead = {g, g, g};
        const auto u = light::sky_shade(s);
        CHECK(std::fabs(u.x - 1) < 1e-4f && std::fabs(u.z - 1) < 1e-4f);
    }
}

TEST(light_simulated_sky) {
    const light::Atmosphere& air = light::atmosphere();
    const auto up = [](float degrees) { return std::sin(degrees * 3.14159265f / 180); };
    for (const float v : air.table()) CHECK(std::isfinite(v) && v >= 0);
    // By day blue overhead, whiter and brighter at the horizon; the sunlight a little warm through the air, orange when low.
    const auto high = air.sky(up(50), 0.95f, -1), low = air.sky(up(50), 0.02f, -1);
    CHECK(high.z > 2 * high.x && high.z > high.y && low.y > 1.5f * high.y && low.z / low.x < 0.7f * high.z / high.x);
    const auto noon = air.sunlight(up(50)), evening = air.sunlight(up(3));
    CHECK(noon.x > noon.z && noon.z / noon.x > 0.75f && evening.z / evening.x < 0.4f && evening.x < noon.x);
    // At sunset orange towards the sun, brighter there than opposite; the sun gone, blue overhead still (the ozone's).
    const auto there = air.sky(up(0), 0.02f, 1), opposite = air.sky(up(0), 0.02f, -1), dusk = air.sky(up(-5), 0.95f, 0);
    CHECK(there.x > 1.5f * there.z && there.x > 3 * opposite.x && dusk.z > dusk.x);
    // The sun's heights in the table: rising, overhead at its last texel's middle.
    CHECK(light::Atmosphere::sun_at(-0.1f) < light::Atmosphere::sun_at(0) && light::Atmosphere::sun_at(0) < light::Atmosphere::sun_at(0.1f));
    CHECK(std::fabs(light::Atmosphere::sun_at(1) - (light::Atmosphere::kSuns - 0.5f) / light::Atmosphere::kSuns) < 1e-5f);

    // In a weather's light: as bright as the weather's sky, all of it on a clear day; nothing changed under an overcast.
    render::Lighting l;
    l.sun = {0, 0.7f, 0.7f}, l.sky.sun = {4, 3.8f, 3.4f}, l.sky.horizon = {0.6f, 0.7f, 0.9f}, l.sky.overhead = {0.1f, 0.26f, 0.59f};
    render::Lighting covered = l;
    light::simulate_sky(l, 1.3f);
    CHECK(l.sky.simulated == &air.table() && l.sky.sim_share == 1 && l.sky.sim_level > 0.05f && l.sky.sim_level < 0.7f);
    CHECK(l.sky.overhead.z > l.sky.overhead.x && l.sky.horizon.x <= 1 / 1.5f + 1e-4f && l.haze_colour.x > 0.5f);
    const auto before = covered.sky.horizon;
    light::simulate_sky(covered, 0);
    CHECK(!covered.sky.simulated && covered.sky.horizon.x == before.x);
}

TEST(light_moonlit_sky) {
    // The moonlit air's light over its mean: most at the moon, least a quarter turn away, some again opposite; its mean 1.
    CHECK(light::moon_glow(0) > 4.5f && light::moon_glow(0) < 5.5f && std::fabs(light::moon_glow(1.5708f) - 0.67f) < 0.05f);
    CHECK(light::moon_glow(3.1416f) > light::moon_glow(1.5708f) && light::moon_glow(0.5f) > light::moon_glow(1.0f));
    double sum = 0, over = 0;
    for (int i = 0; i < 1000; ++i) {
        const float a = (float(i) + 0.5f) * 3.14159265f / 1000;
        sum += light::moon_glow(a) * std::sin(a), over += std::sin(a);
    }
    CHECK(std::fabs(sum / over - 1) < 0.06);
    // The sky and the moonlight: up with the moon; 15 degrees up the moonlight as it was chosen; less sky under an overcast.
    CHECK(std::fabs(light::moonlight(std::sin(15 * 3.14159265f / 180)) - 1) < 1e-4f);
    CHECK(light::moonlight(0.05f) < 0.8f && light::moonlight(1) > 1.3f && light::moonlight(1) < 1.5f);
    CHECK(std::fabs(light::moonlit_sky(1, 1).level() - 1) < 1e-5f && light::moonlit_sky(-0.2f, 1).share() == 0);
    CHECK(light::moonlit_sky(0.5f, 0).level() < light::moonlit_sky(0.5f, 1).level());

    // The stars seen: fewer under the moon, more as it is low; the brightest first as the dusk goes.
    CHECK(std::fabs(light::star_limit(1) - 5.10f) < 0.02f && std::fabs(light::star_limit(0.15f) - 5.89f) < 0.03f);

    ac::Weather w;
    w.sun.low[3] = 40, w.sun.high[3] = 40;
    const ac::SunPath path;
    light::NightLook by_moon;
    by_moon.by_moon = true;
    // Through the night: brightest as the moon is highest, smooth from minute to minute, the same as ever by day.
    const render::Lighting early = light::day_light(w, path, 20.5f, by_moon), late = light::day_light(w, path, 1, by_moon);
    CHECK(late.sky.overhead.z > early.sky.overhead.z && late.sun_color.y > early.sun_color.y && late.sky.moonlit > early.sky.moonlit);
    CHECK(light::day_light(w, path, 23).sky.moonlit == 0 && light::day_light(w, path, 23).sky.moon_glare == 0 && late.sky.moon_glare == 1);
    // Before sunset already, pale and orange, without its glare; white and bright high up; until after sunrise too.
    const light::Daylight sunny = light::daylight(path);
    for (const float edge : {sunny.set, sunny.rise}) {
        const render::Lighting l = light::day_light(w, path, edge, by_moon);
        CHECK(l.sky.moon.y > 0.08f && l.sky.moon_color.x > 0.5f && l.sky.moon_color.x < 0.95f && l.sky.moon_color.z < 0.7f * l.sky.moon_color.x);
        CHECK(l.sky.moon_glare < 0.3f);
    }
    CHECK(late.sky.moon_color.x > 0.99f && late.sky.moon_color.z > 0.9f);
    CHECK(light::moon_tint(0).z < light::moon_tint(0.1f).z && light::moon_tint(0.1f).z < light::moon_tint(0.3f).z && light::moon_tint(1).z == 1);
    // The moon's light 0.3 of the plain night's, in linear light (there about 33 degrees up at the most: 1.2 of it).
    const float share = std::pow(late.sun_color.y / light::day_light(w, path, 1).sun_color.y, 2.2f);
    CHECK(share > 0.2f && share < 0.45f);
    CHECK(early.sky.star_limit > late.sky.star_limit && light::day_light(w, path, 19.2f, by_moon).sky.star_limit < 4);
    float before = -1;
    for (float h = 18; h < 30; h += 1.0f / 60) {
        const render::Lighting l = light::day_light(w, path, h, by_moon);
        CHECK(std::isfinite(l.sky.horizon.z) && l.sky.moonlit >= 0 && l.sky.moonlit < 1);
        if (before >= 0) CHECK(std::fabs(l.sky.horizon.z - before) < 0.03f);
        before = l.sky.horizon.z;
    }
    const render::Lighting noon = light::day_light(w, path, 13, by_moon), was = light::day_light(w, path, 13);
    CHECK(noon.sky.overhead.z == was.sky.overhead.z && noon.sun_color.y == was.sun_color.y && noon.sky.moonlit == 0 && noon.sky.moon_color.x == 0);
}

TEST(light_sun_place) {
    // The configs' track places: by folder name without case; the heading only where given.
    const char* ini = "; ### Kunos ###\n[imola]\nHEADING_ANGLE=0\nLATITUDE=44.361229\nLONGITUDE=11.71248\nTIMEZONE=Europe/Berlin\n"
                      "[some_mod]\nLATITUDE=35.670479\nLONGITUDE=139.740921\nTIMEZONE=Asia/Tokyo\n[broken]\nNAME=x\n";
    const auto imola = csp::track_place(ini, "Imola"), mod = csp::track_place(ini, "some_mod");
    CHECK(imola && std::fabs(imola->latitude - 44.361229) < 1e-9 && imola->time_zone == "Europe/Berlin" && imola->heading == 0.0f);
    CHECK(mod && !mod->heading && !csp::track_place(ini, "broken") && !csp::track_place(ini, "none"));
    // The zone's offset on 20 March (US summer time begun, Sydney's not ended); a zone not known: the longitude's hour.
    CHECK(light::equinox_utc_offset("America/Los_Angeles") == -420 && light::equinox_utc_offset("Australia/Sydney") == 660);
    CHECK(light::equinox_utc_offset("Asia/Kolkata") == 330 && !light::equinox_utc_offset("Asia/Yeda"));
    CHECK(light::sun_place(mod, 24).heading == 24 && light::sun_place(mod, 24).utc_minutes == 540 && light::sun_place(imola, 165).heading == 0);
    csp::TrackPlace odd = *mod;
    odd.time_zone = "Nowhere/Here";
    CHECK(light::sun_place(odd, 0).utc_minutes == 540); // (139.7 degrees east: UTC+9.3, to the hour)
    const light::SunPlace none = light::sun_place(std::nullopt, 0);
    CHECK(none.latitude == 0 && none.longitude == 0 && none.utc_minutes == 0);

    // CSP's sun as its Lua SDK gave it in AC (tools/ac-sweep.py --csp, 2026-12-15: ac.getSim().lightDirection, its
    // place, real heading and time), towards the sun, against ours at the same place (within 0.2 degrees).
    struct Seen {
        double lat, lon;
        float utc_hours, heading, hours;
        gt3r::render::Vec3 towards;
    };
    const Seen seen[] = {
        {0, 0, 0, 0, 10, {0.539396f, 0.842052f, 0.001249f}},                                 // madrid_2026 (not in CSP's)
        {44.340649, 11.713987, 1, 1.756969f, 10, {0.603936f, 0.577957f, 0.548842f}},         // imola
        {44.340649, 11.713987, 1, 1.756969f, 15, {-0.613544f, 0.554997f, 0.561731f}},        // imola at 15:00
        {43.130337, 12.239875, 1, 2.390144f, 10, {0.602114f, 0.593692f, 0.533843f}},         // magione
        {36.584347, -121.753281, -7, 0.759724f, 10, {0.764017f, 0.523262f, 0.377459f}},      // ks_laguna_seca (UTC-7 in March)
        {35.670479, 139.740921, 9, 24, 10, {0.638741f, 0.715512f, 0.282934f}},               // SRP (its lighting.ini's heading)
    };
    for (const Seen& s : seen) {
        light::SkyPath path;
        path.place = light::SunPlace{s.lat, s.lon, s.utc_hours * 60, s.heading};
        const gt3r::render::Vec3 v = path.sun(s.hours);
        const float cosine = v.x * s.towards.x + v.y * s.towards.y + v.z * s.towards.z;
        CHECK(std::acos(std::min(cosine, 1.0f)) * 180 / 3.14159265f < 0.2f);
        // The moon opposite; up as the sun sets, by how far north of there it stands and the latitude.
        const float up = path.moon(light::daylight(path).set, 5.1f).y;
        CHECK(std::fabs(up - std::sin(5.1f * 3.14159265f / 180) * std::sin(std::fabs(s.lat) * 3.14159265f / 180)) < 3e-3f);
        // The sky's turn about its axis carries the sun along its way.
        const gt3r::render::Vec3 m = path.moon(s.hours);
        CHECK(std::fabs(m.x + v.x) < 1e-6f && std::fabs(m.y + v.y) < 1e-6f);
        const gt3r::render::Vec3 a = path.axis(), later = path.sun(s.hours + 1.5f);
        const float t = path.turn(s.hours + 1.5f) - path.turn(s.hours), c = std::cos(t), sn = std::sin(t);
        const gt3r::render::Vec3 axv{a.y * v.z - a.z * v.y, a.z * v.x - a.x * v.z, a.x * v.y - a.y * v.x};
        const float ad = a.x * v.x + a.y * v.y + a.z * v.z;
        const gt3r::render::Vec3 r{v.x * c + axv.x * sn + a.x * ad * (1 - c), v.y * c + axv.y * sn + a.y * ad * (1 - c),
                                   v.z * c + axv.z * sn + a.z * ad * (1 - c)};
        CHECK(std::fabs(r.x - later.x) < 2e-3f && std::fabs(r.y - later.y) < 2e-3f && std::fabs(r.z - later.z) < 2e-3f);
    }
    // At the equator on the equinox: up at about 6:10, down at 18:10 (the sun's time against the clock's).
    light::SkyPath equator;
    equator.place = light::SunPlace{};
    const light::Daylight d = light::daylight(equator);
    CHECK(std::fabs(d.rise - 6.17f) < 0.05f && std::fabs(d.set - 18.17f) < 0.05f);
    // Without a place, the game's path as before.
    const ac::SunPath game = ac::sun_path("[LIGHTING]\nSUN_PITCH_ANGLE=35\nSUN_HEADING_ANGLE=165\n");
    CHECK(same(light::SkyPath(game).sun(10), game.at(-48)));
}

// The sun's light thrown back into a cabin (docs/LIGHTING.md "Cabins"): by the ground the sun reaches about the car, in
// linear light, going with the sun's own (the clouds and the rain take it, the night has none).
TEST(light_cabin_bounce) {
    // A cover 72 m a side about the origin, a roof 6 m up where x < 0, a wall's top at 1.5 m elsewhere.
    render::RainDrops cover;
    const gt3r::render::Vec3 along_z{0, 0, 1}, along_x{1, 0, 0};
    CHECK(light::open_road(cover, {0, 0, 0}, along_z) == 1); // (none known yet)
    constexpr int kSide = render::RainDrops::kCover;
    cover.cell = 3, cover.cover_x = cover.cover_z = -36;
    for (int z = 0; z < kSide; ++z)
        for (int x = 0; x < kSide; ++x) cover.heights[z * kSide + x] = x < kSide / 2 ? 6.0f : 1.5f;
    CHECK(light::open_road(cover, {10, 0, 0}, along_z) == 1);
    CHECK(light::open_road(cover, {-10, 0, 0}, along_z) == 0);
    CHECK(light::open_road(cover, {-10, 10, 0}, along_z) == 1); // (on the bridge, not under it)
    // Driving out: what is ahead counts before the car is out.
    const float edge = light::open_road(cover, {-1, 0, 0}, along_x);
    CHECK(edge > 0.4f && edge < 0.8f);
    CHECK(light::open_road(cover, {500, 0, 0}, along_z) == 1);

    render::Lighting lt;
    lt.linear = true, lt.sun_color = {4, 3, 2}, lt.sun_strength = 1;
    const auto full = light::cabin_bounce(lt, 1);
    CHECK(full.x > 0 && full.x < 0.2f * 4 && std::fabs(full.x - 2 * full.z) < 1e-5f);
    CHECK(std::fabs(light::cabin_bounce(lt, 0.5f).x - 0.5f * full.x) < 1e-6f && light::cabin_bounce(lt, 0).x == 0);
    lt.sun_strength = 0;
    CHECK(light::cabin_bounce(lt, 1).x == 0);
    lt.sun_strength = 1, lt.linear = false;
    CHECK(light::cabin_bounce(lt, 1).x == 0);
    // The ambient light in a cabin: all of it by day, as AC has it.
    CHECK(light::cabin_ambient(0) == 1 && std::fabs(light::cabin_ambient(1) - 0.55f) < 1e-6f && render::Lighting{}.cabin_ambient == 1);
}

// The eyes' exposure (light/exposure.h): metered in a window about the way ahead, followed over a second or so.
TEST(light_exposure) {
    using gt3r::render::Vec3;
    constexpr int kSide = 16;
    const auto near_to = [](double a, double b, double by) { CHECK(std::fabs(a - b) <= by); };
    // A world of one light: its logarithm, whichever way.
    std::vector<Vec3> even(size_t(6 * kSide * kSide), Vec3{0.25f, 0.25f, 0.25f});
    for (const Vec3 way : {Vec3{0, 0, 1}, Vec3{1, 0, 0}, Vec3{-1, 0, -1}}) near_to(light::metered(even, kSide, way, 25), -2, 0.01);
    // Bright ahead along each axis, dark elsewhere: met that way alone.
    const Vec3 ways[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int f = 0; f < 6; ++f) {
        std::vector<Vec3> one(size_t(6 * kSide * kSide), Vec3{0.01f, 0.01f, 0.01f});
        for (int k = 0; k < kSide * kSide; ++k) one[size_t(f * kSide * kSide + k)] = {0.5f, 0.5f, 0.5f};
        for (int g = 0; g < 6; ++g) {
            const float m = light::metered(one, kSide, ways[g], 20);
            CHECK(g == f ? m > -1.3f : m < -6);
        }
    }
    // The sky's half of each side face (its top rows) counts as much from +x as from -z: the rows run down.
    std::vector<Vec3> sky = even;
    for (int f : {0, 1, 4, 5})
        for (int k = 0; k < kSide * kSide / 2; ++k) sky[size_t(f * kSide * kSide + k)] = {1, 1, 1};
    CHECK(light::metered(sky, kSide, {1, 0.5f, 0}, 20) > light::metered(sky, kSide, {1, -0.5f, 0}, 20) + 1);
    near_to(light::metered(sky, kSide, {1, 0, 0}, 20), light::metered(sky, kSide, {0, 0, -1}, 20), 0.01);
    CHECK(light::metered({}, kSide, {0, 0, 1}, 20) == 0);
    // Woods under a bright sky, a road into the sun: the mean between them, the darker half the woods' alone. A world of one light: the same.
    float shade = 0;
    std::vector<Vec3> into_sun(size_t(6 * kSide * kSide), Vec3{1.0f / 64, 1.0f / 64, 1.0f / 64});
    for (int f : {0, 1, 4, 5})
        for (int k = 0; k < kSide * kSide / 2; ++k) into_sun[size_t(f * kSide * kSide + k)] = {1, 1, 1};
    near_to(light::metered(into_sun, kSide, {0, 0, 1}, 20, light::kBlack, &shade), -3, 0.05);
    near_to(shade, -6, 0.05);
    near_to(light::metered(even, kSide, {0, 0, 1}, 20, light::kBlack, &shade), -2, 0.01);
    near_to(shade, -2, 0.01);
    // There the toe is let up whole, the exposure little up; not where nothing is dark.
    light::Exposure road;
    road.meter(-3, -6), road.step(0.01, {});
    CHECK(road.stops() < 0.7f && light::ExposureTuning{}.toe_let_up(road.stops(), road.shade_stops()) > 1.5f);
    light::Exposure snow;
    snow.meter(-1, -1.8f), snow.step(0.01, {});
    near_to(light::ExposureTuning{}.toe_let_up(snow.stops(), snow.shade_stops()), 0, 1e-6);

    light::ExposureTuning t;
    t.strength = 0.5f, t.target = -4, t.darkest = 1, t.lightest = 1.5f, t.seconds = 1;
    light::Exposure e;
    e.step(1, t);
    CHECK(!e.met() && e.stops() == 0);
    e.meter(-5, -5), e.step(0.01, t);
    near_to(e.stops(), 0.5, 1e-5); // (the first at once)
    e.meter(-20, -20), e.step(1, t);
    near_to(e.stops(), 1.5 - std::exp(-1.0), 1e-4); // two thirds of the way to the most
    for (int k = 0; k < 100; ++k) e.step(0.1, t);
    near_to(e.stops(), 1.5, 1e-3);
    e.meter(0, 0);
    for (int k = 0; k < 100; ++k) e.step(0.1, t);
    near_to(e.stops(), -1, 1e-3);
    // By night its own aim and limits; between the two, both by their shares; neither: back to even.
    t.night = {0.5f, -8, 0.75f, 0.25f, 1, light::ExposureTuning::Curve::None};
    const auto settled = [&](float light, float by_day, float by_night) {
        e.meter(light, light);
        for (int k = 0; k < 200; ++k) e.step(0.1, t, by_day, by_night);
        return e.stops();
    };
    near_to(settled(-7, 0, 1), -0.5, 1e-3);
    near_to(settled(0, 0, 1), -0.75, 1e-3);
    near_to(settled(-12, 0, 1), 0.25, 1e-3);
    near_to(settled(-7, 0.5f, 0.5f), 0.5 * 1.5 - 0.5 * 0.5, 1e-3);
    near_to(settled(-7, 0, 0), 0, 1e-3);
    // The curves the same way: the day's fades out alone, goes over to another by way of none, or stays when it is the night's too.
    using Curve = light::ExposureTuning::Curve;
    t.curve = Curve::Aces;
    near_to(t.shader_curve_at(0, true), 5, 1e-5), near_to(t.shader_curve_at(0.75f, true), 4.25, 1e-5), near_to(t.shader_curve_at(1, false), 0, 1e-6);
    t.night.curve = Curve::Soft;
    near_to(t.shader_curve_at(0.25f, true), 4.5, 1e-5), near_to(t.shader_curve_at(0.75f, true), 0.5, 1e-5), near_to(t.shader_curve_at(1, true), 1, 1e-6);
    near_to(t.shader_curve_at(0, false), 0, 1e-6), near_to(t.shader_curve_at(0.75f, false), 0.75, 1e-6);
    t.night.curve = Curve::Aces;
    near_to(t.shader_curve_at(0.5f, true), 5, 1e-5);
    // The shader has the day's alone by day, the night's with it from the first of the dusk.
    t.night.curve = Curve::Agx;
    CHECK(t.curves_at(0, true) == 4 && t.curves_at(0.01f, true) == 12 && t.curves_at(1, true) == 12);
    CHECK(t.curves_at(0, false) == 12); // (without the day's exposure, the night's set all day)
    t.night.curve = Curve::None;
    CHECK(t.curves_at(0, true) == 4 && t.curves_at(1, true) == 4);
    t = {};
    // The reflection map the way the head looks, and the player's Tonemapping's curves unless chosen: Filmic's ACES, its toe gone as the night comes; Neutral's
    // white held.
    CHECK(t.by_head && !t.by_eyes && t.night.curve == Curve::Set && t.curve == Curve::Set);
    const light::ExposureTuning film = t.toned(true), neutral = t.toned(false);
    CHECK(film.curve == Curve::Aces && film.night.curve == Curve::AcesNight && neutral.curve == Curve::White && neutral.night.curve == Curve::White);
    near_to(film.shader_curve_at(0, true), 5, 1e-6), near_to(film.shader_curve_at(0.25f, true), -3.25, 1e-6), near_to(film.shader_curve_at(1, true), -4, 1e-6);
    near_to(film.shader_curve_at(0, false), 0, 1e-6), near_to(film.shader_curve_at(0.5f, false), -1.5, 1e-6);
    CHECK(film.curves_at(0, true) == 4 && film.curves_at(0.5f, true) == (4 | 32) && neutral.curves_at(0, true) == 2 && neutral.curves_at(1, true) == 2);
    // ACES's toe is let up where there is dark ahead, never where there is none, a middle grey staying as it is.
    near_to(t.toe_let_up(-0.5f, -0.5f), 0, 1e-6), near_to(t.toe_let_up(0.9f, 0.4f), 0.5, 1e-6), near_to(t.toe_let_up(0.8f, 1.5f), 1, 1e-6);
    near_to(t.toe_let_up(1.5f, 1.75f), 1, 1e-6), near_to(t.toe_let_up(0.6f, 1.5f), 1.9, 1e-5), near_to(t.toe_let_up(-1, 1.5f), 3, 1e-6);
    for (float toe : {0.0f, 0.5f, 1.0f, 3.0f}) near_to(light::unexposed({0.18f, 0.18f, 0.18f}, 1, 5, toe).y, 0.18, 0.004);
    CHECK(light::unexposed({0.01f, 0.01f, 0.01f}, 1, 5, 1).y < 0.7f * light::unexposed({0.01f, 0.01f, 0.01f}, 1, 5).y);
    light::ExposureTuning by_hand;
    by_hand.night.curve = Curve::None, by_hand.curve = Curve::Agx;
    CHECK(by_hand.toned(true) == by_hand);
    // Without the toe the dark is met as it is shown, the bright as ACES has it; half way there at dusk between the two.
    for (float curve : {-4.0f, -2.0f}) {
        for (float c : {0.0002f, 0.002f, 0.05f, 0.17f}) near_to(light::unexposed({c, c, c}, 1, curve).y, c, 0.001 * double(c) + 1e-6);
        near_to(light::unexposed({0.7f, 0.7f, 0.7f}, 1, curve).y, light::unexposed({0.7f, 0.7f, 0.7f}, 1, 5).y, 1e-4);
    }
    CHECK(light::unexposed({0.02f, 0.02f, 0.02f}, 1, -3.5f).y > 0.021f && light::unexposed({0.02f, 0.02f, 0.02f}, 1, -3.5f).y < light::unexposed({0.02f, 0.02f, 0.02f}, 1, 5).y);
    // The eyes' picture: one light all over is met as it is; what is ahead counts, its rows from the top.
    const gt3r::render::Vec3 eye{3, 1, -2};
    const gt3r::render::Mat4 seen = gt3r::render::inverse(gt3r::render::perspective(1.5f, 1.0f, 0.05f, 5000.0f) * gt3r::render::look_at(eye, {3, 1, 8}, {0, 1, 0}));
    std::vector<Vec3> picture(32 * 32, Vec3{0.25f, 0.25f, 0.25f});
    near_to(light::metered_eye(picture, 32, seen, eye, {0, 0, 1}, 25), -2, 0.01);
    for (size_t k = 0; k < picture.size() / 2; ++k) picture[k] = {1, 1, 1}; // the sky
    CHECK(light::metered_eye(picture, 32, seen, eye, {0, 0.4f, 1}, 15) > light::metered_eye(picture, 32, seen, eye, {0, -0.4f, 1}, 15) + 1);
    // The exposure undone: soft, white held, ACES; greys as they were, the dark and the bright.
    const auto grey_as_shown = [](float c, float gain, int which) {
        const float x = c * gain;
        if (which == 2) {
            const float v = 1.465f * x;
            return (v * (v + 0.0245786f) - 0.000090537f) / (v * (0.983729f * v + 0.4329510f) + 0.238081f);
        }
        const float w = which == 1 ? (std::max(gain, 1.0f) - 0.6f) * 2.5f : 8.5f, t = (x - 0.6f) * 2.5f;
        return x <= 0.6f ? x : 0.6f + 0.4f * t * (1 + t / (w * w)) / (1 + t);
    };
    for (int which : {0, 1, 2})
        for (float gain : {0.6f, 1.0f, 3.3f})
            for (float c : {0.02f, 0.18f, 0.5f, 0.9f}) {
                const float s = grey_as_shown(c, gain, which);
                near_to(light::unexposed({s, s, s}, gain, 1 + 2 * float(which)).y, c, 0.02 * double(c));
            }
    // AgX: a middle grey kept at every punch, the dark darker and the contrast more with it; undone the same.
    for (float punch : {0.0f, 1.0f, 2.0f}) {
        const float agx = light::ExposureTuning::shader_curve(light::ExposureTuning::Curve::Agx, punch, 1);
        near_to(agx, 7 + 10 * double(punch), 1e-5);
        near_to(light::unexposed({0.18f, 0.18f, 0.18f}, 1, agx).y, 0.18, 0.003);
    }
    near_to(light::unexposed({0.0089f, 0.0089f, 0.0089f}, 1, 17).y, 0.02, 0.0005);
    near_to(light::unexposed({0.5854f, 0.5854f, 0.5854f}, 2, 17).y, 0.5, 0.01);
    near_to(light::unexposed({0.3f, 0.2f, 0.1f}, 0, 0).x, 0.3, 1e-6);
    // The day's Enhanced's; the night's and the hard sun by hand; Vanilla's light turns all off, and leaves the tonemapping.
    light::Look l = light::Look::enhanced();
    CHECK(l.exposure && !l.night_exposure && !l.hard_sun && !light::Look::vanilla().exposure && l.filmic);
    l.filmic = false;
    CHECK(std::string(l.name()) == "enhanced");
    l.exposure = l.night_exposure = l.hard_sun = true;
    l.set_lighting(true);
    CHECK(l.exposure && l.hard_sun);
    l.set_lighting(false);
    CHECK(!l.exposure && !l.night_exposure && !l.hard_sun && !l.filmic);
}
