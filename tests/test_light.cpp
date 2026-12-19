// The day's light around the clock (src/openac/light/day.h).
#include "test_framework.h"

#include "openac/light/cabin.h"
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
        // The moon opposite; the sky's turn about its axis carries the sun along its way.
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
