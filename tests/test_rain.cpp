// Rain (docs/RAIN.md): its state and how it evolves, the light under it, the tyres' grip on a wet road, its sound
// and the surfaces (src/openac/light/rain.h, src/openac/sim/wet_grip.h, src/openac/sound/rain_sound.h, src/openac/render/wet.h).
#include "test_framework.h"

#include "small_car.h"
#include "args_file.h"
#include "drive.h"

#include "openac/light/clouds.h"
#include "openac/light/drops.h"
#include "openac/light/look.h"
#include "openac/light/rain.h"
#include "openac/render/rain_drops.h"
#include "openac/render/wet.h"
#include "openac/render/wet_lamps.h"
#include "openac/render/windscreen.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/track_collision.h"
#include "openac/sim/wet_grip.h"
#include "openac/sound/rain_sound.h"
#include "openac/sound/wiper_sound.h"
#include "openac/ui/rml.h"

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

using namespace openac;
namespace gr = gt3r::render;

namespace {

light::RainState after(light::RainState s, float target, double seconds, float road_c = 20) {
    for (double t = 0; t < seconds; t += 0.5) light::step_rain(s, target, 0.5, road_c);
    return s;
}

bool near(double a, double b, double within) { return std::fabs(a - b) <= within; }

} // namespace

TEST(rain_wets_and_dries_at_the_documented_rates) {
    // Heavy rain (0.5) on a dry road: wet through in about three minutes (lerp(0.3, 1.7, 0.5) = 1 a 3 minutes), the
    // intensity there within a minute.
    const light::RainState start{};
    light::RainState s = after(start, 0.5f, 60);
    CHECK(near(s.intensity, 0.5, 0.01) && s.wetness > 0.2f && s.wetness < 0.35f);
    s = after(start, 0.5f, 200);
    CHECK(s.wetness == 1.0f);
    // Standing water towards the intensity at the same factor a 30 minutes: 0.5 of it in 15.
    CHECK(near(after(start, 0.5f, 450).water, 0.25, 0.02));
    s = after(start, 0.5f, 1000);
    CHECK(near(s.water, 0.5, 1e-4) && s.wetness == 1.0f);
    // Light rain wets more slowly (0.3: 0.86 a 3 minutes).
    CHECK(after(start, 0.3f, 120).wetness < after(start, 0.5f, 120).wetness);
    // It stops: the road dries at lerp(0.3, 1.7, the road's temperature from 10 to 35 C) a 15 minutes (20 C: 0.86), the
    // water at that a 120.
    light::RainState wet{0, 1, 0.5f};
    s = after(wet, 0, 600);
    CHECK(s.intensity == 0 && near(s.wetness, 1 - 0.86 * 600 / 900, 0.01));
    // The rain itself stops within seconds of being set to none (heavy: under 10 s).
    CHECK(after(light::RainState{0.5f, 1, 0.5f}, 0, 10).intensity == 0 && after(light::RainState{0.5f, 1, 0.5f}, 0, 3).intensity > 0);
    CHECK(near(s.water, 0.5 - 0.86 * 600 / 7200, 0.005));
    CHECK(after(wet, 0, 600, 35).wetness < s.wetness); // a hot road dries faster
    CHECK(after(wet, 0, 1200).wetness == 0);
    // Nothing moves without time.
    light::RainState still = wet;
    light::step_rain(still, 0.5f, 0);
    CHECK(still == wet);
}

TEST(rain_falls_under_heavy_cover) {
    CHECK(light::rain_from_clouds(0.5f, 0.5f) == 0);
    CHECK(light::rain_from_clouds(0.5f, 0.95f) == 0.5f);
    CHECK(light::rain_from_clouds(0.5f, 0.75f) > 0 && light::rain_from_clouds(0.5f, 0.75f) < 0.5f);
    CHECK(light::rain_from_clouds(0, 1) == 0);
    // None of AC's weathers rains; rain set by hand makes the sky heavy enough to hold it.
    render::CloudWeather w;
    w.coverage = 0.35f, w.type = 0.9f, w.base = 1500;
    CHECK(w.rain == 0);
    light::raining_clouds(w, 0.4f);
    CHECK(w.rain == 0.4f && w.coverage >= 0.97f && w.type <= 0.4f && w.base < 1500);
    // A drizzle's sky a sheet with thin places and a few gaps, still raining under it.
    render::CloudWeather drizzle;
    light::raining_clouds(drizzle, 0.1f);
    CHECK(near(drizzle.coverage, 0.85, 1e-4) && light::rain_from_clouds(drizzle.rain, render::cloud_cover_at(render::CloudSky{drizzle}, 0, 0)) > 0.05f);
    CHECK(light::rain_from_clouds(w.rain, render::cloud_cover_at(render::CloudSky{w}, 0, 0)) == 0.4f);
    light::CloudOverrides o;
    o.rain = 0.2f;
    o.apply(w);
    CHECK(w.rain == 0.2f && o.any());
}

TEST(rain_named) {
    const auto a = light::rain_named("0.4");
    CHECK(a && a->intensity == 0.4f && a->wetness == 1 && a->water == 0.4f);
    const auto b = light::rain_named("0,0.8,0.2");
    CHECK(b && b->intensity == 0 && b->wetness == 0.8f && b->water == 0.2f);
    CHECK(light::rain_named("0")->wetness == 0);
    CHECK(!light::rain_named("on") && !light::rain_named(""));
}

TEST(rain_light) {
    render::Lighting clear;
    clear.sun_strength = 2, clear.sun_color = {1, 0.95f, 0.9f}, clear.ambient = {0.35f, 0.45f, 0.6f};
    clear.fog_blend = 0.3f, clear.fog_distance = 20000;
    // No rain: the light as it is.
    const render::Lighting dry = light::rain_light(clear, 0);
    CHECK(dry.sun_strength == clear.sun_strength && dry.ambient.x == clear.ambient.x && dry.fog_distance == clear.fog_distance);
    // Light rain: the sun partly hidden; from 0.2 all of it, the sky's light grey, the fog closer and thicker.
    const render::Lighting light_rain = light::rain_light(clear, 0.1f);
    CHECK(light_rain.sun_strength > 0 && light_rain.sun_strength < clear.sun_strength);
    const render::Lighting heavy = light::rain_light(clear, 0.5f);
    CHECK(heavy.sun_strength == 0 && heavy.highlight == clear.highlight); // (the lamps' highlights stay)
    CHECK(near(heavy.ambient.x, heavy.ambient.z, 1e-4) && heavy.ambient.x > 0.1f);
    CHECK(heavy.fog_distance < 3000 && heavy.fog_blend > clear.fog_blend);
    // The sky left to the procedural clouds the rain falls from: as it was.
    CHECK(heavy.sky.horizon.x == clear.sky.horizon.x && heavy.sky.cloud_light.x == clear.sky.cloud_light.x);
    // Only those parts are copied over.
    render::Lighting into = clear;
    into.sun = {0, 1, 0};
    light::copy_rain_light(heavy, into);
    CHECK(into.sun_strength == 0 && into.sun.y == 1 && into.fog_distance == heavy.fog_distance);
}

TEST(rain_switches) {
    const light::Look v = light::Look::vanilla(), e = light::Look::enhanced();
    CHECK(!v.rain && !v.wet && !v.puddles && !v.ripples && !v.rain_drops && !v.spray);
    CHECK(e.rain && e.wet && e.puddles && !e.ripples && e.rain_drops && e.spray); // (ripples on by hand: their cost)
    // It rains only from the procedural clouds (the Enhanced weather), not the game's.
    CHECK(e.raining() && !v.raining());
    light::Look game_clouds = e;
    game_clouds.clouds = light::Look::Clouds::Game;
    CHECK(!game_clouds.raining());
    CHECK(!render::Lighting{}.puddles && render::Lighting{}.landing.at_once == 0);
    light::Look l = e;
    l.spray = false;
    CHECK(std::string(l.name()) == "custom");
    CHECK(render::Lighting{}.rain == nullptr && render::Lighting{}.wetness == 0);
    // The cars' glints and wetness: Enhanced's, not Vanilla's; each a custom look alone; kept by the headset's file.
    CHECK(e.car_glints && e.car_wet && e.cabin_bounce && e.moonlit_sky && !v.moonlit_sky && !v.car_glints && !v.car_wet && !v.cabin_bounce);
    CHECK(!render::Lighting{}.car_glints && render::Lighting{}.car_wetness == 0);
    CHECK(e.sun_glare && e.sun_haze && e.sky_shade && !v.sun_glare && !v.sun_haze && !v.sky_shade);
    CHECK(!render::Lighting{}.sun_haze && !render::Lighting{}.sky.sun_glare);
    CHECK(e.simulated_sky && e.cloud_shade && !v.simulated_sky && !v.cloud_shade && !render::Lighting{}.sky.simulated && !render::Lighting{}.cloud_shadows);
    for (int k = 0; k < 2; ++k) { // (the two by hand: kept too)
        app::DriveOptions d, back;
        d.look = e, (k ? d.look.hard_sun = true : d.look.exposure = false);
        app::read_look(app::with_drive({}, d, false), back);
        CHECK(back.look == d.look);
    }
    for (int k = 0; k < 8; ++k) {
        light::Look c = e;
        (k == 0 ? c.car_glints : k == 1 ? c.car_wet : k == 2 ? c.cabin_bounce : k == 3 ? c.sun_glare : k == 4 ? c.sun_haze : k == 5 ? c.sky_shade : k == 6 ? c.simulated_sky : c.cloud_shade) = false;
        CHECK(std::string(c.name()) == "custom");
        app::DriveOptions d;
        d.look = c;
        app::DriveOptions back;
        app::read_look(app::with_drive({}, d, false), back);
        CHECK(back.look == c);
    }
}

