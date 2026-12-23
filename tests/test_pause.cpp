// The pause screen (ui/pause_view.h) used as a player would, and the settings kept for a PC (launcher/settings.h).

#include "openac/launcher/settings.h"
#include "openac/light/look.h"
#include "openac/ui/pause_view.h"

#include "base/file.h"
#include "test_framework.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <optional>
#include <string>
#include <utility>

using namespace openac;
using launcher::PlayerSettings;
using Screen = ui::PauseView::Screen;

namespace {

void write_text(const std::string& file, const std::string& text) {
    CHECK(gt3r::write_host_file(file, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size())));
}

// The screen in a 1280x720 picture, and what it asked for.
struct Paused {
    SDL_Surface* target = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_ABGR8888);
    SDL_Renderer* r = SDL_CreateSoftwareRenderer(target);
    hud::LapTimer timer{{}, nullptr};
    std::unique_ptr<ui::PauseView> view;
    std::string asked; // a letter each
    PlayerSettings settings;
    int changes = 0;
    std::string weather; // free roam's tabs: a letter and its value each, as they were changed

    Paused(bool headset, bool timed, bool debug = true, bool race = false, std::optional<ui::PauseView::Options::Weather> sky = std::nullopt,
           std::optional<ui::PauseView::Options::Traffic> traffic = std::nullopt, bool looks = true) {
        ui::PauseView::Actions a;
        a.resume = [this] { asked += 'r'; };
        a.to_start = [this] { asked += 's'; };
        a.recenter = [this] { asked += 'c'; };
        a.debug = [this] { asked += 'd'; };
        a.restart = [this] { asked += 'n'; };
        a.exit = [this] { asked += 'x'; };
        a.change = [this](const PlayerSettings& s) { settings = s, ++changes; };
        const auto slid = [this](char what) {
            return [this, what](float v) {
                char text[32];
                std::snprintf(text, sizeof text, "%c%g ", what, double(v));
                weather += text;
            };
        };
        a.rain = slid('r'), a.clouds = slid('c'), a.fog_km = slid('f'), a.storm = slid('s'), a.wind = slid('w'), a.hours = slid('h');
        a.time_speed = [this](int v) { weather += "x" + std::to_string(v) + " "; };
        a.density = [this](const std::string& v) { weather += "d" + v + " "; };
        if (looks) a.look = [this](const std::string& v) { weather += "l" + v + " "; };
        // (The headset's antialiasing is its own: TAA, which the pause screen does not offer there.)
        settings.msaa = PlayerSettings::Msaa::X2, settings.taa = headset, settings.sharpen = false, settings.dynamic_resolution = false;
        view = ui::PauseView::create(r, {headset, debug, "A car", "A track", race, sky, traffic}, std::move(a));
        CHECK(view != nullptr);
        if (view) view->open(timed ? &timer : nullptr, settings), settle();
    }
    ~Paused() {
        view.reset();
        SDL_DestroyRenderer(r);
        SDL_DestroySurface(target);
    }
    void settle() {
        for (int i = 0; i < 3; ++i) view->render(1280, 720);
    }
    void key(SDL_Keycode k) {
        for (const Uint32 type : {SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP}) {
            SDL_Event e{};
            e.type = type, e.key.key = k, e.key.down = type == SDL_EVENT_KEY_DOWN;
            view->event(e);
        }
        settle();
    }
    void pad(SDL_GamepadButton b) {
        SDL_Event e{};
        e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN, e.gbutton.button = Uint8(b);
        view->event(e);
        settle();
    }
    // The headset's pointer, in the picture's pixels.
    void point(float x, float y) {
        for (const bool pressed : {false, true, false}) view->pointer(true, x / 1280, y / 720, pressed), settle();
    }
    // A finger's press there (the Quest's panel), on the screen of 1280 x 720.
    void finger(float x, float y) {
        for (const Uint32 type : {SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_UP}) {
            SDL_Event e{};
            e.type = type, e.tfinger.x = x / 1280, e.tfinger.y = y / 720;
            view->event(e), settle();
        }
    }
    std::string take() { return std::exchange(asked, {}); }
};

} // namespace

