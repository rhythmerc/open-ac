// The headset's debug panel (src/app/headset_menu.h): every option it shows fits its column, on every page.
#include "test_framework.h"

#include "args_file.h"
#include "drive.h"
#include "headset.h"
#include "headset_menu.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace openac::app;

namespace {

// Each page drawn on the headset's panel canvas (1280x720), its options all shown; what was cut off printed.
std::vector<std::string> cut_off_on(HeadsetMenu::Tab tab, HeadsetMenu::Live live) {
    SDL_Surface* canvas = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = canvas ? SDL_CreateSoftwareRenderer(canvas) : nullptr;
    std::vector<std::string> cut{"no renderer"};
    if (r) {
        HeadsetMenu menu(r, DriveOptions{});
        menu.show(tab);
        for (int i = 0; i < 3; ++i) menu.draw(1280, 720, 1.0 / 72, {}, live, "", false); // (the first frames lay it out)
        cut = menu.cut_off();
    }
    for (const std::string& c : cut) std::printf("  cut off (page %d): %s\n", int(tab), c.c_str());
    if (r) SDL_DestroyRenderer(r);
    SDL_DestroySurface(canvas);
    return cut;
}

} // namespace

TEST(debug_panel_options_all_fit) {
    for (int t = 0; t < HeadsetMenu::kTabs; ++t) CHECK(cut_off_on(HeadsetMenu::Tab(t), HeadsetMenu::everything_shown()).empty());
    HeadsetMenu::Live half = HeadsetMenu::everything_shown(); // (half rate's own note)
    half.space_warp = false, half.half_rate = true;
    CHECK(cut_off_on(HeadsetMenu::Tab::Display, half).empty());
}

// The measure itself: a row wider than its column is caught.
TEST(debug_panel_cut_off_is_measured) {
    SDL_Surface* canvas = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(canvas);
    CHECK(r != nullptr);
    if (!r) return;
    {
        HeadsetMenu menu(r, DriveOptions{});
        menu.show(HeadsetMenu::Tab::Display);
        HeadsetMenu::Live live = HeadsetMenu::everything_shown();
        for (int i = 0; i < 3; ++i) menu.draw(1280, 720, 1.0 / 72, {}, live, "", false);
        CHECK(menu.cut_off().empty());
        // Squeezed to a third of its width: the panel's columns can no longer hold their rows.
        for (int i = 0; i < 3; ++i) menu.draw(520, 720, 1.0 / 72, {}, live, "", false);
        CHECK(!menu.cut_off().empty());
    }
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(canvas);
}

// The headset's settings in args.txt (src/app/args_file.h): TAA's sharpening kept, the least dynamic resolution 50% by default.
TEST(headset_args_keep_taa_sharpening) {
    const HeadsetOptions plain;
    CHECK(plain.taa_sharpen == 1 && plain.taa_sharpen_by_size && plain.dynamic_least == 50);
    const auto at = [](const std::vector<std::string>& l, const std::string& key) -> std::string {
        for (size_t i = 0; i + 1 < l.size(); ++i)
            if (l[i] == key) return l[i + 1];
        return "";
    };
    std::vector<std::string> lines = with_headset({"--xr", "--taa-sharpen", "0.3", "--taa-sharpen-fixed"}, plain);
    CHECK(at(lines, "--taa-sharpen") == "1" && at(lines, "--least-resolution") == "50");
    // The floor an older args.txt kept was the default of then: not read, and gone once written again.
    const std::vector<std::string> older = {"--xr", "--dynamic-resolution", "--dynamic-least", "70"};
    CHECK(player_settings_in(older).min_resolution == 50 && player_settings_in({"--least-resolution", "80"}).min_resolution == 80);
    const std::vector<std::string> again = with_player_settings(older, player_settings_in(older));
    CHECK(std::count(again.begin(), again.end(), "--dynamic-least") == 0 && at(again, "--least-resolution") == "50");
    CHECK(std::count(lines.begin(), lines.end(), "--taa-sharpen") == 1);
    CHECK(std::count(lines.begin(), lines.end(), "--taa-sharpen-fixed") == 0);
    // The car in TAA: off, and only its being on is written (a file's "--no-taa-car" goes).
    CHECK(with_headset({"--no-taa-car"}, plain) == with_headset({}, plain));
    HeadsetOptions with_car = plain;
    with_car.taa_car = true;
    CHECK(!plain.taa_car && std::count(lines.begin(), lines.end(), "--taa-car") == 0);
    lines = with_headset(with_headset(lines, with_car), with_car);
    CHECK(std::count(lines.begin(), lines.end(), "--taa-car") == 1);
    HeadsetOptions fixed;
    fixed.taa_sharpen = 0.5f, fixed.taa_sharpen_by_size = false;
    lines = with_headset(lines, fixed);
    CHECK(at(lines, "--taa-sharpen") == "0.5" && std::count(lines.begin(), lines.end(), "--taa-sharpen-fixed") == 1);
}

