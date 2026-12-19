// Procedural clouds, the CPU's half (src/openac/render/clouds.h, src/openac/light/clouds.h).
#include "test_framework.h"

#include "openac/light/clouds.h"
#include "openac/light/day.h"
#include "openac/light/look.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace openac;
namespace gr = gt3r::render;

namespace {

ac::Weather weather(float sun_high, float ambient_high, int number, float speed) {
    char curves[512], ini[256];
    std::snprintf(curves, sizeof curves,
                  "[HEADER]\nHDR_OFF_MULT=0.25\nANGLE_GAMMA=2\n[HORIZON]\nLOW=255,138,34,1.9\nHIGH=150,170,220,3.5\n"
                  "[SKY]\nLOW=30,73,167,2.8\nHIGH=30,73,167,3.0\n[SUN]\nLOW=229,140,70,%g\nHIGH=170,160,140,%g\n"
                  "[AMBIENT]\nLOW=124,124,124,18\nHIGH=105,105,105,%g\n",
                  double(sun_high * 2), double(sun_high), double(ambient_high));
    std::snprintf(ini, sizeof ini, "[CLOUDS]\nCOVER=0.9\nNUMBER=%d\nBASE_SPEED_MULT=%g\n[FOG]\nCOLOR=2,2,2\nBLEND=0.8\nDISTANCE=8000\n",
                  number, double(speed));
    return *ac::parse_weather(curves, ini);
}

const render::CloudTextures& textures() {
    static const render::CloudTextures t = render::make_cloud_textures(32, 64, 1);
    return t;
}

} // namespace

TEST(clouds_noise_tiles) {
    // Each noise repeats after its period, along each axis, and stays in its range.
    for (int i = 0; i < 50; ++i) {
        const float x = 0.37f * float(i), y = 1.3f + 0.11f * float(i), z = 2.9f - 0.07f * float(i);
        const float p = render::tiling_perlin(x, y, z, 4, 9), w = render::tiling_worley(x, y, z, 4, 9);
        CHECK(std::fabs(p - render::tiling_perlin(x + 4, y, z, 4, 9)) < 1e-4f);
        CHECK(std::fabs(p - render::tiling_perlin(x, y - 4, z + 8, 4, 9)) < 1e-4f);
        CHECK(std::fabs(w - render::tiling_worley(x, y + 4, z - 4, 4, 9)) < 1e-4f);
        CHECK(p > -1.5f && p < 1.5f && w >= 0 && w <= 1);
    }
}

TEST(clouds_textures) {
    const render::CloudTextures& t = textures();
    CHECK(t.shape_size == 32 && t.shape.size() == 32u * 32 * 32 && t.map_size == 64 && t.map.size() == 64u * 64);
    // The heaps' channel and the map's spread evenly over 0..1: a tenth of them in each tenth.
    int tenths[10] = {}, map_tenths[10] = {};
    for (uint32_t v : t.shape) ++tenths[std::min(9, int((v & 255) / 25.6))];
    for (uint32_t v : t.map) ++map_tenths[std::min(9, int((v & 255) / 25.6))];
    for (int i = 0; i < 10; ++i) {
        CHECK(std::abs(tenths[i] - int(t.shape.size()) / 10) < int(t.shape.size()) / 50);
        CHECK(std::abs(map_tenths[i] - int(t.map.size()) / 10) < int(t.map.size()) / 25);
    }
    // The same seed, the same noise; another, another.
    const render::CloudTextures again = render::make_cloud_textures(32, 64, 1), other = render::make_cloud_textures(32, 64, 2);
    CHECK(again.shape == t.shape && again.map == t.map && other.shape != t.shape && again.id != t.id);
}