TEST(wet_surfaces_by_the_ground_under_them) {
    using W = render::MeshSurface::Wet;
    sim::Surface pave{"PAVE", 0.95f}, grass{"GRASS", 0.6f}, sand{"SAND", 0.8f, 0.1f}, runoff{"OUT", 0.96f, 0.012f}, wall{"WALL"};
    pave.valid_track = runoff.valid_track = false; // (paved whether inside the track's limits or not)
    wall.wall = true;
    CHECK(render::paved(pave) && render::paved(runoff) && render::paved({"KERB", 0.92f}));
    CHECK(!render::paved(grass) && !render::paved(sand) && !render::paved({"GRAVEL", 0.8f}) && !render::paved(wall));
    // A 10 m square of terrain lying on the ground in 2 triangles a 1 m cell, facing up (or standing, along x and y).
    auto square = [](float y, bool standing) {
        gt3r::scene::Mesh m;
        for (int i = 0; i <= 10; ++i)
            for (int j = 0; j <= 10; ++j) {
                gt3r::scene::Vertex v;
                v.pos[0] = float(i), v.pos[1] = standing ? y + float(j) : y, v.pos[2] = standing ? 0 : float(j);
                v.normal[standing ? 2 : 1] = 1;
                m.vertices.push_back(v);
            }
        for (gt3r::u32 i = 0; i < 10; ++i)
            for (gt3r::u32 j = 0; j < 10; ++j) {
                const gt3r::u32 a = i * 11 + j, b = a + 11;
                for (gt3r::u32 k : {a, b, a + 1, a + 1, b, b + 1}) m.indices.push_back(k);
            }
        m.primitives.push_back({0, gt3r::u32(m.indices.size())});
        return m;
    };
    const float at[3] = {100, 5, -40};
    const gt3r::scene::Mesh lying = square(0.05f, false), sign = square(2, true), raised = square(3, false);
    const sim::FlatGround road_under(5, pave), grass_under(5, grass), sand_under(5, sand);
    // Its names said rough ground (the mesh named for the terrain it was cut from): paved under it, a road.
    CHECK(render::wet_kind_on_ground(lying, at, road_under, W::Rough) == W::Road);
    CHECK(render::wet_kind_on_ground(lying, at, road_under, W::Plain) == W::Road);
    // On grass and sand, rough ground whatever its names.
    CHECK(render::wet_kind_on_ground(lying, at, grass_under, W::Road) == W::Rough);
    CHECK(render::wet_kind_on_ground(lying, at, sand_under, W::Plain) == W::Rough);
    // Off the ground: a sign named for the road is no road; a level mesh up in the air keeps what its names say.
    CHECK(render::wet_kind_on_ground(sign, at, road_under, W::Road) == W::Plain);
    CHECK(render::wet_kind_on_ground(sign, at, road_under, W::Plain) == W::Plain);
    CHECK(render::wet_kind_on_ground(raised, at, road_under, W::Road) == W::Road);
    CHECK(render::wet_kind_on_ground(raised, at, grass_under, W::Rough) == W::Rough);
    // AC's multilayer shader named for nothing: tarmac on paved ground, terrain off it (Black Cat County's mountains,
    // its material "base" on meshes "EnvHI_018" and the like, far from its ground).
    CHECK(render::wet_kind_on_ground(lying, at, road_under, W::Layered) == W::Road);
    CHECK(render::wet_kind_on_ground(lying, at, grass_under, W::Layered) == W::Rough);
    CHECK(render::wet_kind_on_ground(raised, at, road_under, W::Layered) == W::Rough);
    CHECK(render::wet_kind_on_ground(gt3r::scene::Mesh{}, at, road_under, W::Layered) == W::Rough);
}

TEST(wet_surfaces) {
    using W = render::MeshSurface::Wet;
    CHECK(render::wet_kind_named("ksMultilayer_fresnel_nm", "asph", "1ROAD") == W::Road);
    CHECK(render::wet_kind_named("ksMultilayer_fresnel_nm", "base", "EnvHI_018") == W::Layered);
    CHECK(render::wet_kind_named("ksPerPixel", "Kerb_red", "x") == W::Road);
    CHECK(render::wet_kind_named("ksPerPixel", "mat01", "PITLANE_3") == W::Road);
    CHECK(render::wet_kind_named("ksGrass", "anything", "road") == W::Rough);
    CHECK(render::wet_kind_named("ksMultilayer_fresnel_nm", "grass_mix", "x") == W::Rough);
    CHECK(render::wet_kind_named("ksPerPixel", "Sand", "x") == W::Rough);
    CHECK(render::wet_kind_named("ksPerPixel", "concrete_wall", "BARRIER") == W::Plain);
    // The material's name before the mesh's: a road cut into pieces of terrain is a road.
    CHECK(render::wet_kind_named("ksPerPixelMultiMap_NMDetail", "Road", "Terrain_LOW_5_SUB1") == W::Road);
    CHECK(render::wet_kind_named("ksPerPixelMultiMap", "pave", "Terrain_LOW_2_SUB2") == W::Rough);
    // Dry: as it was.
    render::WetMaterial dry;
    dry.ambient = 0.4f, dry.diffuse = 0.6f, dry.specular = 0.2f, dry.exponent = 20;
    render::WetMaterial m = dry;
    render::wet_material(m, W::Road, 0, 0);
    CHECK(m.ambient == dry.ambient && m.diffuse == dry.diffuse && m.specular == dry.specular && m.exponent == dry.exponent && m.fresnel_max == 0 &&
          m.water == 0 && m.water_specular == 0);
    // A wet road: darker by 35%, glossier, the water mirroring over it (more on standing water); its own reflection
    // as it was.
    render::wet_material(m, W::Road, 1, 0);
    CHECK(std::fabs(m.diffuse - 0.6f * 0.65f) < 1e-5f && m.exponent >= 60 && m.specular > dry.specular);
    CHECK(m.water > 0.2f && m.fresnel_max == 0 && m.water_specular == 0.4f);
    render::WetMaterial puddled = dry;
    render::wet_material(puddled, W::Road, 1, 1);
    CHECK(puddled.water > m.water && puddled.water <= 0.6f && puddled.exponent > m.exponent && puddled.diffuse < m.diffuse);
    // AC's tarmac: its glare raised, not a second specular.
    render::WetMaterial tarmac = dry;
    tarmac.specular = 0, tarmac.glare_max = 0.2f;
    render::wet_material(tarmac, W::Road, 1, 0);
    CHECK(tarmac.specular == 0 && tarmac.glare_max == 0.5f && tarmac.water_specular == 0);
    // A reflection of its own (weighed by its picture's alpha or its txMaps' blue) kept, the water's over it.
    render::WetMaterial glossy = dry;
    glossy.fresnel_c = 0.1f, glossy.fresnel_max = 0.8f, glossy.fresnel_alpha = true;
    render::wet_material(glossy, W::Road, 1, 1);
    CHECK(glossy.fresnel_max == 0.8f && glossy.fresnel_c == 0.1f && glossy.fresnel_alpha && glossy.water == puddled.water);
    // Grass darker by half, no shine; the rest darker by 35% and a little glossier.
    render::WetMaterial grass = dry, wall = dry;
    render::wet_material(grass, W::Rough, 1, 1);
    render::wet_material(wall, W::Plain, 1, 1);
    CHECK(std::fabs(grass.diffuse - 0.3f) < 1e-5f && grass.specular == dry.specular && grass.exponent == dry.exponent && grass.fresnel_max == 0 &&
          grass.water == 0);
    CHECK(std::fabs(wall.diffuse - 0.39f) < 1e-5f && wall.exponent > dry.exponent && wall.fresnel_max == 0 && wall.water == 0);
}

TEST(wet_cars) {
    render::WetMaterial paint; // (the Miata's ext_chassis)
    paint.specular = 0.5f, paint.exponent = 50, paint.fresnel_c = 0.07f, paint.fresnel_exp = 3.5f, paint.fresnel_max = 0.5f, paint.fresnel_alpha = true;
    render::WetMaterial tyre; // (its ext_tyre)
    tyre.ambient = 0.3f, tyre.diffuse = 0.4f, tyre.specular = 0.2f, tyre.exponent = 25, tyre.fresnel_exp = 5, tyre.fresnel_max = 0.03f;
    // Dry: as it was.
    render::WetMaterial m = paint;
    render::wet_car_material(m, 0);
    CHECK(m.fresnel_c == paint.fresnel_c && m.fresnel_max == paint.fresnel_max && m.exponent == paint.exponent && m.water == 0 && m.darker == 0);
    // Paint wet through: its reflection three times square on, rising sooner, and sharper; water's mirror and
    // highlight over it; a little darker.
    render::wet_car_material(m, 1);
    CHECK(std::fabs(m.fresnel_c - 0.21f) < 1e-5f && m.fresnel_max == 1 && m.fresnel_exp == 1.75f && m.exponent == 100 && m.specular == 0.75f);
    CHECK(m.water == 0.5f && m.water_specular == 0.25f && std::fabs(m.darker - 0.15f) < 1e-5f && m.fresnel_alpha);
    // A tyre: darker by 30%, glossier, water's mirror over it.
    render::WetMaterial t = tyre;
    render::wet_car_material(t, 1);
    CHECK(std::fabs(t.darker - 0.3f) < 1e-5f && t.exponent == 40 && t.specular == 0.3f && t.water == 0.5f && t.fresnel_max == 0.06f &&
          t.fresnel_exp == 5);
    // Halfway: between.
    render::WetMaterial half = tyre;
    render::wet_car_material(half, 0.5f);
    CHECK(half.darker > 0.1f && half.darker < 0.2f && half.exponent > tyre.exponent && half.exponent < 40 && half.water == 0.25f);
}

TEST(puddles) {
    render::WetMaterial dry;
    dry.ambient = 0.4f, dry.diffuse = 0.6f, dry.specular = 0.2f, dry.exponent = 20;
    // Dry: none, nothing damp.
    const render::PuddleShading none = render::puddle_shading(dry, 0, 0);
    CHECK(none.stands >= 1e4f && none.whole <= -1e4f && none.damp_gloss == 1 && none.pool_color == 1);
    // Wet through without standing water: no puddles, nothing damp (the film whole wherever the map has it).
    const render::PuddleShading film = render::puddle_shading(dry, 1, 0);
    CHECK(film.stands >= 1e4f && film.whole < -40 && film.film_water == 0);
    // Standing water: puddles in dips the shallower the more of it, from the deepest; the standing water's look
    // gathered into them, a quarter of it left over the road between.
    const render::PuddleShading some = render::puddle_shading(dry, 1, 0.3f), more = render::puddle_shading(dry, 1, 0.8f);
    CHECK(some.stands > more.stands && some.stands > 3 && some.stands < 12);
    CHECK(render::puddle_shading(dry, 1, 1).stands < 0); // (all of it: over more than half a level road)
    CHECK(std::fabs(more.film_water - 0.2f) < 1e-6f);
    // Standing water is darker than the wet road around it, a level mirror of water, sharper than the road's gloss.
    render::WetMaterial wet = dry;
    render::wet_material(wet, render::MeshSurface::Wet::Road, 1, more.film_water);
    CHECK(more.pool_color < 1 && more.pool_color > 0.5f && more.pool_water == 1 && more.pool_exponent > wet.exponent);
    // Drying: the drained parts go damp first (a higher depth past which the film is whole), lighter and less glossy.
    const render::PuddleShading drying = render::puddle_shading(dry, 0.5f, 0.3f), dryer = render::puddle_shading(dry, 0.2f, 0.1f);
    CHECK(drying.whole > film.whole && dryer.whole > drying.whole && dryer.whole > 0);
    CHECK(drying.damp_color > 1 && drying.damp_gloss < 1 && drying.damp_gloss > 0);
}

