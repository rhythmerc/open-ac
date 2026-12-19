// Custom Shaders Patch's track configs read as data (src/openac/formats/csp): INI, conditions, material adjustments.
#include "test_framework.h"

#include "base/file.h"
#include "openac/formats/csp/conditions.h"
#include "openac/formats/csp/csp_ini.h"
#include "openac/formats/csp/material_adjustments.h"
#include "openac/formats/csp/model_replacements.h"
#include "openac/formats/csp/scene_changes.h"
#include "openac/light/csp_track.h"
#include "openac/light/headlamps.h"
#include "openac/light/look.h"
#include "openac/render/lights.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

using namespace openac;

namespace {

bool near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) < e; }

} // namespace

TEST(csp_ini) {
    const csp::Ini ini = csp::parse_ini("\xEF\xBB\xBF[INCLUDE]\nINCLUDE = common/conditions.ini\n"
                                        "[_EXTENSION] DISABLE_X=1\n"
                                        "[MATERIAL_ADJUSTMENT_...] ; a comment\n"
                                        "MATERIALS = mat_a?, 'mat;b, c', \"d\" // another\n"
                                        "[material_adjustment_...]\nKEY_0=ksEmissive\nKEY_0=ksAmbient\n");
    CHECK(ini.sections.size() == 4 && ini.includes.size() == 1 && ini.includes[0] == "common/conditions.ini");
    CHECK(ini.sections[1].name == "_EXTENSION" && ini.sections[1].get("disable_x") == "1");
    CHECK(ini.starting("MATERIAL_ADJUSTMENT_").size() == 2); // each its own, in the file's order
    const std::vector<std::string> m = ini.sections[2].list("MATERIALS");
    CHECK(m.size() == 3 && m[0] == "mat_a?" && m[1] == "mat;b, c" && m[2] == "d");
    CHECK(ini.sections[3].get("KEY_0") == "ksAmbient"); // the last of a key
    // `?` any run (CSP's wiki), as `*`: the whole name.
    CHECK(csp::name_matches("mat_lamp?_head", "MAT_LAMP7_head") && csp::name_matches("mat_lamp?_head", "mat_lamp17_head"));
    CHECK(csp::name_matches("?.kn5", "ks_brands_hatch.kn5") && csp::name_matches("?lamp?", "streetlamp_2") && !csp::name_matches("lamp?", "a_lamp"));
    CHECK(csp::name_matches("mat_*_variation", "mat_wall_3_variation") && csp::name_matches("*", "x") && !csp::name_matches("a*b", "ac"));
}

TEST(csp_colors) {
    const auto a = csp::parse_color("255,147,41,0.004"); // as written
    CHECK(a && near((*a)[0], 1.02f) && near((*a)[1], 0.588f) && near((*a)[2], 0.164f));
    const auto b = csp::parse_color("0.5, 0.25, 1");
    CHECK(b && near((*b)[0], 0.5f) && near((*b)[2], 1));
    const auto c = csp::parse_color("'#ffeeaa', 20");
    CHECK(c && near((*c)[0], 20) && near((*c)[1], 0xee / 255.0f * 20));
    CHECK(!csp::parse_color("1, 2") && !csp::parse_color("lamp"));
}

TEST(csp_conditions) {
    std::vector<std::string> notes;
    const csp::Ini ini = csp::parse_ini("[CONDITION_0]\nNAME=SUN_SMOOTH\nINPUT=SUN\nLUT=(|0=0|88=0|88=1|180=1)\nLAG=0.96\n"
                                        "[CONDITION_1]\nNAME=BLINK\nINPUT=ONE\nFLASHING_FREQUENCY=1\n"
                                        "[CONDITION_2]\nNAME=ODD\nINPUT=RAIN\n"
                                        "[CONDITION_3]\nNAME=ALWAYS_ON\nINPUT=ZERO\n"
                                        "[CONDITION_4]\nNAME=SQUARE\nINPUT=ONE\nFLASHING_FREQUENCY=-2\nFLASHING_SMOOTHNESS=0\n");
    csp::Conditions c(csp::read_conditions(ini, "", notes));
    CHECK(notes.size() == 1); // RAIN: not read
    const int sun = c.find("sun_smooth"), blink = c.find("BLINK"), night = c.find("NIGHT_SHARP"), on = c.find("ALWAYS_ON");
    CHECK(sun >= 0 && blink >= 0 && night >= 0 && on >= 0 && c.find("nothing") < 0);
    // The sun 80 degrees from straight up (day), then 95 (night): the shared NIGHT_SHARP at once, the lagged one eased.
    c.update({80, 0, 0}, 0);
    CHECK(c.value(sun) == 0 && c.value(night) == 0 && c.value(on) == 0); // (the file's ALWAYS_ON in place of CSP's)
    c.update({95, 0, 0}, 1.0f / 60);
    CHECK(c.value(night) == 1 && near(c.value(sun), 0.04f));
    for (int i = 0; i < 600; ++i) c.update({95, 0, 0}, 1.0f / 60);
    CHECK(c.value(sun) > 0.99f);
    // A flash a second: off for its lower half, up at a quarter.
    c.update({95, 0, 0.25}, 0);
    CHECK(near(c.value(blink), 1));
    c.update({95, 0, 0.75}, 0);
    CHECK(c.value(blink) == 0);
    // Smoothness 0: fully on or off; a negative frequency half a cycle on.
    const int square = c.find("SQUARE");
    c.update({95, 0, 0.05}, 0);
    CHECK(c.value(square) == 0);
    c.update({95, 0, 0.3}, 0);
    CHECK(c.value(square) == 1);
}

