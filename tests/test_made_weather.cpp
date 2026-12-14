// The Enhanced weather (src/openac/light/made_weather.h): its fog by visibility, its colours by cover, its clouds and
// the rain over them; and the drive's arguments that carry it (src/app/args_file.h).
#include "test_framework.h"

#include "openac/light/day.h"
#include "openac/light/made_weather.h"

#include "args_file.h"
#include "drive.h"

#include <cmath>

using namespace openac;

namespace {

// Two small made-up weathers, a clear one and an overcast one, each colour its own.
ac::Weather made_up_clear() {
    return *ac::parse_weather("[HEADER]\nHDR_OFF_MULT=0.3\nANGLE_GAMMA=3\n[HORIZON]\nLOW=200,100,50,2\nHIGH=100,150,200,3\n"
                              "[SKY]\nLOW=20,60,160,3\nHIGH=30,70,170,3\n[SUN]\nLOW=220,140,70,40\nHIGH=170,160,140,20\n"
                              "[AMBIENT]\nLOW=120,120,120,18\nHIGH=100,100,100,11\n",
                              "[FOG]\nCOLOR=2,2.5,3\nBLEND=0.75\nDISTANCE=8000\n");
}
ac::Weather made_up_overcast() {
    return *ac::parse_weather("[HEADER]\nHDR_OFF_MULT=0.2\nANGLE_GAMMA=2\n[HORIZON]\nLOW=140,140,140,2\nHIGH=140,140,140,2\n"
                              "[SKY]\nLOW=140,140,140,4\nHIGH=140,140,140,4\n[SUN]\nLOW=0,0,0,0\nHIGH=0,0,0,0\n"
                              "[AMBIENT]\nLOW=140,130,120,6\nHIGH=140,140,140,8\n",
                              "[FOG]\nCOLOR=1,1,1\nBLEND=0.6\nDISTANCE=12000\n[CLOUDS]\nNUMBER=50\nCOVER=0.95\nBASE_SPEED_MULT=0.004\n");
}

bool near(float a, float b, float within = 1e-4f) { return std::fabs(a - b) <= within; }
bool near(const std::array<float, 3>& a, const std::array<float, 3>& b, float within = 1e-4f) {
    return near(a[0], b[0], within) && near(a[1], b[1], within) && near(a[2], b[2], within);
}

} // namespace

TEST(made_weather_fog_by_visibility) {
    // The game's weathers' fog at their own visibilities.
    const struct {
        float km, blend, distance;
    } presets[] = {{12, 0.6f, 12000}, {8, 0.75f, 8000}, {2.7f, 0.85f, 2700}, {0.9f, 1.0f, 900}};
    for (const auto& p : presets) {
        const light::FogModel f = light::fog_at(p.km);
        CHECK(near(f.blend, p.blend) && near(f.distance, p.distance, 0.01f));
    }
    // Thicker than the heaviest: the same blend, closer; held to the range.
    CHECK(near(light::fog_at(0.5f).blend, 1) && near(light::fog_at(0.5f).distance, 500, 0.01f));
    CHECK(near(light::fog_at(0.1f).distance, 500, 0.01f) && near(light::fog_at(40).distance, 12000, 0.01f));
    // Between, thicker and closer as the visibility falls.
    float blend = 0, distance = 1e9f;
    for (float km = 12; km >= 0.5f; km *= 0.9f) {
        const light::FogModel f = light::fog_at(km);
        CHECK(f.blend >= blend && f.distance < distance);
        blend = f.blend, distance = f.distance;
    }
    // The sky whitened by the fog's share, min(1, 900 / DISTANCE): all of it at the heavy fog's 0.9 km.
    ac::Weather w = made_up_clear();
    light::set_fog(w, 0.9f);
    CHECK(near(ac::weather_light(w, 30).sky_fog, 1));
    // Its colour white once it is a fog (2.7 km and less), as it was in a clear sky (8 km and more).
    CHECK(near(w.fog_color, {3, 3, 3}));
    w = made_up_clear(), light::set_fog(w, 10);
    CHECK(near(w.fog_color, {2, 2.5f, 3}) && near(w.fog_blend, light::fog_at(10).blend));
}

