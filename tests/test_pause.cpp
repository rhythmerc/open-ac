// The pause screen (ui/pause_view.h) used as a player would, and the settings kept for a PC (launcher/settings.h).

#include "openac/launcher/settings.h"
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
    std::string weather; // the Weather tab's sliders slid: a letter and its value each

    Paused(bool headset, bool timed, bool debug = true, bool race = false, std::optional<ui::PauseView::Options::Weather> sky = std::nullopt) {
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
        a.rain = slid('r'), a.clouds = slid('c'), a.fog_km = slid('f'), a.storm = slid('s'), a.wind = slid('w');
        settings.msaa = PlayerSettings::Msaa::X2, settings.taa = false, settings.sharpen = false, settings.dynamic_resolution = false;
        view = ui::PauseView::create(r, {headset, debug, "A car", "A track", race, sky}, std::move(a));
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
    p.pad(SDL_GAMEPAD_BUTTON_WEST); // recenters in a headset only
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
    p.point(247, 482);
    CHECK(p.take() == "d");
    p.point(247, 414);
    CHECK(p.view->screen() == Screen::Settings);
    p.view->show(Screen::Settings, "picture"), p.settle();
    p.point(1112, 264); // TAA on: sharpened unless said otherwise
    CHECK(p.changes == 1 && p.settings.taa && !p.settings.taa_auto && p.settings.sharpen && p.settings.msaa == PlayerSettings::Msaa::X2);
    CHECK(!p.settings.taa_car()); // (MSAA smooths the car's edges)
    p.point(1112, 258);
    CHECK(p.changes == 1); // chosen already
    p.point(1125, 334); // Sharpen off, then TAA Auto: Sharpen left as it is
    p.point(1178, 264);
    CHECK(p.changes == 3 && p.settings.taa && p.settings.taa_auto && !p.settings.sharpen);
    p.point(1112, 264); // On again
    CHECK(p.changes == 4 && p.settings.taa && !p.settings.taa_auto && !p.settings.sharpen);
    p.point(1185, 334);
    CHECK(p.changes == 5 && p.settings.sharpen);
    p.point(1184, 188); // 4xMSAA
    CHECK(p.changes == 6 && p.settings.msaa == PlayerSettings::Msaa::X4 && p.settings.taa);
    p.point(1065, 188); // MSAA off: TAA takes in the car
    CHECK(p.changes == 7 && p.settings.msaa == PlayerSettings::Msaa::Off && p.settings.taa_car());
    p.point(1125, 398); // Grass and Bushes off (below Sharpen, there with TAA; the headset has no Reflections: 256, fixed)
    CHECK(p.changes == 8 && !p.settings.grass);
    p.point(1185, 468);
    CHECK(p.changes == 9 && p.settings.dynamic_resolution);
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

// The Enhanced weather's tab, a race's too: the rain, then the storm in the clouds' place while it rains, the fog, the
// wind; each slider the drive's at once. Under the game's weather (none given) there is no tab.
TEST(pause_weather_tab) {
    {
        Paused p(true, true, true, true, ui::PauseView::Options::Weather{0, 0.45f, 2.7f, 0.37f, 14});
        if (!p.view) return;
        p.point(247, 414);  // Settings
        p.point(1013, 110); // its Weather tab
        CHECK(p.weather.empty()); // (nothing sent by showing it)
        p.point(1085, 262); // the clouds' row, dry: overcast
        CHECK(p.weather == "c1 ");
        p.weather.clear();
        p.point(1085, 192); // the rain, a downpour
        CHECK(p.weather == "r0.7 ");
        p.weather.clear();
        p.point(1085, 262); // the storm's row now, at its strongest
        CHECK(p.weather == "s1 ");
        p.weather.clear();
        p.point(769, 332), p.point(1082, 402); // the fog at its clearest, the wind at its strongest
        CHECK(p.weather == "f12 w60 ");
        p.weather.clear();
        p.point(769, 192), p.point(769, 262); // dry again: the clouds' row back, the sky clear
        CHECK(p.weather == "r0 c0 ");
        CHECK(p.changes == 0 && p.take().empty());
    }
    Paused vanilla(true, true, true, true);
    if (!vanilla.view) return;
    vanilla.point(247, 414), vanilla.point(1013, 110), vanilla.point(1082, 262), vanilla.point(1082, 192);
    CHECK(vanilla.weather.empty());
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