TEST(csp_material_adjustments) {
    std::vector<std::string> notes;
    const csp::Ini ini = csp::parse_ini("[MATERIAL_ADJUSTMENT_...]\nMATERIALS=mat_lamp?_head, mat_sign\nKEY_0=ksEmissive\n"
                                        "VALUE_0=255,147,41,0.7\nVALUE_0_OFF=0,0,0\nCONDITION=NIGHT_SHARP\n"
                                        "[MATERIAL_ADJUSTMENT_...]\nACTIVE=0\nMATERIALS=mat_off\nKEY_0=ksEmissive\nVALUE_0=1,1,1\n"
                                        "[MATERIAL_ADJUSTMENT_...]\nMATERIALS=mat_wall\nKEY_0=ksSpecular\nVALUE_0_OFF=0.5\n"
                                        "[MATERIAL_ADJUSTMENT_...]\nMESHES=window_?\nKEY_0=ksEmissive\nVALUE_0=0.5,0.5,0.5\n");
    const std::vector<csp::MaterialAdjustment> a = csp::read_material_adjustments(ini, notes);
    CHECK(a.size() == 2 && notes.size() == 1); // ACTIVE=0 left out; ksSpecular not read
    CHECK(a[0].on && a[0].off && near((*a[0].on)[0], 178.5f) && (*a[0].off)[0] == 0 && a[0].condition == "NIGHT_SHARP");
    CHECK(a[1].on && !a[1].off && a[1].condition.empty());
    CHECK(csp::adjustment_for(a, "mat_lamp3_head", "x") == 0 && csp::adjustment_for(a, "mat_x", "window_2") == 1);
    CHECK(csp::adjustment_for(a, "mat_off", "x") < 0);

    // A track's config: its adjustments' glow follows the sun.
    std::vector<std::string> track_notes;
    light::CspTrack t("[MATERIAL_ADJUSTMENT_...]\nMATERIALS=mat_lamp\nKEY_0=ksEmissive\nVALUE_0=1,0.5,0\nCONDITION=NIGHT_SHARP\n"
                      "[MATERIAL_ADJUSTMENT_...]\nMATERIALS=mat_sign\nKEY_0=ksEmissive\nVALUE_0=1,1,1\nCONDITION=NO_SUCH\n",
                      "", track_notes);
    CHECK(t.adjustments() == 2 && track_notes.size() == 1);
    t.update({60, 36000, 0}, 0);
    CHECK(t.glow()[0].share == 0 && t.glow()[0].own_off && !t.glow()[0].own_on && t.glow()[1].share == 1);
    t.update({100, 72000, 0}, 0);
    CHECK(t.glow()[0].share == 1 && t.glow()[0].on.y == 0.5f);
}

TEST(light_look) {
    CHECK(light::Look{}.name() == std::string("vanilla") && !light::Look{}.csp_configs);
    CHECK(light::Look::preset("enhanced")->csp_configs && light::Look::preset("enhanced")->name() == std::string("enhanced"));
    CHECK(light::Look::preset("enhanced")->linear && !light::Look{}.linear);
    light::Look custom;
    custom.linear = true; // one switch alone
    CHECK(custom.name() == std::string("custom"));
    CHECK(!light::Look::preset("other"));
}

TEST(render_lights) {
    namespace gr = gt3r::render;
    render::Light l;
    l.position = {0, 10, 0}, l.color = {2, 2, 2}, l.range = 20, l.gradient = 0.5f, l.spot = 90, l.sharpness = 0.5f, l.concentration = 1;
    const gr::Vec3 up{0, 1, 0};
    // Straight below, within its full reach: all of it; past the range nothing; outside the cone nothing.
    CHECK(near(render::light_at(l, {0, 5, 0}, up).x, 2));
    CHECK(render::light_at(l, {0, -11, 0}, up).x == 0);
    CHECK(render::light_at(l, {20, 9, 0}, up).x == 0);
    // Fading past half the range; a wall facing away unlit with concentration 1, lit with 0.
    const float fading = render::light_at(l, {0, -5, 0}, up).x;
    CHECK(fading > 0 && fading < 2);
    CHECK(render::light_at(l, {0, 5, 0}, {0, -1, 0}).x == 0);
    l.concentration = 0;
    CHECK(near(render::light_at(l, {0, 5, 0}, {0, -1, 0}).x, 2));
    // A line light lights from its nearest point.
    render::Light line;
    line.position = {0, 2, 0}, line.line = {100, 0, 0}, line.range = 5, line.gradient = 0.9f, line.spot = 0, line.color = {1, 1, 1};
    CHECK(near(render::light_at(line, {60, 0, 0}, up).x, 1, 0.05f));

    // The grid: each tile lists the lights reaching it, the brightest first kept.
    std::vector<render::Light> many;
    for (int i = 0; i < 20; ++i) {
        render::Light m;
        m.position = {float(i) * 0.1f, 5, 0}, m.range = 10, m.color = {float(i + 1), 0, 0};
        many.push_back(m);
    }
    render::Light far;
    far.position = {2000, 5, 0}, far.color = {1, 1, 1};
    many.push_back(far);
    const render::LightGrid g = render::build_light_grid(many, {0, 0, 0});
    CHECK(g.count == 20 && g.data.size() == size_t(20 * render::LightGrid::kVec4s * 4)); // the far one left out
    const int side = render::LightGrid::kSide;
    const int tx = int(std::floor((0 - g.origin_x) / render::LightGrid::kTile)), tz = int(std::floor((0 - g.origin_z) / render::LightGrid::kTile));
    const uint32_t word = g.tiles[size_t(tz) * side + size_t(tx)];
    CHECK((word >> 24) == uint32_t(render::LightGrid::kPerTile));
    const uint32_t first = g.tiles[size_t(side) * side + (word & 0xffffff)];
    CHECK(first == 19); // the brightest
    CHECK(g.tiles[size_t(tz) * side + size_t(tx + 3)] == 0); // 48 m away: none reach it
}