TEST(pause_keys_and_pad) {
    Paused p(false, true);
    if (!p.view) return;
    p.key(SDLK_RETURN); // Resume has the focus
    CHECK(p.take() == "r");
    p.key(SDLK_BACKSPACE);
    CHECK(p.take() == "s");
    p.pad(SDL_GAMEPAD_BUTTON_NORTH); // Y is the drive's headlamps' switch, not the start's
    CHECK(p.take().empty());
    p.pad(SDL_GAMEPAD_BUTTON_WEST); // X is the drive's handbrake (a headset recenters from its row or the Meta button)
    CHECK(p.take().empty());
    p.view->show(Screen::Settings), p.settle();
    p.key(SDLK_ESCAPE); // out of the settings, then out of the pause
    CHECK(p.view->screen() == Screen::Session && p.take().empty());
    p.pad(SDL_GAMEPAD_BUTTON_EAST);
    CHECK(p.take() == "r");
    // A session that is over is not gone back to.
    p.view->show(Screen::Results), p.settle();
    p.key(SDLK_ESCAPE), p.key(SDLK_BACKSPACE), p.pad(SDL_GAMEPAD_BUTTON_NORTH);
    CHECK(p.view->screen() == Screen::Results && p.take().empty());
    p.pad(SDL_GAMEPAD_BUTTON_SOUTH); // Restart has the focus
    CHECK(p.take() == "n");
    CHECK(p.changes == 0);
}

TEST(pause_pointed_at) {
    Paused p(true, true);
    if (!p.view) return;
    p.point(247, 338);
    CHECK(p.take() == "c");
    p.point(247, 548);
    CHECK(p.take() == "d");
    p.point(247, 480); // Controls, and back
    CHECK(p.view->screen() == Screen::Controls);
    p.pad(SDL_GAMEPAD_BUTTON_EAST);
    CHECK(p.view->screen() == Screen::Session && p.take().empty());
    p.point(247, 414);
    CHECK(p.view->screen() == Screen::Settings);
    // No Picture in the headset (its picture is its defaults): View instead, where Sharpen's On was HUD's On, chosen
    // already.
    p.view->show(Screen::Settings, "picture"), p.settle();
    p.point(1185, 193);
    CHECK(p.changes == 0 && p.settings.hud);
    p.point(247, 635); // End session
    CHECK(p.view->screen() == Screen::Results && p.take().empty());
    p.point(1121, 243);
    CHECK(p.take() == "n");
    p.point(890, 243);
    CHECK(p.take() == "x");
}

// No timing lines: no results to show, it just ends. And a build without the debug panel has no button for it.
TEST(pause_untimed) {
    Paused p(true, false, false);
    if (!p.view) return;
    p.point(247, 482);
    CHECK(p.take().empty());
    p.point(247, 635);
    CHECK(p.take() == "x" && p.view->screen() != Screen::Results);
}

// In a race the pause screen only leaves: its results, after the finish, have Retry and Continue (the main one).
TEST(pause_in_a_race) {
    Paused p(true, true, true, true);
    if (!p.view) return;
    p.point(247, 635); // Exit, not End session
    CHECK(p.take() == "x" && p.view->screen() != Screen::Results);
    openac::race::Result result;
    result.laps = 3;
    for (int i = 0; i < 3; ++i) {
        openac::race::Placing c;
        c.car = "Car " + std::to_string(i + 1), c.position = i + 1, c.grid = 3 - i, c.finished = i < 2, c.me = i == 1;
        c.time = i == 0 ? 190.5 : 1.25, c.best = 62 + i;
        result.placings.push_back(c);
    }
    p.view->race(result), p.view->show(Screen::Results), p.settle();
    CHECK(p.view->screen() == Screen::Results);
    p.pad(SDL_GAMEPAD_BUTTON_SOUTH); // Continue has the focus
    CHECK(p.take() == "x");
    result.placings[2].finished = true, result.placings[2].time = 4.5; // the last in: shown again, the focus kept
    p.view->race(result), p.settle();
    p.pad(SDL_GAMEPAD_BUTTON_SOUTH);
    CHECK(p.take() == "x");
    p.key(SDLK_LEFT), p.key(SDLK_RETURN); // Retry beside it
    CHECK(p.take() == "n");
    p.finger(890, 170); // and by a finger (the sheet, of three cars, in the middle)
    CHECK(p.take() == "n");
    p.finger(1122, 170);
    CHECK(p.take() == "x");
}