TEST(clouds_density_follows_the_weather) {
    render::CloudSky sky;
    sky.textures = &textures();
    // The share of the layer's middle that holds cloud grows with the coverage; none at 0, none outside the layer.
    auto share = [&](float coverage) {
        sky.weather.coverage = coverage;
        int cloudy = 0;
        for (int i = 0; i < 40; ++i)
            for (int j = 0; j < 40; ++j)
                cloudy += render::cloud_density(sky, 0, 0, {float(i) * 410.0f, sky.weather.base + 0.3f * sky.weather.thickness, float(j) * 370.0f}) > 0;
        return float(cloudy) / 1600;
    };
    const float none = share(0), few = share(0.2f), half = share(0.5f), most = share(0.9f);
    CHECK(none == 0 && few > 0.02f && few < half && half < most && most > 0.8f);
    sky.weather.coverage = 1;
    CHECK(render::cloud_density(sky, 0, 0, {0, sky.weather.base - 10, 0}) == 0);
    CHECK(render::cloud_density(sky, 0, 0, {0, sky.weather.base + sky.weather.thickness + 10, 0}) == 0);
    // The wind carries them: drifted by d, the clouds at x are those that were at x - d.
    sky.weather.coverage = 0.6f, sky.weather.wind = 10, sky.weather.wind_heading = 90; // towards +x
    const gr::Vec3 at{1234, sky.weather.base + 400, -567};
    const float before = render::cloud_density(sky, 0, 0, at);
    sky.step(20); // 200 m
    CHECK(std::fabs(sky.drift_x - 200) < 1e-6 && std::fabs(sky.drift_z) < 1e-6);
    CHECK(std::fabs(render::cloud_density(sky, 0, 0, {at.x + 200, at.y, at.z}) - before) < 1e-5f);
    // A place's offsets carry the place: the same clouds read from (x, z) as at that far along from the origin.
    CHECK(std::fabs(render::cloud_density(sky, 150, 0, {at.x + 50, at.y, at.z}) - render::cloud_density(sky, 0, 0, {at.x + 200, at.y, at.z})) < 1e-5f);
}

TEST(clouds_shade_the_sun) {
    render::CloudSky sky;
    sky.textures = &textures();
    const gr::Vec3 up = gr::normalize({0.2f, 1, 0.1f});
    CHECK(render::cloud_light_through(sky, 0, 0, up) == 1); // no clouds
    sky.weather.coverage = 1, sky.weather.type = 0.2f, sky.weather.density = 2;
    float most = 0, least = 1;
    for (int i = 0; i < 20; ++i) {
        const float t = render::cloud_light_through(sky, double(i) * 900, 0, up);
        most = std::max(most, t), least = std::min(least, t);
    }
    CHECK(most < 0.3f); // overcast: dark everywhere
    sky.weather.coverage = 0.35f, sky.weather.type = 0.9f, sky.weather.density = 1;
    most = 0, least = 1;
    for (int i = 0; i < 60; ++i) {
        const float t = render::cloud_light_through(sky, double(i) * 700, double(i % 7) * 500, up);
        most = std::max(most, t), least = std::min(least, t);
    }
    CHECK(most > 0.99f && least < 0.3f); // broken: in sun and in shadow by turns
}

TEST(clouds_from_the_weather) {
    // None in a weather without clouds; more and flatter as the sun weakens; overcast without one.
    CHECK(light::cloud_weather(weather(20, 11, 0, 0.0015f)).coverage == 0);
    const render::CloudWeather sunny = light::cloud_weather(weather(20, 11, 40, 0.0015f)),
                               weak = light::cloud_weather(weather(6, 15, 50, 0.004f)),
                               overcast = light::cloud_weather(weather(0, 11, 45, 0.004f)),
                               heavy = light::cloud_weather(weather(0, 8, 50, 0.004f));
    CHECK(sunny.coverage > 0.25f && sunny.coverage < 0.45f && sunny.type > 0.8f);
    CHECK(weak.coverage > sunny.coverage && weak.type < sunny.type);
    CHECK(overcast.coverage >= 0.9f && overcast.type < 0.3f && heavy.coverage >= overcast.coverage && heavy.density > overcast.density);
    CHECK(std::fabs(sunny.wind - 3.75f) < 0.01f && std::fabs(weak.wind - 10) < 0.01f);
    // Set by hand: each knob given replaces the weather's.
    light::CloudOverrides o;
    o.coverage = 0.5f, o.wind_heading = 200;
    render::CloudWeather w = sunny;
    o.apply(w);
    CHECK(w.coverage == 0.5f && w.wind_heading == 200 && w.type == sunny.type && w.wind == sunny.wind);
}