TEST(csp_track_lights) {
    std::vector<std::string> notes;
    const csp::Ini ini = csp::parse_ini("[LIGHT_SERIES_0]\nMATERIALS=mat_lamp?\nCLUSTER_THRESHOLD=4\nOFFSET=0,-1,0\nCOLOR=255,173,65,0.006\n"
                                        "RANGE=35\nSPOT=140\nCONDITION=NIGHT_SHARP\nSHADOWS=1\n"
                                        "[LIGHT_...]\nPOSITION=1,2,3\nDIRECTION=0,0,1\n"
                                        "[LIGHT_...]\nLINE_FROM=0,5,0\nLINE_TO=10,5,0\nCOLOR_FROM=1,1,1,10\nCOLOR_TO=1,1,1,20\n"
                                        "[LIGHT_POLLUTION]\nCOLOR=1,1,1\n[LIGHT_...]\nACTIVE=0\nPOSITION=0,0,0\n");
    const std::vector<csp::LightSpec> l = csp::read_track_lights(ini, notes);
    CHECK(l.size() == 3 && notes.size() == 1); // SHADOWS not read
    CHECK(l[0].series && l[0].materials.size() == 1 && near(l[0].color[0], 1.53f) && l[0].cluster == 4 && l[0].spot == 140);
    CHECK(!l[1].series && l[1].positions.size() == 1 && l[1].directions[0] && (*l[1].directions[0])[2] == 1 && l[1].spot == 120);
    CHECK(l[2].line_from && l[2].spot == 0 && near(l[2].color[0], 15));

    // The series from a model's meshes: a light at each group of the lamp material's vertices.
    std::vector<std::string> track_notes;
    light::CspTrack t("[LIGHT_SERIES_0]\nMATERIALS=mat_lamp?\nCLUSTER_THRESHOLD=4\nOFFSET=0,-1,0\nCONDITION=NIGHT_SHARP\n"
                      "[LIGHT_...]\nPOSITION=1,2,3\n",
                      "", track_notes);
    ac::Kn5 kn5;
    kn5.materials.resize(2);
    kn5.materials[0].name = "mat_lamp1", kn5.materials[1].name = "mat_road";
    kn5.nodes.resize(3);
    kn5.nodes[0].kind = ac::Kn5::Node::Transform;
    kn5.nodes[0].matrix[13] = 1; // one metre up (a mesh is in its parent's frame)
    for (int n : {1, 2}) {
        ac::Kn5::Node& node = kn5.nodes[size_t(n)];
        node.kind = ac::Kn5::Node::Mesh, node.parent = 0, node.material = n == 1 ? 0 : 1;
        for (float x : {0.0f, 0.4f, 30.0f, 30.4f, 60.0f}) node.vertices.push_back({{x, 9, 0}, {0, -1, 0}, {}, {}});
    }
    const std::vector<light::CspTrack::Lamp> lamps = t.lamps_of(kn5);
    CHECK(lamps.size() == 3 && near(lamps[0].position.x, 0.2f) && near(lamps[0].position.y, 9) && near(lamps[2].position.x, 60));
    CHECK(t.fixed_lamps().size() == 1);
    std::vector<render::Light> out;
    t.update({60, 0, 0}, 0); // day: the series off, the other always on
    t.add_lights(lamps, {100, 0, 0}, {100, 0, 0}, out);
    t.add_lights(t.fixed_lamps(), {}, {0, 0, 0}, out);
    CHECK(out.size() == 1);
    t.update({100, 0, 0}, 0);
    out.clear();
    t.add_lights(lamps, {100, 0, 0}, {100, 0, 0}, out);
    CHECK(out.size() == 3 && near(out[0].position.x, 100.2f));
    // Far away: faded to nothing (half at FADE_AT 400).
    out.clear();
    t.add_lights(lamps, {100, 0, 0}, {1000, 0, 0}, out);
    CHECK(out.empty());
}