// Free roam: beside the buttons, the weather in the launcher's rows: the rain, then the storm in the clouds' place while
// it rains, the fog, the wind, the time and the clock's pace, each the drive's at once; Vanilla | Enhanced for the next
// drive. The settings have no weather. (The headset's panel; a race and a hot lap have the session there.)
TEST(pause_free_roam_weather) {
    ui::PauseView::Options::Weather sky;
    sky.clouds = 0.45f, sky.fog_km = 2.7f, sky.storm = 0.37f, sky.wind = 14, sky.hours = 18.25f;
    Paused p(true, false, true, false, sky);
    if (!p.view) return;
    CHECK(p.weather.empty()); // (nothing sent by showing it)
    p.point(1083, 235); // the clouds' row, dry: overcast
    CHECK(p.weather == "c1 ");
    p.weather.clear();
    p.point(1083, 171); // the rain, a downpour
    CHECK(p.weather == "r0.7 ");
    p.weather.clear();
    p.point(1083, 235); // the storm's row now, at its strongest
    CHECK(p.weather == "s1 ");
    p.weather.clear();
    p.point(663, 287), p.point(1083, 339); // the fog at its clearest, the wind at its strongest
    CHECK(p.weather == "f12 w60 ");
    p.weather.clear();
    p.point(663, 171), p.point(663, 235); // dry again: the clouds' row back, the sky clear
    CHECK(p.weather == "r0 c0 ");
    p.weather.clear();
    p.point(663, 407), p.point(861, 463); // midnight, the clock at 60x
    CHECK(p.weather == "h0 x60 ");
    p.weather.clear();
    p.point(1054, 105), p.point(1157, 105); // Vanilla for the next drive, then Enhanced again
    CHECK(p.weather == "lvanilla lenhanced ");
    p.weather.clear();
    p.point(740, 105); // no Traffic tab without traffic: still the weather
    p.point(1083, 171);
    CHECK(p.weather == "r0.7 ");
    p.weather.clear();
    // The settings in its place: View, Picture, Wheel, and no Weather after them.
    p.point(247, 414);
    CHECK(p.view->screen() == Screen::Settings);
    p.point(1000, 110), p.point(1083, 171), p.point(1083, 235);
    CHECK(p.weather.empty());
    p.key(SDLK_ESCAPE); // back: the weather again
    CHECK(p.view->screen() == Screen::Session);
    p.point(663, 171);
    CHECK(p.weather == "r0 " && p.changes == 0 && p.take().empty());
    p.view.reset(); // (one pause screen at a time)
    // A drive whose Vanilla | Enhanced cannot be kept (a PC's): shown, not changed.
    Paused pc(true, false, true, false, sky, std::nullopt, false);
    if (!pc.view) return;
    pc.point(1054, 105);
    CHECK(pc.weather.empty());
}

// Free roam on lanes: a Traffic tab, its density the drive's at once; its cars to read.
TEST(pause_free_roam_traffic) {
    ui::PauseView::Options::Traffic traffic{"normal", {{"A traffic car", "Street \xC2\xB7 100 bhp", ""}}, "Lanes by someone \xC2\xB7 2 lanes, 3 km"};
    Paused p(true, false, true, false, ui::PauseView::Options::Weather{}, traffic);
    if (!p.view) return;
    p.point(740, 105); // Traffic
    p.point(913, 171), p.point(913, 171), p.point(687, 171); // Heavy (once), then Off
    CHECK(p.weather == "dheavy doff ");
    p.weather.clear();
    p.view->show(Screen::Session, "weather"), p.settle();
    p.point(1083, 171);
    CHECK(p.weather == "r0.7 ");
    p.view.reset();
    // No traffic tab outside free roam: a race has its session there.
    Paused race(true, true, true, true);
    if (!race.view) return;
    race.point(740, 105), race.point(913, 171), race.point(1083, 171);
    CHECK(race.weather.empty());
}

TEST(settings_kept) {
    const std::string file = (gt3r::test::temp_dir("settings") / "settings.json").string();
    PlayerSettings s;
    s.in_car = true, s.hud = false, s.mirrors = PlayerSettings::Mirrors::Perspective, s.msaa = PlayerSettings::Msaa::X4, s.taa = false;
    s.reflections = PlayerSettings::Reflections::High, s.grass = false;
    CHECK(launcher::read_settings(file, s) == s); // no file yet
    CHECK(launcher::write_settings(file, s));
    CHECK(launcher::read_settings(file) == s);
    write_text(file, "{\"hud\": true, \"mirrors\": \"upside down\"}"); // what it does not say, or not so, stays
    PlayerSettings t = s;
    t.hud = true;
    CHECK(launcher::read_settings(file, s) == t);
    write_text(file, "not json");
    CHECK(launcher::read_settings(file, s) == s);
    // A file from before MSAA and TAA were apart: "taa" was TAA over 2xMSAA, the rest MSAA alone.
    write_text(file, "{\"antialiasing\": \"taa\"}");
    t = launcher::read_settings(file, s);
    CHECK(t.taa && t.msaa == PlayerSettings::Msaa::X2 && !t.taa_car() && t.reflections == s.reflections);
    write_text(file, "{\"antialiasing\": \"8x\"}");
    t = launcher::read_settings(file, PlayerSettings{});
    CHECK(!t.taa && t.msaa == PlayerSettings::Msaa::X8);
    // A new player's: TAA alone, which takes in the car too; reflections of the sky; the grass.
    const PlayerSettings fresh;
    CHECK(fresh.taa && fresh.msaa == PlayerSettings::Msaa::Off && fresh.taa_car() && fresh.reflections == PlayerSettings::Reflections::Sky && fresh.grass);
    CHECK(PlayerSettings::texels(PlayerSettings::reflections_of(64)) == 128 && PlayerSettings::reflections_of(0) == PlayerSettings::Reflections::Sky);
}