// The pause screen's Sharpen in the headset is TAA's (RCAS): on, as it is by default (by size, at 1), or off.
TEST(headset_pause_sharpen_is_taa_sharpening) {
    HeadsetOptions o;
    const openac::launcher::PlayerSettings on = player_settings(o);
    CHECK(on.sharpen);
    openac::launcher::PlayerSettings off = on;
    off.sharpen = false;
    use_settings(o, on, off);
    CHECK(o.taa_sharpen == 0 && !player_settings(o).sharpen);
    o.taa_sharpen_by_size = false;
    use_settings(o, off, on);
    CHECK(o.taa_sharpen == 1 && o.taa_sharpen_by_size);
}

// The controls' hints and the gearbox in args.txt: the pause screen's Always show controls tutorial, the hints once seen,
// and the car screen's Transmission, each kept once and dropped when off.
TEST(headset_args_keep_tutorial_and_transmission) {
    const auto count = [](const std::vector<std::string>& l, const char* key) { return std::count(l.begin(), l.end(), key); };
    HeadsetOptions o;
    CHECK(!player_settings(o).tutorial);
    openac::launcher::PlayerSettings on = player_settings(o);
    on.tutorial = true;
    use_settings(o, player_settings(o), on);
    CHECK(o.tutorial_always && player_settings(o).tutorial);
    o.tutorial_seen = o.shift_tutorial_seen = true;
    std::vector<std::string> lines = with_headset({"--xr", "--tutorial-seen"}, o);
    CHECK(count(lines, "--tutorial-always") == 1 && count(lines, "--tutorial-seen") == 1 && count(lines, "--shift-tutorial-seen") == 1);
    lines = with_headset(lines, HeadsetOptions{});
    CHECK(count(lines, "--tutorial-always") == 0 && count(lines, "--tutorial-seen") == 0 && count(lines, "--shift-tutorial-seen") == 0);
    DriveOptions d;
    d.manual = true;
    lines = with_drive(lines, d, false);
    CHECK(count(lines, "--transmission") == 1 && lines[size_t(std::find(lines.begin(), lines.end(), "--transmission") - lines.begin()) + 1] == "manual");
    d.manual = false;
    CHECK(count(with_drive(lines, d, false), "--transmission") == 0);
}

// A drive's look saved a switch a line (any not a preset's), drive after drive: each option kept once, its last choice read
// back (--exposure and --hard-sun were added again with each save; --drawn-shelter off could not be turned on again).
TEST(headset_args_keep_each_look_option_once) {
    DriveOptions d;
    d.look = *openac::light::Look::preset("enhanced");
    d.look.exposure = d.look.night_exposure = d.look.hard_sun = true;
    d.rain.drawn_shelter = false;
    const std::vector<std::string> once = with_drive({"--xr"}, d, false);
    CHECK(std::count(once.begin(), once.end(), "--exposure") == 1);
    CHECK(with_drive(once, d, false) == once);
    d.look.hard_sun = false;
    d.rain.drawn_shelter = true;
    DriveOptions back;
    back.rain.drawn_shelter = true;
    read_look(with_drive(once, d, false), back);
    CHECK(back.look.exposure && back.look.night_exposure && !back.look.hard_sun && back.rain.drawn_shelter);
}