TEST(light_headlamps) {
    namespace gr = gt3r::render;
    // A car 2 m wide and 4 m long (z from -2 to 2), its body one mesh; two lamp meshes at its front, one each side, lit
    // by a white [LIGHT_0]; a red [LIGHT_1] (a tail lamp's colour) on a mesh at the front too, which counts for none.
    gt3r::scene::Model m;
    auto box = [&](gr::Vec3 lo, gr::Vec3 hi) {
        gt3r::scene::Mesh mesh;
        for (int i = 0; i < 8; ++i) {
            gt3r::scene::Vertex v;
            v.pos[0] = i & 1 ? hi.x : lo.x, v.pos[1] = i & 2 ? hi.y : lo.y, v.pos[2] = i & 4 ? hi.z : lo.z;
            mesh.vertices.push_back(v);
        }
        m.meshes.push_back(mesh);
    };
    box({-1, 0, -2}, {1, 1.2f, 2});
    box({0.5f, 0.5f, 1.8f}, {0.7f, 0.6f, 1.9f});
    box({-0.7f, 0.5f, 1.8f}, {-0.5f, 0.6f, 1.9f});
    box({-0.1f, 0.9f, 1.7f}, {0.1f, 1.0f, 1.75f});
    std::vector<ac::CarLamp> lamps(2);
    lamps[0].color = {60, 60, 55}, lamps[1].color = {60, 5, 5};
    const std::vector<std::vector<int>> of{{}, {0}, {0}, {1}};
    const std::vector<gr::Vec3> at = light::headlamp_places(m, of, lamps);
    CHECK(at.size() == 2);
    CHECK(near(at[0].x, 0.6f) && near(at[0].y, 0.55f) && near(at[0].z, 1.95f));
    CHECK(near(at[1].x, -0.6f) && near(at[1].y, 0.55f) && near(at[1].z, 1.95f));
    // One side alone: mirrored. None: a stand-in 0.3 m in from the sides at the box's front.
    const std::vector<gr::Vec3> one = light::headlamp_places(m, {{}, {0}, {}, {}}, lamps);
    CHECK(one.size() == 2 && near(one[1].x, -0.6f));
    const std::vector<gr::Vec3> none = light::headlamp_places(m, {}, lamps);
    CHECK(none.size() == 2 && near(none[0].x, 0.7f) && near(none[0].y, 0.6f) && near(none[0].z, 2.05f));

    // The beams of a car turned to face +x: ahead along +x, a little down; merged, one as bright as both.
    const gr::Mat4 turned = gr::translate({10, 0, 0}) * gr::rotate_y(3.14159265f / 2);
    std::vector<render::Light> beams;
    light::add_headlamp_beams(at, turned, false, beams);
    CHECK(beams.size() == 2 && beams[0].direction.x > 0.99f && beams[0].direction.y < 0 && near(beams[0].position.x, 11.95f));
    std::vector<render::Light> merged;
    light::add_headlamp_beams(at, turned, true, merged);
    CHECK(merged.size() == 1 && near(merged[0].color.x, 2 * beams[0].color.x) && near(merged[0].position.z, 0, 1e-3f));
    // Its flat top: the road ahead lit, a sign as high over the beam at the same distance not.
    const render::Light& b = beams[0];
    const gr::Vec3 road = b.position + gr::Vec3{15, -0.55f, 0}, sign = b.position + gr::Vec3{15, 3, 0};
    CHECK(render::light_at(b, road, {0, 1, 0}).x > 0.3f);
    CHECK(render::light_at(b, sign, {-1, 0, 0}).x == 0);
    CHECK(light::Look::enhanced().headlamps == light::Look::Headlamps::On && light::Look::vanilla().headlamps == light::Look::Headlamps::Off);
}

TEST(light_high_beams) {
    namespace gr = gt3r::render;
    using H = light::Look::Headlamps;
    // Two lamps of a car facing +z: high beams add a spot each after the low beams.
    const std::vector<gr::Vec3> at{{0.6f, 0.6f, 2}, {-0.6f, 0.6f, 2}};
    std::vector<render::Light> low, high, merged;
    light::add_headlamp_beams(at, gr::Mat4{}, false, low);
    light::add_headlamp_beams(at, gr::Mat4{}, false, high, true);
    light::add_headlamp_beams(at, gr::Mat4{}, true, merged, true);
    CHECK(low.size() == 2 && high.size() == 4 && merged.size() == 2);
    const render::Light &dip = high[0], &main = high[2];
    CHECK(dip.range == low[0].range && dip.spot == low[0].spot);
    // Aimed at the horizon, a narrower cone, no flat top, reaching more than twice as far.
    CHECK(main.direction.y > dip.direction.y && std::asin(-main.direction.y) < 0.6f * 3.14159265f / 180);
    CHECK(main.spot < dip.spot && main.cutoff_soft == 0 && main.range >= 2 * dip.range);
    CHECK(near(merged[1].color.x, 2 * main.color.x));
    // A sign 4 m up 60 m ahead: dark under the low beam's flat top, lit by the high beam. The road 100 m ahead: past
    // the low beam's reach, lit by the high beam; its hot spot brighter at its middle than the low beam's.
    const gr::Vec3 sign{0.6f, 4, 62}, road{0.6f, 0, 102};
    CHECK(render::light_at(dip, sign, {0, 0, -1}).x == 0 && render::light_at(main, sign, {0, 0, -1}).x > 0.5f);
    CHECK(render::light_at(dip, road, {0, 1, 0}).x == 0 && render::light_at(main, road, {0, 1, 0}).x > 0.1f);
    const gr::Vec3 ahead{0.6f, 0.6f, 22};
    CHECK(render::light_at(main, ahead, {0, 0, -1}).x > render::light_at(dip, ahead, {0, 0, -1}).x);

    // The driver's switch: off, on, high, off; lit without beams (AC's own picture) shows off and goes to on.
    light::DriverLamps l{false, H::On};
    CHECK(light::shown(l) == H::Off);
    l = light::next(l);
    CHECK(l.lit && l.beams == H::On && light::shown(l) == H::On);
    l = light::next(l);
    CHECK(l.lit && l.beams == H::High && light::shown(l) == H::High);
    l = light::next(l);
    CHECK(!l.lit && l.beams == H::On && light::shown(l) == H::Off);
    CHECK(light::next({true, H::Off}) == (light::DriverLamps{true, H::On}));
    CHECK(light::next({false, H::High}) == (light::DriverLamps{true, H::On}));

    // The setting's names; high beams keep the preset (Enhanced), and on Vanilla they are Custom.
    CHECK(light::Look::headlamps_named("high") == H::High && light::Look::headlamps_named("on") == H::On &&
          light::Look::headlamps_named("off") == H::Off && !light::Look::headlamps_named("bright"));
    light::Look e = light::Look::enhanced();
    e.headlamps = H::High;
    CHECK(std::string(e.name()) == "enhanced" && e != light::Look::enhanced());
    light::Look v = light::Look::vanilla();
    v.headlamps = H::High;
    CHECK(std::string(v.name()) == "custom");
}