TEST(made_weather_colours_by_cover) {
    const ac::Weather clear = made_up_clear(), overcast = made_up_overcast();
    // No cloud: the clear set; overcast (0.9 and more): the overcast set; neither weather's cloud pictures.
    for (const float c : {0.0f, 0.2f, 0.35f}) {
        const ac::Weather w = light::made_weather(clear, overcast, c);
        CHECK(w.sun.high == clear.sun.high && w.ambient.low == clear.ambient.low && w.hdr_off_mult == clear.hdr_off_mult);
        CHECK(w.fog_distance == clear.fog_distance && w.clouds.number == 0);
    }
    for (const float c : {0.9f, 1.0f}) {
        const ac::Weather w = light::made_weather(clear, overcast, c);
        CHECK(w.sky.low == overcast.sky.low && w.sun.high == overcast.sun.high && w.angle_gamma == overcast.angle_gamma);
        CHECK(w.fog_blend == overcast.fog_blend && w.clouds.number == 0 && w.clouds.speed == overcast.clouds.speed);
    }
    // Between: the light they give blended, the strengths in between.
    const float share = light::overcast_share(0.625f);
    CHECK(near(share, 0.5f));
    const ac::Weather half = light::made_weather(clear, overcast, 0.625f);
    const ac::WeatherLight a = ac::weather_light(clear, 90), b = ac::weather_light(overcast, 90), m = ac::weather_light(half, 90);
    for (int k = 0; k < 3; ++k) {
        CHECK(near(m.ambient[k], (a.ambient[k] + b.ambient[k]) / 2));
        CHECK(near(m.sun[k], (a.sun[k] + b.sun[k]) / 2));
        CHECK(near(m.fog[k], (a.fog[k] + b.fog[k]) / 2));
    }
    CHECK(near(half.sun.high[3], 10) && near(half.fog_distance, 10000, 0.1f));
    // More cover, less sun.
    float sun = 1e9f;
    for (float c = 0.3f; c <= 1; c += 0.05f) {
        const float s = ac::weather_light(light::made_weather(clear, overcast, c), 40).sun[1];
        CHECK(s <= sun);
        sun = s;
    }
}

TEST(made_weather_clouds_follow_cover_and_rain) {
    // The procedural clouds at the game's weathers' covers, as light::cloud_weather has them.
    CHECK(light::made_clouds(0, 10).coverage == 0);
    const render::CloudWeather few = light::made_clouds(0.35f, 10), sheet = light::made_clouds(0.9f, 10), heavy = light::made_clouds(1, 10);
    CHECK(near(few.coverage, 0.35f) && near(few.type, 0.9f) && near(few.base, 1500) && few.wind == 10);
    CHECK(near(sheet.type, 0.15f) && near(sheet.base, 900) && near(sheet.density, 1));
    CHECK(near(heavy.density, 2) && near(heavy.base, 700) && heavy.coverage == 1);
    // Rain or not, the sky as covered as the Clouds setting has it (a shower in sunshine).
    CHECK(light::sky_cover(0.4f, 0.5f, 0) == 0.4f && light::sky_cover(0.4f, 0, 0) == 0.4f && light::sky_cover(1.2f, 0.3f, 0) == 1);
    // A storm's rain covers it as hard as it rains (a sheet with thin places in a drizzle, overcast in heavy rain); its
    // own cover if more; back to it when the rain or the storm stops.
    CHECK(light::sky_cover(0.4f, 0.5f, 0.5f) == 1 && near(light::sky_cover(0.4f, 0.01f, 1), 0.85f) && light::sky_cover(0.4f, 0, 1) == 0.4f);
    CHECK(light::sky_cover(0.4f, 0.3f, 1) > 0.88f && light::sky_cover(0.4f, 0.3f, 1) < 1 && light::sky_cover(0.97f, 0.05f, 1) == 0.97f &&
          light::sky_cover(0.4f, 0.1f, 1) < light::sky_cover(0.4f, 0.4f, 1));
    // The Enhanced look: the made weather under the procedural clouds, a forced rain covering the sky.
    light::Look look = light::Look::vanilla();
    light::CloudOptions clouds;
    std::optional<light::MadeWeather> made;
    clouds.weather.coverage = 0.45f;
    app::use_weather_look(light::WeatherLook::Enhanced, look, clouds, made);
    CHECK(made && near(made->cover, 0.45f) && look.clouds == light::Look::Clouds::Procedural);
    // A forced rain: the cover as it is (a shower in sunshine; a storm's covers the sky in the drive, light::sky_cover).
    app::use_weather_look(light::WeatherLook::Enhanced, look, clouds, made);
    CHECK(made && near(made->cover, 0.45f) && near(*clouds.weather.coverage, 0.45f));
    app::use_weather_look(light::WeatherLook::Vanilla, look, clouds, made);
    CHECK(!made && look.clouds == light::Look::Clouds::Game);
}