TEST(rain_landing_far) {
    // Drops landing: Marshall and Palmer's sizes at Gunn and Kinzer's speeds. At 10 mm/h about 4,500 a square metre a
    // second, of which about 90 over 2.2 mm (docs/RAIN.md "Sound"); more of every size the harder it rains.
    CHECK(light::drops_landing(10, 0) > 4000 && light::drops_landing(10, 0) < 5200);
    CHECK(light::drops_landing(10, 2.2) > 70 && light::drops_landing(10, 2.2) < 120);
    CHECK(light::drops_landing(40, 1.5) > light::drops_landing(10, 1.5) && light::drops_landing(10, 1.5) > light::drops_landing(1, 1.5));
    CHECK(light::fall_speed(2) > 6 && light::fall_speed(2) < 7);
    // Rain landing on the road: none without rain; a drizzle's few drops, heavy rain's many: those of 1.5 mm and more,
    // each ringing out for 0.4 s (heavy rain at 0.5: some 180 a square metre at once), a splash for the first tenth of a
    // second or so.
    CHECK(light::rain_landing(0).at_once == 0);
    const light::RainLanding drizzle = light::rain_landing(0.1f), light_rain = light::rain_landing(0.3f), heavy = light::rain_landing(0.5f);
    CHECK(drizzle.at_once > 0 && drizzle.at_once < 5);
    CHECK(light_rain.at_once > 5 * drizzle.at_once && heavy.at_once > 2 * light_rain.at_once);
    CHECK(heavy.at_once > 120 && heavy.at_once < 240 && heavy.light > 0);
    CHECK(heavy.life * heavy.splash > 0.05f && heavy.life * heavy.splash < 0.2f);
    // A ripple's crest a few centimetres across, tilting the water by a few degrees; a light rain's finest cells hold
    // under one drop at a time.
    CHECK(heavy.radius > 0.02f && heavy.radius < 0.15f && heavy.tilt > 0 && heavy.tilt < 0.5f);
    CHECK(light_rain.at_once * heavy.cell * heavy.cell < 1);
}

TEST(wet_lamps) {
    // The map's directions: the upper half of the sphere folded onto the square and back, the zenith at its middle, the
    // horizon on its edge.
    for (const gr::Vec3 r : {gr::Vec3{0, 1, 0}, gr::normalize(gr::Vec3{0.3f, 0.05f, -0.9f}), gr::normalize(gr::Vec3{-0.7f, 0.4f, 0.2f}),
                             gr::normalize(gr::Vec3{0.1f, 0.01f, 1})}) {
        float u = 0, v = 0;
        render::wet_lamps_uv(r, u, v);
        CHECK(u >= 0 && u <= 1 && v >= 0 && v <= 1);
        CHECK(gr::length(render::wet_lamps_direction(u, v) - r) < 1e-4f);
    }
    float u = 0, v = 0;
    render::wet_lamps_uv({0, 1, 0}, u, v);
    CHECK(near(u, 0.5, 1e-6) && near(v, 0.5, 1e-6));
    render::wet_lamps_uv({1, 0, 0}, u, v);
    CHECK(near(u, 1, 1e-6) && near(v, 1, 1e-6));
    // Which lamps: not the player's own headlamps, not those under the road, the brightest as seen first.
    std::vector<render::Light> lights(4);
    lights[0].position = {0, 8, 30}, lights[0].color = {1, 0.7f, 0.3f}, lights[0].range = 35, lights[0].spot = 140;
    lights[1].position = {0, 1, 2}, lights[1].color = {2, 2, 2}, lights[1].kept = true, lights[1].spot = 56;
    lights[1].direction = {0, 0, 1};
    lights[2].position = {5, -3, 20}, lights[2].color = {1, 1, 1};
    lights[3].position = {0, 8, 60}, lights[3].color = {1, 0.7f, 0.3f}, lights[3].range = 35, lights[3].spot = 140;
    const std::vector<render::WetLamp> picked = render::pick_wet_lamps(lights, {0, 1.1f, 0}, 0);
    CHECK(picked.size() == 2);
    CHECK(picked.size() == 2 && picked[0].at[2] == 30 && picked[1].at[2] == 60 && picked[0].at[1] == 8 - 1.1f);
    // A spot's glare: in its cone as its light, outside it a share as far as it faces the point, none behind it.
    render::Light street;
    street.spot = 140, street.direction = {0, -1, 0};
    CHECK(near(render::wet_lamp_glare(street, {0, -1, 0}), 1, 1e-6));
    const float side = render::wet_lamp_glare(street, gr::normalize(gr::Vec3{1, -0.3f, 0}));
    CHECK(side > 0 && side < 1);
    CHECK(render::wet_lamp_glare(street, {0, 1, 0}) == 0);
    CHECK(render::wet_lamps_exponent(0) == 60 && render::wet_lamps_exponent(1) == 180);
}

TEST(rain_drops_and_spray) {
    // More drops as it rains harder, fewer as the eyes go faster; none without rain.
    CHECK(render::rain_drop_count(0, 0) == 0);
    const int drizzle = render::rain_drop_count(0.1f, 0), heavy = render::rain_drop_count(0.6f, 0);
    CHECK(drizzle > 0 && drizzle < heavy && heavy == 20000);
    CHECK(std::abs(render::rain_drop_count(0.6f, 60) * 3 - heavy) <= 3); // (a third, rounded)
    CHECK(render::rain_drop_count(1.0f, 0) <= 24000);
    // Drizzle's drops fall slower than a downpour's.
    CHECK(render::rain_fall_speed(0.05f) < 4 && render::rain_fall_speed(0.5f) == 8.5f && render::rain_fall_speed(1) == 8.5f);
    // Spray: none at 0; thick, a greyer, closer fog.
    render::Lighting l;
    l.fog = {0.4f, 0.45f, 0.5f}, l.fog_blend = 0.3f, l.fog_distance = 2000;
    render::Lighting none = l;
    light::spray_fog(none, 0);
    CHECK(none.fog_blend == l.fog_blend && none.fog_distance == l.fog_distance && none.fog.x == l.fog.x);
    light::spray_fog(l, 1);
    CHECK(std::fabs(l.fog_blend - 0.92f) < 1e-5f && std::fabs(l.fog_distance - 50) < 1e-3f);
    CHECK(std::fabs(l.fog.x - l.fog.z) < 0.05f);
}

TEST(splash_rings) {
    using L = render::SplashLayout;
    // The near square alone at a reach of 9 m: the near count, in one 18 m square.
    const L alone = render::splash_layout(0.6f, 0, 9);
    CHECK(alone.rings == 1 && alone.sections == 1 && alone.total == 6000 && alone.total == render::rain_splash_count(0.6f, 0));
    CHECK(alone.section[0].x0 == -9 && alone.section[0].x1 == 9 && alone.section[0].z0 == -9 && alone.section[0].z1 == 9);
    CHECK(render::splash_layout(0, 0, 36).total == 0);
    // Out to 36 m: two rings, each twice as far out, its splashes twice the size, a quarter as dense, crowns alone.
    const L l = render::splash_layout(0.6f, 0, 36);
    CHECK(l.rings == 3 && l.sections == 9);
    CHECK(l.ring[1].inner == 9 && l.ring[1].outer == 18 && l.ring[2].inner == 18 && l.ring[2].outer == 36);
    CHECK(l.ring[1].scale == 2 && l.ring[2].scale == 4 && l.ring[0].ripples && !l.ring[1].ripples && !l.ring[2].ripples);
    CHECK(near(l.ring[1].rate * 4, l.ring[0].rate, 1e-3) && near(l.ring[2].rate * 16, l.ring[0].rate, 1e-3));
    // Each ring's slots tile it without gaps or overlaps (a pinwheel about the square within, from where it fades in),
    // as many as its rate over its area for its period; the slots numbered in turn.
    int next = 0;
    for (int k = 0; k < l.sections; ++k) {
        const L::Section& q = l.section[k];
        CHECK(q.first == next && q.count > 0);
        next += q.count;
        const L::Ring& r = l.ring[q.ring];
        CHECK(std::abs(q.count - r.rate * (q.x1 - q.x0) * (q.z1 - q.z0) * r.period) <= 0.5f);
    }
    CHECK(next == l.total);
    for (int ring = 1; ring < 3; ++ring) {
        float area = 0;
        for (int k = 0; k < l.sections; ++k)
            if (l.section[k].ring == ring) area += (l.section[k].x1 - l.section[k].x0) * (l.section[k].z1 - l.section[k].z0);
        const float a = L::kFade * l.ring[ring].inner, b = l.ring[ring].outer;
        CHECK(near(area, 4 * b * b - 4 * a * a, 1e-2));
        for (float x = -b + 0.25f; x < b; x += 0.5f)
            for (float z = -b + 0.25f; z < b; z += 0.5f) {
                int in = 0;
                for (int k = 0; k < l.sections; ++k) {
                    const L::Section& q = l.section[k];
                    in += q.ring == ring && x > q.x0 && x < q.x1 && z > q.z0 && z < q.z1;
                }
                CHECK(in == (std::max(std::fabs(x), std::fabs(z)) > a ? 1 : 0));
            }
    }
    // Their share of the view the same at every distance out to where the last fades (the rings' weights sum to 1 and
    // each splash's size squared times its rate is the near square's), then fading out by the reach.
    for (float r = 0; r <= 36; r += 0.25f) {
        float cover = 0, weights = 0;
        for (int k = 0; k < l.rings; ++k) {
            const float w = render::splash_ring_weight(l.ring[k], r);
            weights += w, cover += w * l.ring[k].rate * l.ring[k].scale * l.ring[k].scale;
        }
        if (r <= L::kFade * 36) CHECK(near(weights, 1, 1e-5) && near(cover, l.ring[0].rate, l.ring[0].rate * 1e-3));
        else CHECK(weights < 1);
    }
    CHECK(render::splash_ring_weight(l.ring[2], 36) == 0 && render::splash_ring_weight(l.ring[1], 5) == 0);
    // Their count: the rings' crowns each about a fifth of the near square's slots (a short period, no ripples), so the
    // whole about 1.4 times the near square alone; faster, the near square's fall most (the far ground stays in view).
    CHECK(l.total > 8000 && l.total < 9000);
    const L fast = render::splash_layout(0.6f, 48, 36);
    CHECK(fast.section[0].count == render::rain_splash_count(0.6f, 48));
    CHECK(near(fast.ring[1].rate * 3, l.ring[1].rate, 1e-3) && near(fast.ring[2].rate * 2, l.ring[2].rate, 1e-3));
    CHECK(fast.ring[2].rate * fast.ring[2].scale * fast.ring[2].scale > fast.ring[0].rate * 2);
    // Reach clamped: past 36 m as at 36, under 9 as at 9.
    CHECK(render::splash_layout(0.6f, 0, 100).total == l.total && render::splash_layout(0.6f, 0, 3).total == alone.total);
}