TEST(render_light_tiles) {
    namespace gr = gt3r::render;
    // A street lamp 8 m over the ground, shining down in a 140 degree cone to 35 m.
    render::Light lamp;
    lamp.position = {8, 8, 8}, lamp.color = {1.5f, 1, 0.4f}, lamp.range = 35, lamp.gradient = 0.65f, lamp.spot = 140, lamp.sharpness = 0.3f;
    const gr::Vec3 eyes{8, 1, 8};
    auto listed = [&](const render::LightGrid& g, float x, float z) {
        const int tx = int(std::floor((x - g.origin_x) / render::LightGrid::kTile)), tz = int(std::floor((z - g.origin_z) / render::LightGrid::kTile));
        return (g.tiles[size_t(tz) * render::LightGrid::kSide + size_t(tx)] >> 24) > 0;
    };
    // Without a floor: every tile within its range (30 m off is reached 30 m under it); with the ground under it,
    // only those its cone reaches there (about 22 m about the pole at the most).
    const render::LightGrid all = render::build_light_grid({lamp}, eyes);
    CHECK(listed(all, 8, 8) && listed(all, 8 + 30, 8));
    lamp.floor = 0;
    const render::LightGrid cut = render::build_light_grid({lamp}, eyes);
    CHECK(listed(cut, 8, 8) && listed(cut, 8 + 16, 8) && !listed(cut, 8 + 30, 8));
    // Its record: its middle and reach as floats first.
    float mid[4];
    std::memcpy(mid, cut.data.data(), sizeof mid);
    CHECK(cut.count == 1 && cut.data.size() == size_t(render::LightGrid::kVec4s * 4) && mid[1] == 8 && mid[3] == 35);
    // Kept: the same light again is listed alike; a tile holds at most as many as it may, its brightest.
    render::LightTiles tiles;
    CHECK(tiles.build({lamp}, eyes).tiles == cut.tiles && tiles.build({lamp}, eyes).tiles == cut.tiles);
    std::vector<render::Light> many;
    for (int i = 0; i < 10; ++i) {
        render::Light l = lamp;
        l.position.x += 0.1f * float(i), l.color = gr::Vec3{1, 1, 1} * float(i + 1);
        many.push_back(l);
    }
    const render::LightGrid capped = tiles.build(many, eyes, 4);
    const int tx = int(std::floor((8 - capped.origin_x) / render::LightGrid::kTile)), tz = int(std::floor((8 - capped.origin_z) / render::LightGrid::kTile));
    const uint32_t word = capped.tiles[size_t(tz) * render::LightGrid::kSide + size_t(tx)];
    CHECK((word >> 24) == 4);
    float brightest = 0;
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t i = capped.tiles[size_t(render::LightGrid::kSide) * render::LightGrid::kSide + (word & 0xffffff) + k];
        float pos_x;
        std::memcpy(&pos_x, &capped.data[size_t(i) * render::LightGrid::kVec4s * 4], 4);
        brightest = std::max(brightest, pos_x);
    }
    CHECK(brightest > 8.85f); // the 10th, brightest, among them
}

TEST(render_light_tiles_spot_reach_boxed) {
    namespace gr = gt3r::render;
    // Spots of many directions, cones and places, headlamps' among them: the tiles tried within their cones' boxes list
    // the same lights in the same tiles as every tile within their ranges tried.
    std::vector<render::Light> spots;
    for (int i = 0; i < 40; ++i) {
        render::Light l;
        const float yaw = 0.37f * float(i), pitch = -0.05f - 0.6f * float(i % 7) / 7;
        l.position = {float(i * 13 % 97) - 48.5f, 0.7f + float(i % 3), float(i * 29 % 89) - 44.25f};
        l.direction = gr::normalize(gr::Vec3{std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch)});
        l.spot = 10.0f + 17.0f * float(i % 10), l.range = 20.0f + 7.0f * float(i % 9), l.color = {1, 1, 1};
        if (i % 4 == 0) l.cutoff = 0.02f, l.cutoff_soft = 0.03f, l.floor = l.position.y - 6;
        spots.push_back(l);
    }
    const gr::Vec3 eyes{3, 1, -7};
    render::LightTiles boxed, whole;
    whole.whole_reach = true;
    const render::LightGrid b = boxed.build(spots, eyes), w = whole.build(spots, eyes);
    CHECK(b.count == w.count && b.tiles == w.tiles && b.data == w.data);
}