TEST(made_weather_args_round_trip) {
    // The launcher's Enhanced weather kept in args.txt and read back: its cover, fog, rain, time and the clock's pace.
    app::DriveOptions d;
    d.made = light::MadeWeather{0.6f}, d.fog_km = 2.7f, d.hours = 22.5f, d.time_speed = 60;
    d.clouds.weather.coverage = 0.6f;
    const std::vector<std::string> lines = app::with_drive({"--weather-look", "vanilla", "--fog-km", "9", "--xr"}, d, false);
    CHECK(std::count(lines.begin(), lines.end(), "--weather-look") == 1 && std::count(lines.begin(), lines.end(), "--fog-km") == 1);
    app::DriveOptions back;
    app::read_look(lines, back);
    CHECK(back.made && near(back.made->cover, 0.6f) && back.fog_km && near(*back.fog_km, 2.7f) && back.time_speed == 60);
    CHECK(back.look == d.look && back.look.clouds == light::Look::Clouds::Procedural);
    // Raining: the cover kept as it was (a shower from a sky with gaps).
    d.rain.forced = light::rain_named("0.3");
    app::read_look(app::with_drive({}, d, false), back);
    CHECK(back.made && near(back.made->cover, 0.6f) && back.rain.forced && near(back.rain.forced->intensity, 0.3f));
    // The game's weather by name: the game's cloud pictures, nothing made.
    app::DriveOptions v;
    v.look.clouds = light::Look::Clouds::Game;
    app::DriveOptions read;
    app::read_look(app::with_drive(lines, v, false), read);
    CHECK(!read.made && read.look.clouds == light::Look::Clouds::Game && !read.fog_km && read.time_speed == 0);
    // The panel's Weather turned to Vanilla in a made weather's drive: kept as Vanilla, not made again.
    d.look.clouds = light::Look::Clouds::Game;
    app::DriveOptions after;
    app::read_look(app::with_drive({}, d, false), after);
    CHECK(!after.made && after.look.clouds == light::Look::Clouds::Game);
}

TEST(made_weather_daylight) {
    // The sun rises and sets at the same hours on any of the game's paths.
    for (const char* ini : {"", "[LIGHTING]\nSUN_PITCH_ANGLE=35\nSUN_HEADING_ANGLE=240\n", "[LIGHTING]\nSUN_PITCH_ANGLE=70\n"}) {
        const light::Daylight d = light::daylight(ac::sun_path(ini));
        CHECK(near(d.rise, 7.3f, 0.02f) && near(d.set, 18.7f, 0.02f));
    }
}