TEST(clouds_switch) {
    // Vanilla keeps the game's pictures; Enhanced has ours.
    CHECK(light::Look::vanilla().clouds == light::Look::Clouds::Game);
    CHECK(light::Look::enhanced().clouds == light::Look::Clouds::Procedural);
    CHECK(light::Look::clouds_named("off") == light::Look::Clouds::Off && !light::Look::clouds_named("pictures"));
    CHECK(std::string(light::Look::name_of(light::Look::Clouds::Procedural)) == "procedural");
    light::Look l = light::Look::enhanced();
    l.clouds = light::Look::Clouds::Game;
    CHECK(std::string(l.name()) == "custom");
    // The light they are lit by: the sun's by day, the moon's by night (display space, as the weather gives it).
    const ac::Weather w = weather(20, 11, 40, 0.0015f);
    const ac::SunPath path;
    const render::Lighting day = light::day_light(w, path, 13), night = light::day_light(w, path, 1);
    CHECK(day.sky.cloud_light.x == day.sun_color.x && day.sky.cloud_light_dir.y > 0.5f);
    CHECK(night.sky.cloud_light_dir.y > 0 && gr::dot(night.sky.cloud_light_dir, night.sun) > 0.999f);
}

TEST(clouds_temporal_jitter_covers_texel) {
    // Each refresh's place within the texel: inside it, the first n spread evenly for any n (no two closer than about
    // 0.6 of the even spacing 1 / sqrt(n)), the first at its middle, their mean going to it.
    std::vector<float> xs, ys;
    for (unsigned n = 0; n < 256; ++n) {
        float x, y;
        render::cloud_jitter(n, x, y);
        CHECK(x >= -0.5f && x < 0.5f && y >= -0.5f && y < 0.5f);
        xs.push_back(x), ys.push_back(y);
    }
    CHECK(xs[0] == 0 && ys[0] == 0);
    for (size_t count : {4u, 16u, 64u, 256u}) {
        float closest = 2, mx = 0, my = 0;
        for (size_t i = 0; i < count; ++i) {
            mx += xs[i] / float(count), my += ys[i] / float(count);
            for (size_t j = 0; j < i; ++j) closest = std::min(closest, std::hypot(xs[i] - xs[j], ys[i] - ys[j]));
        }
        CHECK(closest * std::sqrt(float(count)) > 0.6f);
        CHECK(std::fabs(mx) < (count < 64 ? 0.15f : 0.02f) && std::fabs(my) < (count < 64 ? 0.15f : 0.02f));
    }
    // (the same after many refreshes: no float's fraction lost)
    float a, b, c, d;
    render::cloud_jitter(5, a, b), render::cloud_jitter(5 + (1u << 24), c, d);
    CHECK(a == c && b == d);
    render::cloud_jitter(1000003, a, b);
    CHECK(a >= -0.5f && a < 0.5f && b >= -0.5f && b < 0.5f);
}

TEST(clouds_temporal_history_follows_clouds) {
    // The shell around the earth: met straight up at its height, flat-like high up, much farther at the horizon.
    CHECK(std::fabs(render::cloud_shell_distance(1, 1500) - 1500) < 0.01f);
    CHECK(std::fabs(render::cloud_shell_distance(0.5f, 1500) - 3000) < 3); // (the earth's curve: a metre or so)
    CHECK(std::fabs(render::cloud_shell_distance(0, 1500) - std::sqrt(2 * render::CloudTextures::kPlanet * 1500.0f)) < 20);
    // Unmoved, the history is read where the texel is.
    const gr::Vec3 d = gr::normalize(gr::Vec3{0.3f, 0.7f, -0.4f});
    // (the angle between two unit directions, radians: a cache's texel is about 0.006 across)
    auto angle = [](const gr::Vec3& a, const gr::Vec3& b) { return std::atan2(gr::length(gr::cross(a, b)), gr::dot(a, b)); };
    CHECK(angle(render::cloud_history_dir(d, 2000, 80000, 0, 0), d) < 1e-5f);
    // A cloud 2 km up held in the noise, the wind and the eyes moving for a second (the cache's shift: where the noise
    // is read for the eyes now less then): where it was seen then is where the history is read for where it is now.
    render::CloudSky sky;
    sky.weather.wind = 12, sky.weather.wind_heading = 40;
    const double eyes_then[2] = {100, -50}, eyes_now[2] = {160, -50}; // (the car 60 m/s along x)
    const double then_x = eyes_then[0] - sky.drift_x, then_z = eyes_then[1] - sky.drift_z;
    sky.step(1);
    const double now_x = eyes_now[0] - sky.drift_x, now_z = eyes_now[1] - sky.drift_z;
    for (const gr::Vec3 place : {gr::Vec3{800, 2000, 1200}, gr::Vec3{-300, 2000, 150}, gr::Vec3{3000, 2000, -2500}}) {
        // (the cloud's place in the noise, the eyes' place then and now taken from it)
        const double nx = double(place.x) + then_x, nz = double(place.z) + then_z;
        const gr::Vec3 was = gr::normalize(place);
        const gr::Vec3 is = gr::normalize(gr::Vec3{float(nx - now_x), place.y, float(nz - now_z)});
        const gr::Vec3 read = render::cloud_history_dir(is, 2000, 80000, float(now_x - then_x), float(now_z - then_z));
        CHECK(angle(read, was) < 1e-4f);
        CHECK(angle(is, was) > 0.005f); // (it did move, about a texel or more)
    }
}