TEST(render_light_tiles_bound_spots) {
    namespace gr = gt3r::render;
    // LightTiles::bound_spots: a narrow spot's record carries the sphere about its cone (smaller than its range's), every
    // point it lights inside it, and its apex from there within a few centimeters; a wide one's as before; the tiles the
    // same either way.
    const auto half = [](uint32_t h) {
        const int e = int((h >> 10) & 0x1f);
        const float m = float(h & 0x3ff), v = e == 0 ? m * std::ldexp(1.0f, -24) : (1 + m / 1024) * std::ldexp(1.0f, e - 15);
        return (h & 0x8000u) ? -v : v;
    };
    std::vector<render::Light> spots;
    for (int i = 0; i < 12; ++i) {
        render::Light l;
        const float yaw = 0.53f * float(i), pitch = -0.05f - 0.1f * float(i % 4);
        l.position = {float(i * 7 % 23) - 11.5f, 0.6f + 0.1f * float(i % 3), float(i * 11 % 19) - 9.5f};
        l.direction = gr::normalize(gr::Vec3{std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch)});
        l.spot = i % 3 == 0 ? 30.0f : i % 3 == 1 ? 56.0f : 140.0f, l.range = i % 3 == 0 ? 150.0f : 60.0f, l.color = {1, 1, 1};
        l.sharpness = i % 3 == 0 ? 0.0f : 0.3f, l.gradient = 0;
        spots.push_back(l);
    }
    const gr::Vec3 eyes{0, 1, 0};
    render::LightTiles plain, bound;
    bound.bound_spots = true;
    const render::LightGrid a = plain.build(spots, eyes), b = bound.build(spots, eyes);
    CHECK(a.count == b.count && a.tiles == b.tiles);
    for (int i = 0; i < b.count; ++i) {
        const uint32_t* r = &b.data[size_t(i) * render::LightGrid::kVec4s * 4];
        float m[4];
        std::memcpy(m, r, sizeof m);
        const gr::Vec3 mid{m[0], m[1], m[2]};
        const bool marked = (r[10] & 0x8000u) != 0;
        const render::Light& l = spots[size_t(i)];
        CHECK(marked == (l.spot < 100));
        if (!marked) {
            CHECK(gr::length(mid - l.position) < 1e-3f && near(m[3], l.range));
            continue;
        }
        const gr::Vec3 apex = mid + gr::Vec3{half(r[8] & 0xffff), half(r[8] >> 16), half(r[9] & 0xffff)};
        CHECK(gr::length(apex - l.position) < 0.1f);
        CHECK(m[3] < 0.6f * l.range);
        int lit = 0, outside = 0;
        for (int z = -40; z <= 40; ++z)
            for (int y = -10; y <= 10; ++y)
                for (int x = -40; x <= 40; ++x) {
                    const gr::Vec3 p = l.position + gr::Vec3{float(x), float(y), float(z)} * (l.range / 40);
                    if (render::light_at(l, p, -l.direction).x <= 0) continue;
                    ++lit;
                    if (gr::length(p - mid) >= m[3]) ++outside;
                }
        CHECK(lit > 100 && outside == 0);
    }
}

TEST(render_light_tiles_kept) {
    // A tile full of lamps brighter than a kept light still lists the kept one.
    std::vector<render::Light> lights;
    for (int i = 0; i < 8; ++i) {
        render::Light l;
        l.position = {8 + 0.1f * float(i), 8, 8}, l.color = {5, 5, 5}, l.range = 20;
        lights.push_back(l);
    }
    render::Light mine;
    mine.position = {8, 1, 8}, mine.color = {0.5f, 0.5f, 0.5f}, mine.range = 20, mine.kept = true;
    lights.push_back(mine);
    const render::LightGrid g = render::build_light_grid(lights, {8, 1, 8}, 4);
    const int tx = int(std::floor((8 - g.origin_x) / render::LightGrid::kTile)), tz = int(std::floor((8 - g.origin_z) / render::LightGrid::kTile));
    const uint32_t word = g.tiles[size_t(tz) * render::LightGrid::kSide + size_t(tx)];
    bool found = false;
    for (uint32_t k = 0; k < (word >> 24); ++k) {
        const uint32_t i = g.tiles[size_t(render::LightGrid::kSide) * render::LightGrid::kSide + (word & 0xffffff) + k];
        float y;
        std::memcpy(&y, &g.data[size_t(i) * render::LightGrid::kVec4s * 4 + 1], 4);
        found = found || y == 1;
    }
    CHECK((word >> 24) == 4 && found);
}

TEST(render_light_tiles_beam_reach) {
    // A headlamp's beam is listed in every tile whose road it lights, wherever the car stands and faces: its light on
    // the road (0.6 m under it) tried densely over each tile against the tiles that list it.
    int missed = 0, tried = 0;
    for (int k = 0; k < 256; ++k) {
        const float heading = float(k) * 0.37f, px = 0.5f + float(k % 16) * 0.97f, pz = 0.3f + float(k / 16) * 0.99f;
        render::Light l;
        l.position = {px, 10.6f, pz}, l.color = {3.0f, 2.8f, 2.5f}, l.range = 60, l.gradient = 0, l.spot = 56, l.sharpness = 0.3f;
        l.direction = render::gr::normalize(render::gr::Vec3{std::sin(heading), -0.05f, std::cos(heading)}), l.cutoff = 0.035f, l.cutoff_soft = 0.03f;
        l.floor = 10.6f - 6, l.kept = true;
        const render::LightGrid g = render::build_light_grid({l}, l.position);
        constexpr float T = render::LightGrid::kTile;
        for (int tz = 0; tz < render::LightGrid::kSide; ++tz)
            for (int tx = 0; tx < render::LightGrid::kSide; ++tx) {
                const float x0 = g.origin_x + float(tx) * T, z0 = g.origin_z + float(tz) * T;
                if (std::fabs(x0 + T / 2 - px) > 80 || std::fabs(z0 + T / 2 - pz) > 80) continue;
                float most = 0;
                for (int j = 0; j <= 32; ++j)
                    for (int i = 0; i <= 32; ++i) {
                        const render::gr::Vec3 p{x0 + T * float(i) / 32, 10, z0 + T * float(j) / 32};
                        const render::gr::Vec3 c = render::light_at(l, p, render::gr::normalize(l.position - p));
                        most = std::max(most, std::max({c.x, c.y, c.z}));
                    }
                if (most < 2 * render::kLeastLight) continue;
                ++tried;
                if ((g.tiles[size_t(tz) * render::LightGrid::kSide + size_t(tx)] >> 24) == 0) ++missed;
            }
    }
    CHECK(missed == 0);
}