// The splashes' tuning by hand (the headset's debug panel, --splash-tuning): the defaults lay them out as without it,
// its text read back as it was, a ring's size and the fades taken into the layout.
TEST(splash_tuning) {
    using L = render::SplashLayout;
    const L plain = render::splash_layout(0.6f, 0, 36);
    CHECK(plain.ring[0].fade_out == L::kFade * 9 && plain.ring[1].fade_in == L::kFade * 9 && plain.ring[2].fade_out == L::kFade * 36);
    render::SplashTuning t;
    CHECK(render::read_splash_tuning(render::splash_tuning_text(t), t) && t == render::SplashTuning{});
    CHECK(render::read_splash_tuning("crowns=0.5,ring3=6,outer=0.9,sky=0.25,beam=0.6", t));
    CHECK(t.beam == 0.6f && t.beam_range == 1 && t.crown_alpha == 0.5f && t.ring_size[1] == 6 && t.outer_fade == 0.9f && t.haze_light == 0.25f && t.knee == 0.8f && t.crown_unlit == 0.74f);
    render::SplashTuning back;
    CHECK(render::read_splash_tuning(render::splash_tuning_text(t), back) && back == t);
    CHECK(!render::read_splash_tuning("crowns=", back) && !render::read_splash_tuning("glow=1", back) &&
          !render::read_splash_tuning("crowns", back) && back == t);
    const L tuned = render::splash_layout(0.6f, 0, 36, t);
    CHECK(tuned.ring[2].scale == 6 && tuned.ring[1].scale == 2 && near(tuned.ring[2].fade_out, 0.9f * 36, 1e-4));
    CHECK(tuned.total == plain.total && tuned.ring[2].rate == plain.ring[2].rate);
    CHECK(render::splash_ring_weight(tuned.ring[2], 30) == 1 && render::splash_ring_weight(plain.ring[2], 30) < 1);
}

TEST(wet_grip) {
    using sim::TyreKind;
    CHECK(sim::tyre_kind("Slick Medium") == TyreKind::Slick && sim::tyre_kind("Semislicks") == TyreKind::Semislick);
    CHECK(sim::tyre_kind("Street") == TyreKind::Treaded && sim::tyre_kind("Rain") == TyreKind::Rain);
    CHECK(sim::tyre_kind("Medium") == TyreKind::Slick && sim::tyre_kind("Intermediate") == TyreKind::Rain && sim::tyre_kind("") == TyreKind::Treaded);
    for (TyreKind k : {TyreKind::Treaded, TyreKind::Semislick, TyreKind::Slick, TyreKind::Rain}) CHECK(sim::wet_grip(0, 0, k) == 1);
    const double road = sim::wet_grip(1, 0.5, TyreKind::Treaded), slick = sim::wet_grip(1, 0.5, TyreKind::Slick), rain = sim::wet_grip(1, 0.5, TyreKind::Rain);
    CHECK(slick < road && road < rain && rain < 1 && slick > 0.2);
    CHECK(sim::wet_grip(1, 0, TyreKind::Treaded) > road); // standing water takes more
    CHECK(sim::wet_grip(1, 0, TyreKind::Treaded, true) < sim::wet_grip(1, 0, TyreKind::Treaded));
}

TEST(wet_grip_stops_a_car_later) {
    // From 20 m/s on full brakes, on a dry road and a wet one: the wet stop longer.
    const auto stop = [](double wetness, double water) {
        const sim::FlatGround ground;
        sim::CarSim car(sim::read_car_spec(small_car_files(), "small"), ground);
        car.place({0, 0, 0}, {0, 0, 1});
        car.set_wet(wetness, water);
        for (int i = 0; i < 500; ++i) car.step({}); // settled
        car.set_motion({0, 0, 20}, {0, 0, 0});
        sim::Controls c;
        c.brake = 1;
        const double z0 = car.state().position.z;
        for (int i = 0; i < 5000 && car.speed() > 0.5; ++i) car.step(c);
        return car.state().position.z - z0;
    };
    const double dry = stop(0, 0), wet = stop(1, 0.5);
    CHECK(dry > 5 && wet > dry * 1.15);
    CHECK(stop(0, 0) == dry); // dry is as it was
}

TEST(rain_sound_loops) {
    const sound::Clip a = sound::make_rain_loop(sound::RainLoop::AroundHeavy, 1, 8000, 3);
    CHECK(a.channels == 4 && a.frames == 8000 && a.pcm.size() == 32000);
    // Not silent, not clipped, the same for the same seed, another for another.
    int peak = 0;
    double energy = 0;
    for (const auto v : a.pcm) peak = std::max(peak, std::abs(int(v))), energy += double(v) * double(v);
    CHECK(peak > 20000 && peak <= 32767 && energy / double(a.pcm.size()) > 1e5);
    CHECK(sound::make_rain_loop(sound::RainLoop::AroundHeavy, 1, 8000, 3).pcm == a.pcm);
    CHECK(sound::make_rain_loop(sound::RainLoop::AroundHeavy, 1, 8000, 4).pcm != a.pcm);
    // Its channels: the rain about the eyes four ways of the world, the roof's halves, the glass's four panels, the
    // spray's two sides.
    using L = sound::RainLoop;
    CHECK(sound::rain_loop_channels(L::Puddles) == 4 && sound::rain_loop_channels(L::RoofLight) == 2 &&
          sound::rain_loop_channels(L::GlassHeavy) == sound::kRainGlass && sound::rain_loop_channels(L::Tyres) == 2);
    // Seamless, each kind and channel: the step from its last frame to its first no larger than its steps within. Each
    // channel heard (none silent), and each its own sound: little alike from one to the next (their correlation small).
    for (int k = 0; k < int(L::Count); ++k) {
        const sound::Clip c = sound::make_rain_loop(L(k), 1, 8000, 3);
        const size_t n = size_t(c.channels);
        CHECK(c.channels == sound::rain_loop_channels(L(k)));
        for (size_t ch = 0; ch < n; ++ch) {
            double step = 0, power = 0;
            for (size_t i = n + ch; i < c.pcm.size(); i += n) step = std::max(step, std::fabs(double(c.pcm[i]) - double(c.pcm[i - n])));
            for (size_t i = ch; i < c.pcm.size(); i += n) power += double(c.pcm[i]) * double(c.pcm[i]);
            CHECK(step > 0 && power > 0 && std::fabs(double(c.pcm[ch]) - double(c.pcm[c.pcm.size() - n + ch])) <= step);
        }
        double ab = 0, aa = 0, bb = 0;
        for (size_t i = 0; i + 1 < c.pcm.size(); i += n) {
            const double x = c.pcm[i], y = c.pcm[i + 1];
            ab += x * y, aa += x * x, bb += y * y;
        }
        const double correlation = ab / std::sqrt(aa * bb + 1e-9);
        CHECK(correlation < (k == int(L::Tyres) || k == int(L::TyresWater) || k == int(L::RoofLight) || k == int(L::RoofHeavy) ? 0.8 : 0.3));
    }
    // Light rain is sparser than heavy: its loudest moments stand further out of its level (a larger crest factor).
    const auto crest = [](const sound::Clip& c) {
        double s = 0, p = 0;
        for (const auto v : c.pcm) s += double(v) * double(v), p = std::max(p, std::fabs(double(v)));
        return p / std::sqrt(s / double(c.pcm.size()));
    };
    CHECK(crest(sound::make_rain_loop(L::RoofLight, 2, 8000, 3)) > crest(sound::make_rain_loop(L::RoofHeavy, 2, 8000, 3)));
    CHECK(crest(sound::make_rain_loop(L::GlassLight, 2, 8000, 3)) > crest(sound::make_rain_loop(L::GlassHeavy, 2, 8000, 3)));
    // The rates: drizzle, light, heavy (mm/h).
    CHECK(light::rain_rate(0.1f) < 1 && light::rain_rate(0.3f) > 2.5f && light::rain_rate(0.3f) < 7.6f && light::rain_rate(0.5f) > 7.6f);
    // Played as it rains, stopped as it stops: a voice each channel.
    sound::Mixer mixer(8000);
    std::vector<float> out0(2 * 4000);
    {
        sound::RainSound rain(mixer, 1);
        rain.update({}, 0.02f);
        CHECK(mixer.voices() == 0);
        rain.update({0.5f, 1, 0, 30, false, false}, 0.02f);
        CHECK(mixer.voices() == 10); // the rain around (light and heavy crossfaded, four ways each) and the tyres (two sides)
        rain.update({0.5f, 1, 0, 30, true, false}, 0.02f);
        CHECK(mixer.voices() == 22); // and from inside the roof (two halves) and the glass (four panels), light and heavy
        sound::RainHeard open{0.5f, 1, 0, 30, true, false};
        open.roofed = false;
        rain.update(open, 0.02f);
        for (int i = 0; i < 4; ++i) mixer.mix(out0.data(), 4000); // (the roof faded out over a second)
        CHECK(mixer.voices() == 18); // an open car: no roof
        rain.update({0.5f, 1, 0, 30, true, false}, 0.02f);
        std::vector<float> out(2 * 4000);
        mixer.mix(out.data(), 4000);
        double sum = 0;
        for (float v : out) sum += std::fabs(v);
        CHECK(sum > 1);
        // Standing water, outside: the puddles and the tyres' slosh, and drops on the puddles near one at a time.
        for (int i = 0; i < 50; ++i) rain.update({0.5f, 1, 0.6f, 30, false, false}, 0.02f);
        CHECK(mixer.voices() > 16);
        // Under a bridge parked: no roof, no glass, no drops near.
        rain.update({0.5f, 1, 0.6f, 0, true, true}, 0.02f);
        for (int i = 0; i < 4; ++i) mixer.mix(out.data(), 4000); // (the others faded out over a second)
        CHECK(mixer.voices() <= 12);
    }
    std::vector<float> out(2 * 8000);
    mixer.mix(out.data(), 8000); // (stopped with the sound)
    CHECK(mixer.voices() == 0);
}

