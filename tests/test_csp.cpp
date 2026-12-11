// Custom Shaders Patch's track configs read as data (src/openac/formats/csp): INI, conditions, material adjustments.
#include "test_framework.h"

#include "openac/formats/csp/conditions.h"
#include "openac/formats/csp/csp_ini.h"
#include "openac/formats/csp/material_adjustments.h"
#include "openac/light/csp_track.h"
#include "openac/light/look.h"
#include "openac/render/lights.h"

#include <cmath>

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
    CHECK(csp::name_matches("mat_lamp?_head", "MAT_LAMP7_head") && !csp::name_matches("mat_lamp?_head", "mat_lamp17_head"));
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