TEST(csp_track_config_found) {
    // The track's own config first; without one, the project's (its name without case); without either, none.
    const std::filesystem::path root = gt3r::test::temp_dir("csp-track-found");
    const std::string own = (root / "own").generic_string(), bare = (root / "Bare_Track").generic_string();
    const std::string configs = (root / "csp-configs").generic_string();
    std::filesystem::create_directories(root / "own" / "extension");
    std::filesystem::create_directories(root / "Bare_Track");
    std::filesystem::create_directories(root / "csp-configs" / "config" / "tracks");
    auto put = [](const std::filesystem::path& p, std::string_view text) {
        CHECK(gt3r::write_host_file(p.generic_string(), ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size())));
    };
    put(root / "own" / "extension" / "ext_config.ini", "[CONDITION_0]\nNAME=MINE\nINPUT=SUN\n");
    put(root / "csp-configs" / "config" / "tracks" / "own.ini", "[CONDITION_0]\nNAME=THEIRS\n[CONDITION_1]\nNAME=MORE\n");
    put(root / "csp-configs" / "config" / "tracks" / "bare_track.ini", "[LIGHT_0]\nPOSITION=1,2,3\nCONDITION=NIGHT_SHARP\n");
    std::vector<std::string> notes;
    std::string from;
    const auto a = light::CspTrack::read(own, configs, notes, &from);
    CHECK(a && from == own + "/extension/ext_config.ini");
    const auto b = light::CspTrack::read(bare, configs, notes, &from);
    CHECK(b && b->lights().size() == 1 && from == configs + "/config/tracks/bare_track.ini");
    CHECK(!light::CspTrack::read(bare, "", notes) && !light::CspTrack::read((root / "none").generic_string(), configs, notes));
}

TEST(csp_model_replacements) {
    std::vector<std::string> notes;
    const auto list = csp::read_model_replacements(
        csp::parse_ini("[MODEL_REPLACEMENT_0]\nFILE=track.kn5\nINSERT=track__poles.kn5\nINSERT_AFTER=nmb\nHIDE=old_lamp?, WALL_1, AC_PIT_0, 1ROAD\n"
                       "[MODEL_REPLACEMENT_1]\nACTIVE=0\nINSERT=off.kn5\n[MODEL_REPLACEMENT_2]\nINSERT=any.kn5\nINSERT_IN=x\nOFFSET=0,1,0\n"),
        notes);
    CHECK(list.size() == 2 && list[0].file == "track.kn5" && list[0].insert == "track__poles.kn5" && list[0].after == "nmb");
    CHECK(list[0].hide.size() == 4 && list[1].file.empty() && list[1].after == "x");
    CHECK(notes.size() == 1 && notes[0].find("OFFSET") != std::string::npos);
    CHECK(csp::hideable("old_lamp1") && !csp::hideable("AC_PIT_0") && !csp::hideable("1ROAD") && !csp::hideable("my_wall_2"));

    // As the track's config uses them: nothing until the models are used; then the first model gets the one naming no file.
    light::CspTrack t("[MODEL_REPLACEMENT_0]\nFILE=Track.kn5\nINSERT=track__poles.kn5\nINSERT_AFTER=nmb\nHIDE=old_lamp?\n"
                      "[MODEL_REPLACEMENT_2]\nFILE=bare.kn5\nHIDE=old_lamp?\n[MODEL_REPLACEMENT_1]\nINSERT=any.kn5\nINSERT_AFTER=x\n",
                      "/cfg", notes);
    ac::Kn5 kn5;
    kn5.nodes.resize(4);
    kn5.nodes[0].name = "root", kn5.nodes[1].name = "old_lamp1", kn5.nodes[1].parent = 0;
    kn5.nodes[2].name = "bulb", kn5.nodes[2].parent = 1, kn5.nodes[3].name = "AC_POBJECT", kn5.nodes[3].parent = 0;
    CHECK(t.inserts_for("track.kn5", true).empty() && t.hidden(kn5, "track.kn5").empty());
    t.use_models(true);
    const auto in = t.inserts_for("track.kn5", true);
    CHECK(in.size() == 2 && in[0].path == "/cfg/track__poles.kn5" && in[0].after == "nmb" && in[1].path == "/cfg/any.kn5" && in[1].after == "x");
    CHECK(t.inserts_for("other.kn5", false).empty());
    // FILE as a pattern: `?` any run.
    light::CspTrack p("[MODEL_REPLACEMENT_0]\nFILE = ?.kn5\nINSERT = a.kn5\nINSERT_AFTER = ZZZ\n", "/cfg", notes);
    p.use_models(true);
    CHECK(p.inserts_for("4.kn5", true).size() == 1 && p.inserts_for("ks_brands_hatch.kn5", false).size() == 1);
    // What it hides goes only once the model put in its place is here; with none to put, always.
    CHECK(t.hidden(kn5, "TRACK.kn5").empty());
    CHECK(t.hidden(kn5, "bare.kn5") == (std::vector<bool>{false, true, true, false}));
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "openac_test_replacement";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "poles.kn5") << "x";
    light::CspTrack here("[MODEL_REPLACEMENT_0]\nFILE=track.kn5\nINSERT=poles.kn5\nINSERT_AFTER=nmb\nHIDE=old_lamp?\n", dir.string(), notes);
    here.use_models(true);
    CHECK(here.hidden(kn5, "track.kn5") == (std::vector<bool>{false, true, true, false}));
    std::filesystem::remove_all(dir);
    CHECK(t.hidden(kn5, "other.kn5").empty());
}