// A sound placed about the head (sound/listener.h ear_gains): louder in the ear on its side, the sides swapped as the
// head turns, the same in both from straight above, a little quieter from behind.
TEST(rain_sound_panned_by_the_head) {
    const sound::Listener ahead{{0, 0, 0}, {-1, 0, 0}, {0, 0, 1}};   // facing +z, the right ear toward -x
    const sound::Listener left{{0, 0, 0}, {0, 0, 1}, {1, 0, 0}};     // turned 90 degrees to the left (facing +x)
    const gr::Vec3 to_right{-2, 0, 0}, to_left{2, 0, 0}, above{0, 1, 0}, front{0, 0, 2}, back{0, 0, -2};
    const sound::EarGains r = sound::ear_gains(ahead, to_right);
    CHECK(r.right > 1.4f && r.left < 1e-3f);
    const sound::EarGains l = sound::ear_gains(ahead, to_left);
    CHECK(l.left > 1.4f && l.right < 1e-3f);
    // Turned left: what was ahead is to the right, what was to the left ahead (both ears alike).
    const sound::EarGains t = sound::ear_gains(left, front);
    CHECK(t.right > 1.4f && t.left < 1e-3f);
    const sound::EarGains t2 = sound::ear_gains(left, to_left);
    CHECK(near(t2.left, 1, 1e-4) && near(t2.right, 1, 1e-4));
    // Above: both ears alike, whichever way it faces; the same power as from the side (equal-power).
    for (const sound::Listener& e : {ahead, left}) {
        const sound::EarGains u = sound::ear_gains(e, above);
        CHECK(near(u.left, u.right, 1e-5) && near(u.left * u.left + u.right * u.right, r.left * r.left + r.right * r.right, 1e-4));
    }
    // Behind: both ears alike, 3 dB under ahead; no face known: no difference.
    const sound::EarGains f = sound::ear_gains(ahead, front), b = sound::ear_gains(ahead, back);
    CHECK(near(b.left, b.right, 1e-5) && near(20 * std::log10(b.left / f.left), -3, 0.1));
    const sound::Listener unknown{{0, 0, 0}, {-1, 0, 0}};
    CHECK(near(sound::ear_gains(unknown, back).left, sound::ear_gains(unknown, front).left, 1e-6));
    // Nowhere (at the ear itself): both alike.
    CHECK(sound::ear_gains(ahead, {0, 0, 0}).left == 1 && sound::ear_gains(ahead, {0, 0, 0}).right == 1);
}

// The rain's sounds placed (sound/rain_sound.h): the rain about the eyes fixed in the world as the head turns, the
// car's roof and glass on the car, each glass panel by the drops it takes.
TEST(rain_sound_placed_about_the_head) {
    using L = sound::RainLoop;
    const gr::Vec3 eyes{0.37f, 1.1f, -0.2f};
    const sound::RainCabin cabin = sound::typical_cabin(eyes);
    const auto heard = [&](float yaw_degrees, const gr::Vec3& velocity, const gr::Mat4& car) {
        sound::RainHeard h{0.5f, 1, 0, gr::length(velocity), true, false};
        const float yaw = yaw_degrees * 3.14159265f / 180;
        const gr::Vec3 right = car.transform_point({-std::cos(yaw), 0, std::sin(yaw)}) - car.transform_point({0, 0, 0});
        const gr::Vec3 forward = car.transform_point({std::sin(yaw), 0, std::cos(yaw)}) - car.transform_point({0, 0, 0});
        h.ear = {car.transform_point(eyes), right, forward};
        sound::place_cabin(h, cabin, car, velocity);
        return h;
    };
    const gr::Mat4 still = gr::Mat4::identity();
    // The rain about the eyes: its four ways the world's, whichever way the head and the car face; the one toward the
    // world's +x on the left of a head facing +z, ahead of one turned to face +x.
    for (int c = 0; c < 4; ++c) {
        const gr::Vec3 a = sound::rain_heard_from(L::AroundHeavy, c, heard(0, {}, still));
        const gr::Vec3 b = sound::rain_heard_from(L::AroundHeavy, c, heard(90, {}, gr::rotate_y(1.0f)));
        CHECK(gr::length(a - b) < 1e-5f);
    }
    const gr::Vec3 east = sound::rain_heard_from(L::AroundHeavy, 1, heard(0, {}, still));
    CHECK(east.x > 5 && sound::ear_gains(heard(0, {}, still).ear, east).left > 1.3f);
    const sound::EarGains turned = sound::ear_gains(heard(90, {}, still).ear, east);
    CHECK(near(turned.left, turned.right, 0.05));
    // The car's: on the car, turning with it. The windscreen ahead of the eyes (to the right of the left seat's: louder
    // in the right ear), in the right ear alone once the head turns left; the left window in the left ear.
    const sound::RainHeard h0 = heard(0, {}, still), h90 = heard(90, {}, still);
    const sound::EarGains w0 = sound::ear_gains(h0.ear, sound::rain_heard_from(L::GlassHeavy, sound::Windscreen, h0));
    const sound::EarGains w90 = sound::ear_gains(h90.ear, sound::rain_heard_from(L::GlassHeavy, sound::Windscreen, h90));
    CHECK(w0.right > w0.left && w0.left > 0.3f && w90.right > 1.1f && w90.left < 0.3f);
    const sound::EarGains window = sound::ear_gains(h0.ear, sound::rain_heard_from(L::GlassHeavy, sound::LeftGlass, h0));
    CHECK(window.left > 1.2f && window.right < 0.3f);
    // The roof from a seat in the car's middle: its two halves over the head, together as loud in both ears facing ahead
    // or to the side, within 1.5 dB turned halfway (one half a little behind); from the left seat too (its halves the
    // part over the head).
    for (const float yaw : {0.0f, 90.0f, -45.0f}) {
        sound::RainHeard m{0.5f, 1, 0, 0, true, false};
        const float a = yaw * 3.14159265f / 180;
        m.ear = {{0, 1.1f, -0.2f}, {-std::cos(a), 0, std::sin(a)}, {std::sin(a), 0, std::cos(a)}};
        sound::place_cabin(m, sound::typical_cabin({0, 1.1f, -0.2f}), still, {});
        double l = 0, r = 0;
        for (int c = 0; c < 2; ++c) {
            const gr::Vec3 d = sound::rain_heard_from(L::RoofHeavy, c, m);
            const sound::EarGains e = sound::ear_gains(m.ear, d);
            CHECK(d.y > 0.25f);
            l += e.left * e.left, r += e.right * e.right;
        }
        CHECK(std::fabs(10 * std::log10(l / r)) < (yaw == -45.0f ? 1.5 : 0.01));
    }
    const gr::Vec3 over = sound::rain_heard_from(L::RoofLight, 0, h0);
    CHECK(over.y > 0.25f && near(over.x, 0.25, 1e-4) && near(over.z, 0, 1e-4));
    // The car turned in the world (by 1 radian): the windscreen still where it is from a head facing ahead in it.
    const gr::Mat4 yawed = gr::rotate_y(1.0f);
    const sound::RainHeard hy = heard(0, {}, yawed);
    const sound::EarGains wy = sound::ear_gains(hy.ear, sound::rain_heard_from(L::GlassHeavy, sound::Windscreen, hy));
    CHECK(near(wy.left, w0.left, 1e-3) && near(wy.right, w0.right, 1e-3));
    // The drops each panel takes: level ground's 1 at any speed; the windscreen more the faster, the rear glass less;
    // a side window more as the car slides toward it.
    CHECK(near(sound::panel_flux({0, 1, 0}, {0, 0, 0}), 1, 1e-6) && near(sound::panel_flux({0, 1, 0}, {0, 0, 30}), 1, 1e-6));
    CHECK(sound::panel_flux(cabin.facing[sound::Windscreen], {0, 0, 30}) > 3 * sound::panel_flux(cabin.facing[sound::Windscreen], {}));
    CHECK(sound::panel_flux(cabin.facing[sound::RearGlass], {0, 0, 10}) == 0);
    CHECK(sound::panel_flux(cabin.facing[sound::LeftGlass], {5, 0, 20}) > 2 * sound::panel_flux(cabin.facing[sound::RightGlass], {5, 0, 20}));
    const sound::RainHeard fast = heard(0, {0, 0, 30}, still);
    CHECK(fast.glass_drops[sound::Windscreen] > 3 * h0.glass_drops[sound::Windscreen]);
    CHECK(fast.glass_drops[sound::RearGlass] < h0.glass_drops[sound::RearGlass] && fast.glass_drops[sound::RearGlass] > 0);
    // Heard: the windscreen alone from a seat in the car's middle: in both ears alike facing ahead, in the right ear
    // turned 90 degrees to the left, in the left turned to the right.
    const sound::RainCabin middle = sound::typical_cabin({0, 1.1f, -0.2f});
    const auto ears = [&](float yaw_degrees) {
        sound::Mixer mixer(8000);
        sound::RainSound rain(mixer, 1);
        for (int k = 0; k < int(L::Count); ++k) rain.kind_level[k] = k == int(L::GlassLight) || k == int(L::GlassHeavy) ? 1.0f : 0.0f;
        std::vector<float> out(2 * 400);
        double l = 0, r = 0;
        const float yaw = yaw_degrees * 3.14159265f / 180;
        sound::RainHeard h{0.5f, 1, 0, 0, true, false};
        h.ear = {{0, 1.1f, -0.2f}, {-std::cos(yaw), 0, std::sin(yaw)}, {std::sin(yaw), 0, std::cos(yaw)}};
        sound::place_cabin(h, middle, still, {});
        for (int g = 1; g < sound::kRainGlass; ++g) h.glass_drops[g] = 0;
        for (int f = 0; f < 60; ++f) {
            rain.update(h, 0.05f);
            mixer.mix(out.data(), 400);
            if (f >= 10)
                for (size_t i = 0; i < out.size(); i += 2) l += double(out[i]) * out[i], r += double(out[i + 1]) * out[i + 1];
        }
        return 10 * std::log10(r / std::max(l, 1e-12)); // the right ear over the left, dB
    };
    const double facing = ears(0), left_turned = ears(90), right_turned = ears(-90);
    std::printf("    the windscreen alone, the right ear over the left: %.1f dB facing ahead, %.1f turned left, %.1f turned right\n", facing,
                left_turned, right_turned);
    CHECK(std::fabs(facing) < 1 && left_turned > 15 && right_turned < -15);
}

