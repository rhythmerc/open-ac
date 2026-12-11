// Custom Shaders Patch's track configs read as data (src/openac/formats/csp): INI, conditions, material adjustments.
#include "test_framework.h"

#include "openac/formats/csp/conditions.h"
#include "openac/formats/csp/csp_ini.h"
#include "openac/formats/csp/material_adjustments.h"
#include "openac/light/csp_track.h"
#include "openac/light/look.h"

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
    const auto a = csp::parse_color("255,147,41,0.7"); // above 1: 0..255
    CHECK(a && near((*a)[0], 0.7f) && near((*a)[1], 147.0f / 255 * 0.7f) && near((*a)[2], 41.0f / 255 * 0.7f));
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
    CHECK(a[0].on && a[0].off && near((*a[0].on)[0], 0.7f) && (*a[0].off)[0] == 0 && a[0].condition == "NIGHT_SHARP");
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