// The assists in args.txt: the launcher's (with_player_settings) and the last drive's (with_drive) the same lines, read
// back as the player's settings; once each, none for the defaults.
TEST(headset_args_keep_the_assists) {
    using openac::sim::Aid;
    const auto count = [](const std::vector<std::string>& l, const char* key) { return std::count(l.begin(), l.end(), key); };
    openac::launcher::PlayerSettings to = player_settings_in({"--xr"});
    CHECK(!to.manual && to.aids == openac::sim::Aids{});
    CHECK(to.stick_assist == 50);
    to.manual = true, to.aids.abs = Aid::Off, to.aids.traction_control = Aid::On, to.stick_assist = 80;
    to.aids.tc_level = 4; to.aids.stability = 65;
    std::vector<std::string> lines = with_player_settings({"--xr", "--transmission", "manual"}, to);
    CHECK(count(lines, "--transmission") == 1 && count(lines, "--abs") == 1 && count(lines, "--tc") == 1 && count(lines, "--stick-assist") == 1);
    CHECK(player_settings_in(lines) == to);
    CHECK(count(lines, "--tc-level") == 1 && count(lines, "--stability") == 1);
    DriveOptions d;
    d.manual = to.manual, d.aids = to.aids, d.stick_assist = to.stick_assist;
    CHECK(player_settings_in(with_drive(lines, d, false)) == to);
    to = {};
    lines = with_player_settings(lines, to);
    CHECK(count(lines, "--transmission") == 0 && count(lines, "--abs") == 0 && count(lines, "--tc") == 0 && count(lines, "--stick-assist") == 0);
    CHECK(count(lines, "--tc-level") == 0 && count(lines, "--stability") == 0);
}

// The launcher's Settings on the Quest: the pause screen's settings read from args.txt's lines and written back, only their
// own lines changed (a finer setting of the debug panel kept).
TEST(headset_args_player_settings_round_trip) {
    const std::vector<std::string> lines = {"--xr", "--taa", "--msaa", "2", "--dynamic-resolution", "--space-warp", "--warp-margin", "5",
                                            "--grass", "off", "--steer-push", "0.35", "--tire-cues-x"};
    openac::launcher::PlayerSettings s = player_settings_in(lines);
    CHECK(s.dynamic_resolution && s.space_warp && !s.grass && s.motion_haptics.steering_force == 35 && s.hud && !s.tutorial);
    // Stick's from its own defaults (no wheel's lock or push; the tires 35%).
    CHECK(s.stick_haptics.steering_force == 0 && s.stick_haptics.wheel_lock == 0 && s.stick_haptics.tires == 35 && s.stick_haptics.abs == 50);
    s.hud = false, s.grass = true, s.tutorial = true, s.min_resolution = 80, s.wheel_degrees = 270, s.motion_haptics.hits = 0, s.space_warp = false;
    s.stick_haptics.abs = 0, s.stick_haptics.tires = 80, s.motion_haptics.shifts = 20;
    const std::vector<std::string> out = with_player_settings(lines, s);
    CHECK(player_settings_in(out) == s);
    const auto has = [&](const char* key) { return std::find(out.begin(), out.end(), key) != out.end(); };
    CHECK(has("--warp-margin") && has("--tire-cues-x") && has("--no-hud") && has("--tutorial-always") && has("--no-impacts") && !has("--space-warp"));
    // Each profile its own lines: Stick's ABS off and its tires, Motion's shifts; Motion's ABS and Stick's hits untouched.
    const auto value = [&](const char* key) {
        const auto at = std::find(out.begin(), out.end(), key);
        return at != out.end() && at + 1 != out.end() ? *(at + 1) : std::string();
    };
    CHECK(has("--no-stick-abs-pulse") && !has("--no-abs-pulse") && value("--stick-lockup-cue") == "0.8" && value("--shift-cue") == "0.2");
    CHECK(value("--abs-cue") == "0.5" && value("--stick-hit-cue") == "0.5" && !has("--stick-lock-strength"));
    CHECK(with_player_settings(out, s) == out); // (nothing more each time)
    // A wheel turned further than two arms can (an older args.txt's 540): 360.
    CHECK(player_settings_in({"--xr", "--wheel-degrees", "540"}).wheel_degrees == 360);
}