// The assists, the player's for every car: automatic, ABS and traction control the car's own for a new player; kept in
// settings.json; set by name (the Assists tab's and the header's), a name it does not know changing nothing.
TEST(settings_keep_the_assists) {
    using openac::sim::Aid;
    const PlayerSettings fresh;
    CHECK(!fresh.manual && fresh.aids.abs == Aid::Factory && fresh.aids.traction_control == Aid::Factory);
    PlayerSettings s;
    CHECK(launcher::set_setting(s, "transmission", "manual") && s.manual);
    CHECK(launcher::set_setting(s, "abs", "off") && s.aids.abs == Aid::Off);
    CHECK(launcher::set_setting(s, "tc", "on") && s.aids.traction_control == Aid::On);
    CHECK(!launcher::set_setting(s, "tc", "sometimes") && s.aids.traction_control == Aid::On);
    CHECK(fresh.stick_assist == 50 && launcher::set_setting(s, "stick", "70") && s.stick_assist == 70);
    CHECK(launcher::set_setting(s, "stick", "150") && s.stick_assist == 100);
    const std::string file = (gt3r::test::temp_dir("settings-assists") / "settings.json").string();
    CHECK(launcher::write_settings(file, s));
    CHECK(launcher::read_settings(file) == s);
    // A file from before them: as the fallback has them (the launcher's: an older session's transmission).
    write_text(file, "{\"hud\": true}");
    PlayerSettings older;
    older.manual = true;
    CHECK(launcher::read_settings(file, older).manual && launcher::read_settings(file).aids == openac::sim::Aids{});
    CHECK(launcher::read_settings(file).stick_assist == 50);
}

// Lighting: Enhanced for a new player and a file from before it; Vanilla by name and kept in settings.json. The look's
// lighting switches alone follow it (light::Look::set_lighting): the weather's clouds and the rain stay as they were,
// the high beams high under Enhanced.
TEST(settings_keep_the_lighting) {
    using openac::light::Look;
    CHECK(PlayerSettings{}.enhanced_lighting);
    PlayerSettings s;
    CHECK(launcher::set_setting(s, "lighting", "vanilla") && !s.enhanced_lighting);
    CHECK(!launcher::set_setting(s, "lighting", "bright") && !s.enhanced_lighting);
    const std::string file = (gt3r::test::temp_dir("settings-lighting") / "settings.json").string();
    CHECK(launcher::write_settings(file, s));
    CHECK(!launcher::read_settings(file).enhanced_lighting && launcher::read_settings(file) == s);
    write_text(file, "{\"hud\": true}");
    CHECK(launcher::read_settings(file).enhanced_lighting);

    // Tonemapping: Filmic, or Neutral; chosen under Enhanced alone, kept through Vanilla.
    PlayerSettings p;
    CHECK(p.filmic && launcher::set_setting(p, "tonemapping", "neutral") && !p.filmic && !launcher::set_setting(p, "tonemapping", "bright"));
    CHECK(launcher::set_setting(p, "lighting", "vanilla") && !launcher::set_setting(p, "tonemapping", "filmic") && !p.filmic);
    CHECK(launcher::write_settings(file, p) && launcher::read_settings(file) == p);

    Look l = Look::enhanced();
    l.headlamps = Look::Headlamps::High;
    l.set_lighting(true);
    CHECK(l.headlamps == Look::Headlamps::High && l.lighting_on());
    l.set_lighting(false);
    CHECK(!l.lighting_on() && !l.linear && !l.csp_configs && !l.car_glints && !l.cabin_bounce && !l.steady_reflections && l.headlamps == Look::Headlamps::Off);
    CHECK(l.clouds == Look::Clouds::Procedural && l.raining() && l.wet && l.car_wet);
    l.set_lighting(true);
    CHECK(l == Look::enhanced());
    Look v = Look::vanilla();
    v.set_lighting(true);
    CHECK(v.lighting_on() && v.clouds == Look::Clouds::Game && !v.rain);
}