TEST(clouds_do_not_repeat_in_a_grid) {
    // A place and the ones a period of the heaps away: mostly not the same cloud.
    const render::CloudTextures textures = render::make_cloud_textures(32, 128);
    render::CloudSky sky;
    sky.textures = &textures;
    sky.weather.coverage = 0.2f, sky.weather.type = 0.9f;
    int cloud = 0, same = 0;
    for (int z = 0; z < 40; ++z)
        for (int x = 0; x < 40; ++x) {
            const gt3r::render::Vec3 at{float(x) * 125, sky.weather.base + 500, float(z) * 125};
            if (render::cloud_density(sky, 0, 0, at) <= 0.05f) continue;
            ++cloud;
            same += render::cloud_density(sky, 0, 0, at + gt3r::render::Vec3{5000, 0, 0}) > 0.05f;
        }
    CHECK(cloud > 50 && same < cloud * 6 / 10);
}

TEST(clouds_shadows_mapped) {
    // The map's light as a ray from the place finds it, after the eyes and the clouds have moved on too; its mean far off.
    const render::CloudTextures textures = render::make_cloud_textures(32, 128);
    render::CloudSky sky;
    sky.textures = &textures;
    sky.weather.coverage = 0.45f, sky.weather.type = 0.9f, sky.weather.wind = 20;
    const gt3r::render::Vec3 sun = gt3r::render::normalize({0.5f, 0.8f, -0.3f});
    render::CloudShadows map;
    CHECK(map.at({0, 0, 0}) == 1);
    gt3r::render::Vec3 eyes{1200, 5, -700};
    map.update(sky, eyes, sun);
    const auto compare = [&] {
        double off = 0, apart = 0;
        int n = 0;
        float least = 1, most = 0;
        for (int z = -8; z <= 8; ++z)
            for (int x = -8; x <= 8; ++x) {
                const gt3r::render::Vec3 at = eyes + gt3r::render::Vec3{float(x) * 300, 0, float(z) * 300};
                const float ray = render::cloud_light_through(sky, double(at.x), double(at.z), sun, 7), mapped = map.at(at);
                off += std::fabs(ray - mapped), apart += std::fabs(ray - map.place().mean), ++n, least = std::min(least, mapped), most = std::max(most, mapped);
            }
        CHECK(least < 0.3f && most > 0.9f);
        CHECK(off / n < 0.08 && off < 0.3 * apart);
    };
    compare();
    const unsigned was = map.version();
    for (int i = 0; i < 200; ++i) eyes.x += 1.5f, sky.step(1.0 / 36), map.update(sky, eyes, sun);
    CHECK(map.version() != was);
    compare();
    CHECK(std::fabs(map.at(eyes + gt3r::render::Vec3{9000, 0, 0}) - map.place().mean) < 1e-5f);
    // Another weather: its shadows within 16 frames.
    sky.weather.coverage = 0.55f;
    for (int i = 0; i < 16; ++i) map.update(sky, eyes, sun);
    compare();
    // A hill's side higher up nearer the sun's way: the place under it along the light has the same.
    const gt3r::render::Vec3 low = eyes + gt3r::render::Vec3{500, 0, 500}, high = low + sun * 300;
    CHECK(std::fabs(map.at(low) - map.at(high)) < 1e-3f);
}