// Lighting in args.txt: Enhanced for a new install (no look written), Vanilla once chosen, and back; the weather's and
// the rain's lines as they were (a forced rain still falls, the Enhanced weather kept).
TEST(headset_args_of_older_versions) {
    using openac::light::Look;
    // As v0.3.0 saved Vanilla lighting under Enhanced weather, each switch it knew: Vanilla still, none of the switches since.
    const auto saved = [](bool on) {
        const std::string s = on ? "on" : "off";
        return std::vector<std::string>{"--xr", "--lighting", on ? "linear" : "display", "--csp-configs", s, "--headlamps", s, "--clouds", on ? "game" : "procedural",
            "--rain", "on", "--wet", "on", "--puddles", "on", "--ripples", "off", "--rain-drops", "on", "--spray", "on", "--splashes", "on", "--windscreen", "on",
            "--side-glass", "on", "--steady-reflections", s, "--car-lamp-glints", s, "--cabin-bounce", "off", "--car-wet", "on"};
    };
    const std::vector<std::string> vanilla = upgraded(saved(false));
    CHECK(!player_settings_in(vanilla).enhanced_lighting);
    DriveOptions d;
    read_look(vanilla, d);
    CHECK(!d.look.lighting_on() && !d.look.simulated_sky && !d.look.sun_glare && d.look.clouds == Look::Clouds::Procedural && d.look.rain);
    CHECK(upgraded(vanilla) == vanilla); // (once)
    // Enhanced lighting under the game's weather: all of the lighting there is now, the cabins' bounce too (no player turned it off).
    DriveOptions e;
    read_look(upgraded(saved(true)), e);
    Look all = Look::enhanced();
    all.clouds = Look::Clouds::Game;
    CHECK(e.look == all);
    // A preset, or a look of this version's, as it was.
    const std::vector<std::string> preset = {"--xr", "--preset", "enhanced", "--rain", "0.6,1,0.6"};
    CHECK(upgraded(preset) == preset && upgraded({"--xr"}) == std::vector<std::string>{"--xr"});
    e.look.cabin_bounce = false;
    const std::vector<std::string> now = with_drive({"--xr"}, e, false);
    CHECK(upgraded(now) == now);
}

TEST(headset_args_keep_the_lighting) {
    using openac::light::Look;
    CHECK(player_settings_in({"--xr", "--taa", "--dynamic-resolution"}).enhanced_lighting); // (as a new install's)
    const std::vector<std::string> wet = {"--xr", "--preset", "enhanced", "--rain", "0.6,1,0.6", "--weather-look", "enhanced", "--cloud-cover", "0.9"};
    openac::launcher::PlayerSettings s = player_settings_in(wet);
    CHECK(s.enhanced_lighting);
    s.enhanced_lighting = false;
    std::vector<std::string> lines = with_player_settings(wet, s);
    CHECK(!player_settings_in(lines).enhanced_lighting && player_settings_in(lines) == s);
    DriveOptions d;
    read_look(lines, d);
    CHECK(!d.look.linear && !d.look.csp_configs && !d.look.car_glints && d.look.headlamps == Look::Headlamps::Off);
    CHECK(d.look.raining() && d.look.wet && d.look.puddles && d.rain.forced && std::fabs(d.rain.forced->intensity - 0.6f) < 1e-5f && d.made);
    CHECK(with_player_settings(lines, s) == lines); // (nothing more each time)
    // The last drive's look (with_drive) the same: Vanilla read back.
    CHECK(!player_settings_in(with_drive(lines, d, false)).enhanced_lighting);
    s.enhanced_lighting = true;
    lines = with_player_settings(lines, s);
    DriveOptions e;
    read_look(lines, e);
    CHECK(e.look == Look::enhanced() && e.rain.forced && e.made);
    // The tonemapping, its line after the preset's, through both writers and Vanilla; none for Filmic.
    s.filmic = false;
    lines = with_player_settings(lines, s);
    CHECK(player_settings_in(lines) == s && with_player_settings(lines, s) == lines);
    DriveOptions n;
    read_look(lines, n);
    CHECK(!n.look.filmic && std::string(n.look.name()) == "enhanced" && !player_settings_in(with_drive(lines, n, false)).filmic);
    s.enhanced_lighting = false;
    lines = with_player_settings(lines, s);
    CHECK(player_settings_in(lines) == s);
    s.enhanced_lighting = s.filmic = true;
    lines = with_player_settings(lines, s);
    CHECK(player_settings_in(lines) == s && std::count(lines.begin(), lines.end(), "--tonemapping") == 0);
}