TEST(csp_scene_changes) {
    // Read: ACTIVE=0 and sections naming nothing left out; a shader and its pictures from files; the rest noted.
    std::vector<std::string> notes;
    const auto list = csp::read_scene_changes(
        csp::parse_ini("[SHADER_REPLACEMENT_0]\nMATERIALS=road?, { a & b }\nBLEND_MODE=alpha-to-coverage\nPROP_0=ksSpecular, 25\n"
                       "SHADER=ksMultilayer_fresnel_nm\nRESOURCE_0=txDetailNM\nRESOURCE_FILE_0=Detail_NM.dds\nRESOURCE_1=txMask\n"
                       "RESOURCE_COLOR_2=1,0,0\nCULL_MODE=NONE\n"
                       "[SHADER_REPLACEMENT_1]\nACTIVE=0\nMATERIALS=off\n[SHADER_REPLACEMENT_2]\nSHADER=ksTree\n"
                       "[MESH_ADJUSTMENT_0]\nMESHES=crowd?\nIS_RENDERABLE=0\n"),
        notes);
    CHECK(list.size() == 2 && list[0].materials.size() == 1 && list[0].blend == 2 && list[0].props.size() == 1);
    CHECK(list[0].shader == "ksMultilayer_fresnel_nm" && list[0].files.size() == 1 && list[0].files[0].first == "txDetailNM" &&
          list[0].files[0].second == "Detail_NM.dds");
    CHECK(list[1].mesh_adjustment && list[1].drawn == false);
    CHECK(notes.size() == 4); // the query, txMask without a file, RESOURCE_COLOR_n, CULL_MODE

    // Applied to a model as it is read: the material restyled, its picture from beside the config (a name of its own),
    // a mesh named by MESHES given a material of its own, a mesh hidden with what is under it.
    const std::filesystem::path root = gt3r::test::temp_dir("csp-scene-changes");
    const std::string picture = "picture bytes";
    CHECK(gt3r::write_host_file((root / "detail_nm.DDS").generic_string(), ByteSpan(reinterpret_cast<const u8*>(picture.data()), picture.size())));
    light::CspTrack t("[SHADER_REPLACEMENT_0]\nMATERIALS=road\nSHADER=ksMultilayer_fresnel_nm\nPROP_0=detailNMMult, 16, 30\n"
                      "RESOURCE_0=txDetailNM\nRESOURCE_FILE_0=Detail_NM.dds\nRESOURCE_1=txDetailR\nRESOURCE_FILE_1=none.dds\n"
                      "[SHADER_REPLACEMENT_1]\nMESHES=sign_b\nBLEND_MODE=ALPHA_BLEND\nPROP_0=ksAlphaRef, 0.1\n"
                      "[MESH_ADJUSTMENT_0]\nMESHES=crowd\nIS_ACTIVE=0\n",
                      root.generic_string(), notes);
    ac::Kn5 kn5;
    kn5.materials.resize(2);
    kn5.materials[0].name = "road", kn5.materials[0].shader = "ksPerPixel", kn5.materials[0].textures["txDiffuse"] = "road.dds";
    kn5.materials[1].name = "sign", kn5.materials[1].shader = "ksPerPixelAT";
    kn5.nodes.resize(5);
    kn5.nodes[0].name = "root";
    const char* names[] = {"", "road_1", "sign_a", "sign_b", "crowd"};
    for (int i = 1; i < 5; ++i) kn5.nodes[size_t(i)].name = names[i], kn5.nodes[size_t(i)].kind = ac::Kn5::Node::Mesh, kn5.nodes[size_t(i)].parent = 0;
    kn5.nodes[1].material = 0, kn5.nodes[2].material = 1, kn5.nodes[3].material = 1, kn5.nodes[4].material = 1;
    {
        ac::Kn5 unused = kn5;
        CHECK(t.prepare(unused, "track.kn5").empty() && unused.materials[0].shader == "ksPerPixel"); // vanilla's models
    }
    t.use_models(true);
    {
        // A shader with txMaps changed for one without: the highlights its map weighed go; another's stay.
        for (const char* shader : {"ksPerPixelMultiMap_AT", "ksPerPixel"}) {
            ac::Kn5 cards = kn5;
            cards.materials[0].shader = shader, cards.materials[0].values["ksSpecular"] = {0.4f, 0, 0, 0};
            t.prepare(cards, "track.kn5");
            CHECK(cards.materials[0].values.at("ksSpecular")[0] == (std::string(shader) == "ksPerPixel" ? 0.4f : 0.0f));
        }
    }
    const std::vector<bool> hidden = t.prepare(kn5, "track.kn5");
    CHECK(hidden == (std::vector<bool>{false, false, false, false, true}));
    const ac::Kn5::Material& road = kn5.materials[0];
    CHECK(road.shader == "ksMultilayer_fresnel_nm" && road.values.at("detailNMMult")[1] == 16 && road.values.at("detailNMMult")[2] == 30);
    CHECK(road.textures.at("txDetailNM") == "csp:detail_nm.dds" && !road.textures.count("txDetailR")); // (none.dds: not there)
    CHECK(road.textures.at("txDiffuse") == "road.dds" && kn5.textures.size() == 1 && kn5.textures[0].name == "csp:detail_nm.dds");
    const auto bytes = t.picture("csp:detail_nm.dds");
    CHECK(bytes && std::string(bytes->begin(), bytes->end()) == picture && !t.picture("csp:none.dds") && !t.picture("road.dds"));
    CHECK(kn5.materials.size() == 3 && kn5.nodes[3].material == 2 && kn5.nodes[2].material == 1);
    CHECK(kn5.materials[2].blend == 1 && kn5.materials[1].blend == 0 && near(kn5.materials[2].value("ksAlphaRef", 1), 0.1f));
}
