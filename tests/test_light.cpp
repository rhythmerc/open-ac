// The day's light around the clock (src/openac/light/day.h).
#include "test_framework.h"

#include "openac/light/day.h"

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
}