TEST(wiper_sound) {
    // A thock each stroke begun: leaving park and turning back at the far end, two a cycle, whatever the frame's length;
    // none parked, none as a cycle ends into park.
    const auto strokes = [](double per_second, double frame, double seconds, double pause) {
        double phase = 0, wait = 0;
        int n = 0;
        for (double t = 0; t < seconds; t += frame) {
            const double was = phase;
            if (phase > 0 || (wait -= frame) <= 0) {
                phase += frame * per_second;
                if (phase >= 1) phase = 0, wait = pause;
            }
            n += sound::wiper_strokes(was, phase, 0.5);
        }
        return n;
    };
    CHECK(strokes(0.75, 1.0 / 90, 4.3, 0) == 2 * 3 + 1);  // 45 a minute: three cycles whole and a fourth begun
    CHECK(strokes(0.75, 1.0 / 36, 4.3, 0) == 2 * 3 + 1);  // the same at the Quest's rate
    CHECK(strokes(0.75, 1.0 / 60, 7.5, 5) == 2 * 2);      // intermittent: a cycle, 5 s parked, the next
    CHECK(sound::wiper_strokes(0, 0, 0.5) == 0 && sound::wiper_strokes(0.9, 0, 0.5) == 0);
    CHECK(sound::wiper_strokes(0.45, 0.55, 0.5) == 1 && sound::wiper_strokes(0, 0.01, 0.5) == 1);
    // The water the blade meets: none for no drops since it last passed and no rain, more for more; in rain, glass just
    // wiped keeps a film, more in heavier rain.
    CHECK(sound::wiper_water(0, 0) == 0 && sound::wiper_water(0.05f, 0) < sound::wiper_water(0.3f, 0) && sound::wiper_water(2, 0) > 0.99f);
    CHECK(sound::wiper_water(0, 0.1f) < sound::wiper_water(0, 0.3f) && near(sound::wiper_water(0, 0.6f), 0.7, 1e-4));
    CHECK(sound::wiper_water(0.1f, 0.3f) > sound::wiper_water(0.1f, 0));
    // The blade on the glass: louder the drier (the swish and the scrape together), far under a thock; its chirp only
    // dry and at the slower speeds; nothing parked.
    sound::WiperHeard h;
    h.moving = true, h.speed = 1.0f, h.out = 0.5f;
    const auto blade = [&](float water, float speed) {
        sound::WiperHeard x = h;
        x.water = water, x.speed = speed;
        const sound::WiperMix m = sound::wiper_mix(x);
        return std::sqrt(m.swish * m.swish + m.scrape * m.scrape);
    };
    CHECK(blade(0, 1) > blade(0.5f, 1) && blade(0.5f, 1) > blade(1, 1) && blade(0, 1) > 2 * blade(1, 1));
    CHECK(blade(0, 1) < 0.02f * sound::wiper_mix(h).thock);
    h.water = 0, h.speed = 0.5f;
    CHECK(sound::wiper_mix(h).chirp > 0);
    h.water = 1;
    CHECK(sound::wiper_mix(h).chirp == 0);
    h.moving = false;
    const sound::WiperMix parked = sound::wiper_mix(h);
    CHECK(parked.swish == 0 && parked.scrape == 0 && parked.thock == 0 && parked.chirp == 0);
    // The thock louder at the slow speed; the far end's quieter, at the fast speed higher; no chirp at the fast speed.
    h.moving = true, h.water = 0;
    sound::WiperHeard f = h;
    f.fast = true;
    const sound::WiperMix slow_mix = sound::wiper_mix(h), fast_mix = sound::wiper_mix(f);
    CHECK(fast_mix.thock < slow_mix.thock && slow_mix.far_thock < 0.7f && fast_mix.far_pitch > 1.4f && fast_mix.chirp == 0);
    // Its loops: seamless, not silent, the same for the same seed.
    for (int k = 0; k < int(sound::WiperLoop::Count); ++k) {
        const sound::Clip c = sound::make_wiper_loop(sound::WiperLoop(k), 8000, 3);
        CHECK(c.channels == 1 && c.frames >= 8000);
        double step = 0, energy = 0;
        for (size_t i = 1; i < c.pcm.size(); ++i) step = std::max(step, std::fabs(double(c.pcm[i]) - double(c.pcm[i - 1])));
        for (const auto v : c.pcm) energy += double(v) * double(v);
        CHECK(step > 0 && std::fabs(double(c.pcm[0]) - double(c.pcm.back())) <= step && energy / double(c.pcm.size()) > 1e6);
        CHECK(sound::make_wiper_loop(sound::WiperLoop(k), 8000, 3).pcm == c.pcm);
    }
    // The chirp: short, the same for the same seed.
    const sound::Clip chirp = sound::make_wiper_chirp(8000, 3);
    CHECK(chirp.frames > 0 && chirp.frames <= 8000 * 3 / 10 + 1 && sound::make_wiper_chirp(8000, 3).pcm == chirp.pcm);
    // A thock: short and low, most of it in its first 60 ms.
    const sound::Clip t = sound::make_wiper_thock(0, 8000, 3);
    double early = 0, all = 0;
    for (size_t i = 0; i < t.pcm.size(); ++i) (i < 480 ? early : all) += double(t.pcm[i]) * double(t.pcm[i]);
    CHECK(early > 0.85 * (early + all));
    // Played as the wipers go (made in code: no recordings): the blade as it moves, a thock a stroke; on a frame parked
    // between cycles it runs on; parked longer, all of it stops. On dry glass, the far end's thock, then its chirp.
    sound::Mixer mixer(8000);
    std::vector<float> out(2 * 400);
    {
        sound::WiperSound wipers(mixer, nullptr, 1);
        sound::WiperHeard w;
        wipers.update(w, 0.02f);
        CHECK(mixer.voices() == 0);
        w.moving = true, w.speed = 1.0f, w.out = 0.3f, w.water = 0.5f, w.strokes = 1;
        wipers.update(w, 0.02f);
        const size_t moving = mixer.voices();
        CHECK(moving >= 3); // the swish, the scrape, the thock
        mixer.mix(out.data(), 400);
        w.moving = false, w.speed = 0, w.out = 0, w.strokes = 0;
        wipers.update(w, 0.02f);
        mixer.mix(out.data(), 400);
        CHECK(mixer.voices() >= 2);
        for (int i = 0; i < 20; ++i) wipers.update(w, 0.02f), mixer.mix(out.data(), 400);
        CHECK(mixer.voices() == 0);
        w.moving = true, w.speed = 0.5f, w.out = 0.95f, w.water = 0, w.strokes = 1;
        wipers.update(w, 0.01f);
        mixer.mix(out.data(), 80);
        w.strokes = 0;
        for (int k = 1; k < 50; ++k) wipers.update(w, 0.01f), mixer.mix(out.data(), 80);
        CHECK(mixer.voices() == 2); // at 0.5 s: the scrape and the chirp (the thock over)
    }
}

namespace {

// The wipers as Drive runs them (45 or 65 cycles a minute, parked a frame between cycles, `pause` s between them
// intermittent; the blades out as a cosine, turning back at a half), `frame` s a frame for `seconds`: the cues heard.
std::vector<sound::WiperCue> wiper_cues(bool fast, double frame, double seconds, double pause, float turn = 0.5f) {
    const double per_second = (fast ? 65.0 : 45.0) / 60;
    sound::WiperSchedule schedule;
    std::vector<sound::WiperCue> all, cues;
    double phase = 0, wait = 0;
    for (double t = 0; t < seconds; t += frame) {
        const double was = phase;
        if (phase > 0 || (wait -= frame) <= 0) {
            phase += frame * per_second;
            if (phase >= 1) phase = 0, wait = pause;
        }
        sound::WiperHeard h;
        h.moving = phase > 0, h.fast = fast, h.cycle = float(1 / per_second), h.turn = turn;
        h.out = h.moving ? float(0.5 - 0.5 * std::cos(6.283185307 * phase)) : 0.0f;
        h.strokes = sound::wiper_strokes(was, phase, turn);
        schedule.step(h, cues);
        all.insert(all.end(), cues.begin(), cues.end());
    }
    return all;
}

int count(const std::vector<sound::WiperCue>& cues, sound::WiperThock thock) {
    int n = 0;
    for (const sound::WiperCue& c : cues) n += c.thock == thock;
    return n;
}

} // namespace

TEST(wiper_recordings) {
    using T = sound::WiperThock;
    // The schedule: at a steady speed a near thock and a stroke out as each cycle begins (the parked frame between
    // cycles no rest), a far thock and a stroke back at the turn, whatever the frame's length; each stroke as long as
    // its share of the cycle.
    for (const double frame : {1.0 / 90, 1.0 / 36}) {
        const std::vector<sound::WiperCue> c = wiper_cues(false, frame, 4.3, 0);
        CHECK(count(c, T::SlowNear) == 4 && count(c, T::SlowFar) == 3 && count(c, T::Park) == 0 && c.size() == 7);
        for (const sound::WiperCue& q : c)
            CHECK(q.stroke && q.out == (q.thock == T::SlowNear) && near(q.seconds, 2.0 / 3, 1e-3));
    }
    // Intermittent: a cycle, the rest's thock as it parks (no stroke), 5 s parked, the next.
    const std::vector<sound::WiperCue> inter = wiper_cues(false, 1.0 / 60, 7.5, 5);
    CHECK(count(inter, T::SlowNear) == 2 && count(inter, T::SlowFar) == 2 && count(inter, T::Park) == 1);
    CHECK(inter.size() == 5 && inter[2].thock == T::Park && !inter[2].stroke);
    // The fast speed's thocks; a turn short of the middle shares the cycle so (65 a minute: 0.923 s).
    const std::vector<sound::WiperCue> fast = wiper_cues(true, 1.0 / 72, 2, 0, 0.4f);
    CHECK(count(fast, T::FastNear) == 3 && count(fast, T::FastFar) == 2 && count(fast, T::SlowNear) == 0);
    CHECK(near(fast[0].seconds, 0.4 * 60 / 65, 1e-3) && near(fast[1].seconds, 0.6 * 60 / 65, 1e-3));
    // A long frame in which the turn passed and the cycle ended: the far end's thock, then (parked on) the rest's.
    {
        sound::WiperSchedule schedule;
        std::vector<sound::WiperCue> cues;
        sound::WiperHeard h;
        h.moving = true, h.out = 0.8f, h.strokes = 0;
        schedule.step(h, cues);
        h.moving = false, h.out = 0, h.strokes = sound::wiper_strokes(0.45, 0, 0.5);
        schedule.step(h, cues);
        CHECK(cues.size() == 1 && cues[0].thock == T::SlowFar && !cues[0].out);
        h.strokes = 0;
        schedule.step(h, cues);
        CHECK(cues.size() == 1 && cues[0].thock == T::Park);
        schedule.step(h, cues);
        CHECK(cues.empty());
    }
    // The clip for a stroke: the speed whose clip is nearest its length, played a little faster or slower to fill it
    // (0.8 to 1.25 times).
    const float lengths[2] = {0.667f, 0.462f};
    sound::WiperFit f = sound::wiper_fit(lengths, 2, 0.667f);
    CHECK(f.index == 0 && near(f.speed, 1, 1e-4));
    f = sound::wiper_fit(lengths, 2, 0.6f);
    CHECK(f.index == 0 && near(f.speed, 0.667 / 0.6, 1e-3));
    f = sound::wiper_fit(lengths, 2, 0.5f);
    CHECK(f.index == 1 && near(f.speed, 0.462 / 0.5, 1e-3));
    f = sound::wiper_fit(lengths, 2, 2.0f);
    CHECK(f.index == 0 && near(f.speed, 0.8, 1e-4));
    f = sound::wiper_fit(lengths, 2, 0.2f);
    CHECK(f.index == 1 && near(f.speed, 1.25, 1e-4));
    // Their level: a little louder dry; the squeak only on drying glass (none wetter than 0.6), at the slow speed.
    sound::WiperHeard g;
    g.moving = true, g.speed = 0.5f;
    g.water = 0;
    const sound::WiperMix dry = sound::wiper_mix(g);
    g.water = 0.7f;
    const sound::WiperMix wet = sound::wiper_mix(g);
    g.water = 0, g.fast = true;
    CHECK(dry.recorded > wet.recorded && wet.recorded > 0 && dry.squeak > 0 && wet.squeak == 0 && sound::wiper_mix(g).squeak == 0);
    // The recordings (assets/sounds/wipers): all there, mono, the strokes as long as the game's (45 and 65 a minute),
    // the thocks short; none from a folder without them.
    CHECK(!sound::load_wiper_clips("no/such/folder"));
    const std::shared_ptr<const sound::WiperClips> clips = sound::load_wiper_clips(ui::asset("sounds/wipers"));
    CHECK(clips != nullptr);
    if (!clips) return;
    for (int w = 0; w < 2; ++w)
        for (int t = 0; t < sound::WiperClips::kTakes; ++t) {
            const sound::Clip& slow = *clips->strokes[0][w][t], &quick = *clips->strokes[1][w][t];
            CHECK(slow.channels == 1 && near(double(slow.frames) / slow.rate, 40.0 / 60, 0.005));
            CHECK(quick.channels == 1 && near(double(quick.frames) / quick.rate, 30.0 / 65, 0.005));
        }
    for (const auto& t : clips->thocks) CHECK(t && t->channels == 1 && t->frames < t->rate * 3 / 10);
    CHECK(clips->squeak && clips->squeak->frames < clips->squeak->rate * 6 / 10 && clips->thock_peak > 0.3f);
    // Played: as loud as the sound made in code (its rms over a few cycles, the rest of the mix the same: within 1 dB),
    // slow and fast, wet and dry; never more than a few voices (each stroke's let go as the next begins).
    const auto rms = [&](std::shared_ptr<const sound::WiperClips> with, bool quick, float water) {
        sound::Mixer m(16000);
        sound::WiperSound wipers(m, with, 1);
        const double per_second = (quick ? 65.0 : 45.0) / 60, frame = 1.0 / 50;
        double phase = 0, sum = 0;
        std::vector<float> block(2 * 320);
        size_t n = 0;
        for (double t = 0; t < 4; t += frame) {
            const double was = phase;
            phase += frame * per_second;
            if (phase >= 1) phase = 0;
            sound::WiperHeard h;
            h.moving = phase > 0, h.fast = quick, h.water = water, h.cycle = float(1 / per_second);
            h.out = h.moving ? float(0.5 - 0.5 * std::cos(6.283185307 * phase)) : 0.0f;
            h.speed = h.moving ? float(0.35 * 1.745 * 3.14159265 * std::fabs(std::sin(6.283185307 * phase)) * per_second) : 0.0f;
            h.strokes = sound::wiper_strokes(was, phase, 0.5);
            wipers.update(h, float(frame));
            m.mix(block.data(), 320);
            for (float v : block) sum += double(v) * v, ++n;
            CHECK(m.voices() <= 8);
        }
        return 10 * std::log10(sum / double(n) + 1e-20);
    };
    for (const bool quick : {false, true})
        for (const float water : {0.0f, 1.0f}) {
            const double made = rms(nullptr, quick, water), recorded = rms(clips, quick, water);
            std::printf("    wipers %s, %s: made in code %.1f dB, recorded %.1f dB\n", quick ? "fast" : "slow", water > 0 ? "wet" : "dry", made, recorded);
            CHECK(std::fabs(recorded - made) < 1);
        }
}

// The windscreen (render/windscreen.h): a car of a sloped pane ahead of the eyes and a flat dash below it, and a wiper
// turning on the pane.
namespace {

gt3r::scene::Mesh quad(const gr::Vec3& a, const gr::Vec3& b, const gr::Vec3& c, const gr::Vec3& d, bool glass) {
    gt3r::scene::Mesh m;
    const gr::Vec3 n = gr::normalize(gr::cross(b - a, d - a));
    for (const gr::Vec3& p : {a, b, c, d}) {
        gt3r::scene::Vertex v;
        v.pos[0] = p.x, v.pos[1] = p.y, v.pos[2] = p.z, v.normal[0] = n.x, v.normal[1] = n.y, v.normal[2] = n.z;
        m.vertices.push_back(v);
    }
    m.indices = {0, 1, 2, 0, 2, 3};
    gt3r::scene::Primitive p;
    p.index_count = 6, p.flags = glass ? gt3r::scene::kAlphaBlend : 0;
    m.primitives.push_back(p);
    return m;
}

} // namespace

TEST(windscreen_found_from_the_eyes_and_wiped) {
    // The pane: 1.4 m across, from (y 0.9, z 0.8) up to (y 1.4, z 0.3), so leaning back 45 degrees; the eyes at y 1.1.
    gt3r::scene::Model car;
    car.meshes.push_back(quad({-0.7f, 0.9f, 0.8f}, {0.7f, 0.9f, 0.8f}, {0.7f, 1.4f, 0.3f}, {-0.7f, 1.4f, 0.3f}, true));
    car.meshes.push_back(quad({-0.7f, 0.8f, 0.2f}, {0.7f, 0.8f, 0.2f}, {0.7f, 0.8f, 0.8f}, {-0.7f, 0.8f, 0.8f}, false));
    const auto glass = render::find_windscreen(car, {0, 1.1f, -0.2f});
    CHECK(glass.has_value());
    if (!glass) return;
    CHECK(glass->meshes.size() == 1 && glass->meshes[0] == 0);
    // Its frame: z out of it (ahead and up), y up along it, x across; the pane's extent 1.4 m by 0.71 m (and 2 cm more).
    const gr::Vec3 out = glass->from_car.transform_point({0, 1, 1}) - glass->from_car.transform_point({0, 0, 0});
    CHECK(near(out.z, std::sqrt(2.0f), 1e-3));
    CHECK(near(glass->hi[0] - glass->lo[0], 1.44, 1e-3) && near(glass->hi[1] - glass->lo[1], 0.5f * std::sqrt(2.0f) + 0.04f, 1e-3));
    // No glass ahead (an open car): none.
    gt3r::scene::Model open;
    open.meshes.push_back(car.meshes[1]);
    CHECK(!render::find_windscreen(open, {0, 1.1f, -0.2f}).has_value());
    // A wiper: a blade along the pane's foot, turned up it about a pivot at its left end, 0 to 90 degrees and back;
    // the cells it covers at the top of its sweep are the pane's left side, and over its cycle about a quarter of the pane
    // (the quarter circle of 0.7 m in 1.44 x 0.75 m).
    gt3r::scene::Model blade;
    blade.meshes.push_back(quad({-0.7f, 0.92f, 0.78f}, {0.0f, 0.92f, 0.78f}, {0.0f, 0.93f, 0.77f}, {-0.7f, 0.93f, 0.77f}, false));
    const gr::Vec3 pivot{-0.7f, 0.92f, 0.78f}, axis = gr::normalize({0, 1, 1});
    std::vector<std::vector<gr::Mat4>> frames;
    for (int f = 0; f < 64; ++f) {
        const float a = 3.14159265f / 2 * (f < 32 ? f / 32.0f : (64 - f) / 32.0f), s = std::sin(a / 2);
        frames.push_back({gr::translate(pivot) * gr::rotate_quat(std::cos(a / 2), axis.x * s, axis.y * s, axis.z * s) * gr::translate(-pivot)});
    }
    const auto cells = render::wiper_cells(*glass, {&blade}, frames);
    CHECK(cells.size() == 64);
    std::vector<bool> swept(size_t(render::Windscreen::kCellsX * render::Windscreen::kCellsY), false);
    for (const auto& c : cells)
        for (const int k : c) swept[size_t(k)] = true;
    int count = 0, right = 0;
    for (size_t k = 0; k < swept.size(); ++k)
        if (swept[k]) ++count, right += int(k % render::Windscreen::kCellsX) >= render::Windscreen::kCellsX * 3 / 4;
    const float share = float(count) / float(swept.size());
    CHECK(share > 0.2f && share < 0.45f);
    CHECK(right == 0);
    // Its stroke, for its sound: parked at the first frame, furthest out at the middle (where it turns back), and along
    // the way the blade's points move on average as a point 0.35 m from the pivot does (a quarter turn: 0.55 m).
    const render::WiperStroke stroke = render::wiper_stroke({&blade}, frames);
    CHECK(stroke.out.size() == 64 && stroke.metres.size() == 64);
    CHECK(stroke.out[0] == 0 && near(stroke.out[32], 1, 1e-4) && near(stroke.turn, 0.5, 1e-9));
    CHECK(stroke.out[8] < stroke.out[16] && stroke.out[48] > stroke.out[56]);
    float path = 0;
    for (int f = 0; f < 32; ++f) path += stroke.metres[size_t(f)];
    CHECK(near(path, 0.35 * 3.14159265 / 2, 0.08));
    CHECK(render::wiper_stroke({}, frames).out.empty());
    // The drops: more the harder it rains, blown up the glass only at speed.
    CHECK(render::windscreen_drop_rate(0) == 0 && render::windscreen_drop_rate(0.5f) > render::windscreen_drop_rate(0.1f));
    CHECK(render::windscreen_flow(5) == 0 && render::windscreen_flow(55) > 0.6f);
}

// The car's other glass (render/windscreen.h find_cabin_glass): a cabin 1.4 m across about the eyes, its windscreen
// ahead, a window in each door above a solid door, a rear window behind, and what is not the outside glass: a dial's
// glass over its solid face ahead and below the eyes, a blended badge on the outside of a door (behind it, solid).
TEST(cabin_glass_found_about_the_eyes) {
    const gr::Vec3 eyes{0, 1.1f, -0.2f};
    gt3r::scene::Model car;
    car.meshes.push_back(quad({-0.7f, 0.9f, 0.8f}, {0.7f, 0.9f, 0.8f}, {0.7f, 1.4f, 0.3f}, {-0.7f, 1.4f, 0.3f}, true)); // 0 windscreen
    car.meshes.push_back(quad({0.7f, 0.95f, 0.3f}, {0.7f, 0.95f, -1.0f}, {0.7f, 1.4f, -1.0f}, {0.7f, 1.4f, 0.3f}, true)); // 1 window, +x
    car.meshes.push_back(quad({-0.7f, 0.95f, -1.0f}, {-0.7f, 0.95f, 0.3f}, {-0.7f, 1.4f, 0.3f}, {-0.7f, 1.4f, -1.0f}, true)); // 2 window, -x
    car.meshes.push_back(quad({0.7f, 0.2f, 0.8f}, {0.7f, 0.2f, -1.6f}, {0.7f, 0.95f, -1.6f}, {0.7f, 0.95f, 0.8f}, false)); // 3 door, +x
    car.meshes.push_back(quad({-0.7f, 0.2f, -1.6f}, {-0.7f, 0.2f, 0.8f}, {-0.7f, 0.95f, 0.8f}, {-0.7f, 0.95f, -1.6f}, false)); // 4 door, -x
    car.meshes.push_back(quad({0.7f, 0.9f, -1.6f}, {-0.7f, 0.9f, -1.6f}, {-0.7f, 1.35f, -1.3f}, {0.7f, 1.35f, -1.3f}, true)); // 5 rear window
    car.meshes.push_back(quad({0.7f, 1.4f, 0.3f}, {-0.7f, 1.4f, 0.3f}, {-0.7f, 1.4f, -1.3f}, {0.7f, 1.4f, -1.3f}, false)); // 6 roof
    car.meshes.push_back(quad({-0.3f, 0.75f, 0.45f}, {0.3f, 0.75f, 0.45f}, {0.3f, 0.95f, 0.45f}, {-0.3f, 0.95f, 0.45f}, true)); // 7 dial glass
    car.meshes.push_back(quad({-0.3f, 0.75f, 0.5f}, {0.3f, 0.75f, 0.5f}, {0.3f, 0.95f, 0.5f}, {-0.3f, 0.95f, 0.5f}, false)); // 8 dial face
    car.meshes.push_back(quad({0.72f, 0.6f, 0.2f}, {0.72f, 0.6f, -0.6f}, {0.72f, 0.9f, -0.6f}, {0.72f, 0.9f, 0.2f}, true)); // 9 badge
    const auto glass = render::find_windscreen(car, eyes);
    CHECK(glass.has_value() && glass->meshes == std::vector<int>{0});
    // The two windows and the rear window; not the windscreen (skipped), the dial's glass nor the badge.
    CHECK((render::find_cabin_glass(car, eyes, {0}) == std::vector<int>{1, 2, 5}));
    CHECK((render::find_cabin_glass(car, eyes, {}) == std::vector<int>{0, 1, 2, 5}));
    // Where it is, for the rain's sound on it: the windscreen's extent (1.44 by 0.75 m, facing ahead and up), each window
    // on its side (1.3 by 0.45 m, facing out), the rear window behind (1.4 by 0.54 m, facing back and up).
    if (glass) {
        const render::GlassPanels p = render::glass_panels(car, *glass, {1, 2, 5}, eyes);
        CHECK(p.roof); // (the roof at 1.4 m, 0.3 m over the eyes)
        CHECK(near(p.windscreen.area, 1.44 * (0.5 * std::sqrt(2.0) + 0.04), 0.01) && p.windscreen.facing.z > 0.6f && p.windscreen.facing.y > 0.6f);
        CHECK(near(p.windscreen.middle.z, 0.55, 0.03) && near(p.windscreen.middle.y, 1.15, 0.03));
        CHECK(near(p.left.area, 1.3 * 0.45, 1e-3) && near(p.left.middle.x, 0.7, 1e-4) && near(p.left.middle.z, -0.35, 1e-3) && p.left.facing.x > 0.99f);
        CHECK(near(p.right.area, 1.3 * 0.45, 1e-3) && near(p.right.middle.x, -0.7, 1e-4) && p.right.facing.x < -0.99f);
        CHECK(near(p.rear.area, 1.4 * std::hypot(0.45, 0.3), 1e-3) && near(p.rear.middle.z, -1.45, 1e-3) && p.rear.facing.z < -0.8f && p.rear.facing.y > 0.5f);
        // All the glass in the windscreen's mesh (one mesh for all): the same panels.
        gt3r::scene::Model one = car;
        for (const int m : {1, 2, 5}) {
            gt3r::scene::Mesh& g = one.meshes[0];
            const gt3r::scene::Mesh& w = car.meshes[size_t(m)];
            const gt3r::u32 base = gt3r::u32(g.vertices.size());
            g.vertices.insert(g.vertices.end(), w.vertices.begin(), w.vertices.end());
            for (const gt3r::u32 i : w.indices) g.indices.push_back(base + i);
        }
        one.meshes[0].primitives[0].index_count = gt3r::u32(one.meshes[0].indices.size());
        const render::GlassPanels q = render::glass_panels(one, *glass, {}, eyes);
        CHECK(near(q.left.area, p.left.area, 1e-4) && near(q.right.area, p.right.area, 1e-4) && near(q.rear.area, p.rear.area, 1e-4));
    }
    // An open car (no windows up, no roof): none.
    gt3r::scene::Model open;
    for (const int m : {3, 4, 7, 8}) open.meshes.push_back(car.meshes[size_t(m)]);
    CHECK(render::find_cabin_glass(open, eyes, {}).empty());
}

// How the drops move on the other glass (render/windscreen.h cabin_glass_drift): its axes the side glass's the car's z
// and y, the rear's x and y, the roof's x and z.
TEST(glass_drops_dry_and_run_off_once_the_rain_stops) {
    using W = render::Windscreen;
    render::GlassPast past;
    render::GlassPast::State now;
    float travel[W::kPast][4], dried[W::kPast];
    // Raining: the clock moving 0.5 a second, the running drops' slots 0.1 m/s up, the glass not drying.
    for (int i = 0; i < 100; ++i) {
        now.clock += 0.05, now.run[1] += 0.01;
        past.record(now);
    }
    past.table(now, travel, dried);
    // A drop given a whole drop back (2 s): its slot 0.2 m on since; one given now, none; none dried.
    CHECK(near(travel[W::kPast - 1][1], 0.2, 1e-3) && near(travel[0][1], 0, 1e-6) && near(travel[4][1], 0.1, 1e-3));
    CHECK(dried[0] == 0 && dried[W::kPast - 1] == 0);
    // It stops: the clock stands; a minute of drying and running on. Every drop dries alike, the newest too; its slot
    // moves on 0.6 m more (off a windscreen).
    for (int i = 0; i < 600; ++i) {
        now.dry += render::glass_drying(0, 0) * 0.1, now.run[1] += 0.001;
        past.record(now);
    }
    past.table(now, travel, dried);
    CHECK(near(dried[0], 60, 0.1) && near(dried[W::kPast - 1], 60, 0.1));
    CHECK(near(travel[0][1], 0.6, 1e-3) && near(travel[W::kPast - 1][1], 0.8, 1e-3));
    // It rains again for half a drop: the drops given now are new, the older keep their drying (none comes back).
    for (int i = 0; i < 10; ++i) {
        now.clock += 0.05;
        past.record(now);
    }
    past.table(now, travel, dried);
    CHECK(dried[0] < 0.1f && dried[2] < 0.1f && near(dried[W::kPast - 1], 60, 0.1) && dried[6] > 59);
    // The glass dries only as the rain stops, faster at speed.
    CHECK(render::glass_drying(0.5f, 0) == 0 && render::glass_drying(0, 0) == 1 && render::glass_drying(0, 15) == 2);
    // The windscreen's clinging drops: still at rest, creeping at speed (far slower than the running ones go up); more
    // of them running at speed and in heavy rain.
    const render::ScreenCling rest = render::windscreen_cling(0, 0.2f), fast = render::windscreen_cling(150 / 3.6f, 0.2f);
    CHECK(rest.speed == 0 && fast.speed > 0.01f && fast.speed < 0.1f * render::windscreen_flow(150 / 3.6f));
    CHECK(rest.running < 0.3f && fast.running > 0.4f && render::windscreen_cling(0, 0.6f).running > rest.running);
}

TEST(cabin_glass_drops_moved_by_the_air_gravity_and_braking) {
    using W = render::Windscreen;
    const gr::Vec3 down{0, -1, 0}, still{0, 0, 0};
    // At rest: running down the side and rear glass, still on the roof.
    const auto rest = render::cabin_glass_drift(still, still, down);
    CHECK(near(rest.along[W::Side][0], 0, 1e-6) && rest.along[W::Side][1] < -0.01f);
    CHECK(rest.along[W::Rear][1] < -0.01f && near(rest.along[W::Roof][0], 0, 1e-6) && near(rest.along[W::Roof][1], 0, 1e-6));
    // At 150 km/h ahead: dragged back along the side glass (and a little up) and the roof, faster than the windscreen's
    // drops go up it; the rear glass's in the wake still running down.
    const auto fast = render::cabin_glass_drift({0, 0, 150 / 3.6f}, still, down);
    CHECK(fast.along[W::Side][0] < -0.5f && fast.along[W::Side][1] > 0 && fast.along[W::Side][1] < 0.2f * -fast.along[W::Side][0]);
    CHECK(-fast.along[W::Side][0] > render::windscreen_flow(150 / 3.6f));
    CHECK(fast.along[W::Roof][1] < -0.4f && near(fast.along[W::Roof][0], 0, 1e-6));
    CHECK(fast.along[W::Rear][1] < 0 && std::fabs(fast.along[W::Rear][0]) < 1e-6f);
    // Braking hard at 30 km/h: thrown ahead along the side glass and the roof. Turning (the car's acceleration along
    // -x): thrown across the rear glass to +x; not along the side glass (it presses them on it).
    const auto braking = render::cabin_glass_drift({0, 0, 30 / 3.6f}, {0, 0, -8}, down);
    CHECK(braking.along[W::Side][0] > 0.15f && braking.along[W::Roof][1] > 0.15f);
    const auto turning = render::cabin_glass_drift({0, 0, 30 / 3.6f}, {-7, 0, 0}, down);
    CHECK(turning.along[W::Rear][0] > 0.15f && std::fabs(turning.along[W::Side][0]) < 0.05f);
    // The clinging drops: still at rest (gravity runs only the larger ones), pushed by the air at speed, far slower than
    // the running ones. A share of them runs: a few at rest, more in heavy rain, most along the side glass at speed.
    for (int k = 0; k < W::kKinds; ++k) CHECK(rest.cling[k] == 0 && rest.running[k] > 0.05f && rest.running[k] < 0.3f);
    CHECK(fast.cling[W::Side] > 0.005f && fast.cling[W::Side] < 0.1f * -fast.along[W::Side][0]);
    const auto pouring = render::cabin_glass_drift(still, still, down, 0.6f);
    CHECK(pouring.running[W::Side] > rest.running[W::Side] + 0.05f);
    CHECK(fast.running[W::Side] > 0.4f && fast.running[W::Rear] < fast.running[W::Side]);
    // The share of the windscreen's drops each kind is given: fewer on the side glass, fewer still moving; the rear
    // glass few in the wake; a roof all of them.
    CHECK(render::cabin_glass_rate(W::Side, 0) < 0.5f && render::cabin_glass_rate(W::Side, 30) < render::cabin_glass_rate(W::Side, 0));
    CHECK(render::cabin_glass_rate(W::Rear, 30) < 0.3f * render::cabin_glass_rate(W::Rear, 0));
    CHECK(render::cabin_glass_rate(W::Roof, 30) == 1.0f);
}
