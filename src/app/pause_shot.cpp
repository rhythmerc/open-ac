#include "pause_shot.h"

#include "headset_menu.h"

#include "openac/ui/pause_view.h"
#include "openac/ui/rml.h"

#include "base/file.h"
#include "formats/png_writer.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <vector>

namespace openac::app {

namespace {

constexpr double kPi = 3.14159265358979323846, kRadius = 400, kLap = 2 * kPi * kRadius, kSplit = 0.49;

std::array<double, 2> place(double share) { return {kRadius * std::sin(2 * kPi * share), kRadius * std::cos(2 * kPi * share)}; }

hud::Gate gate(double share) {
    const double a = 2 * kPi * share;
    return {{(kRadius - 20) * std::sin(a), (kRadius - 20) * std::cos(a)}, {(kRadius + 20) * std::sin(a), (kRadius + 20) * std::cos(a)}, {std::cos(a), -std::sin(a)}};
}

ac::AiLine round_line() {
    ac::AiLine line;
    for (int i = 0; i <= 1000; ++i) {
        const auto p = place(i / 1000.0);
        ac::AiLine::Point q;
        q.position = {float(p[0]), 0, float(p[1])}, q.distance = float(kLap * i / 1000);
        line.points.push_back(q);
    }
    return line;
}

// Laps driven round it: each `seconds` long, quicker here and slower there by `wave`.
struct Driver {
    hud::LapTimer& timer;
    double time = 0;
    void out_lap() {
        for (double share = -0.02; share < 0; share += 1e-4) at(share, time += 0.01, 0);
    }
    void drive(double seconds, double wave, double part = 1, int off = 0) {
        const double began = time;
        for (double share = 0; share <= part; share += 1e-4) {
            const double t = share + (wave * std::sin(2 * kPi * share) + 0.5 * wave * std::sin(10 * kPi * share)) / seconds;
            at(share, began + t * seconds, share > 0.3 && share < 0.31 ? off : 0);
            time = began + t * seconds;
        }
    }
    void at(double share, double t, int off) {
        const auto p = place(share);
        timer.step(t, p[0], p[1], off);
    }
};

} // namespace

// Five laps at Brands Hatch Indy, the player third from sixth with the race's fastest lap; `finishing`: the last three
// still on their last lap.
static race::Result made_up_race(bool finishing) {
    struct Car {
        const char* name;
        int grid;
        double time;
        int down;
        double best;
    };
    const Car cars[] = {{"Lotus Exige 240R", 2, 312.884, 0, 61.402},      {"BMW M3 E30", 1, 1.284, 0, 61.611},
                        {"Mazda MX-5 NA", 6, 2.317, 0, 61.207},           {"Ferrari 458 Italia", 4, 4.920, 0, 61.488},
                        {"Abarth 500 EsseEsse", 3, 7.105, 0, 62.310},     {"Alfa Romeo GTA", 5, 9.744, 0, 62.051},
                        {"BMW Z4 E89", 9, 12.380, 0, 61.930},             {"Toyota GT86", 7, 15.012, 0, 62.442},
                        {"Audi TT RS", 8, 21.660, 0, 62.871},             {"Ford Mustang 2015", 10, 28.403, 0, 63.119},
                        {"Lotus Elise SC", 12, 0, 1, 64.205},             {"Alfa Romeo Giulietta QV", 11, 0, 1, 64.880}};
    race::Result r;
    r.laps = 5;
    for (int i = 0; i < 12; ++i) {
        race::Placing p;
        p.car = cars[i].name, p.position = i + 1, p.grid = cars[i].grid, p.me = i == 2, p.best = cars[i].best;
        p.finished = !(finishing && i >= 9), p.laps_down = cars[i].down, p.time = p.finished ? cars[i].time : 0;
        r.placings.push_back(std::move(p));
    }
    return r;
}

// Online's menu (online-host, online-guest, online-guest-weather): four in the drive, one's car a stand-in here, the
// round trips the host knows (a guest's to the host alone); a guest's conditions the host's, locked.
static std::optional<ui::PauseView::Options::Online> made_up_online(const std::string& screen) {
    if (!screen.starts_with("online")) return std::nullopt;
    const bool host = screen == "online-host";
    ui::PauseView::Options::Online o;
    o.host = host, o.locked = !host, o.code = "K7MQ2D";
    o.players = {{"MARLO", "Mazda MX-5 ND", host, true, false, host ? -1 : 41},
                 {"PIXEL", "BMW 1M", !host, false, false, host ? 38 : -1},
                 {"KOOPA", "Toyota AE86", false, false, false, host ? 52 : -1},
                 {"DAISY", "Porsche 911 GT3 R", false, false, true, host ? 64 : -1}};
    return o;
}

int pause_shot(const std::string& out, const std::string& screen, bool headset, int width, int height) {
    const ac::AiLine line = round_line();
    const auto timer = [&] { return std::make_unique<hud::LapTimer>(std::vector<hud::Gate>{gate(0), gate(kSplit)}, &line); };
    std::unique_ptr<hud::LapTimer> t = timer();
    const bool fresh = screen == "new" || screen == "results-new";
    if (screen != "first" && screen != "results-first") { // the best from before
        auto earlier = timer();
        Driver d{*earlier};
        d.out_lap(), d.drive(fresh ? 94.402 : 93.871, 0), d.at(0.001, d.time + 0.1, 0);
        t->set_best(*earlier->best());
    }
    Driver d{*t};
    d.out_lap();
    if (screen == "results-long") {
        for (int i = 0; i < 14; ++i) d.drive(94.2 + 0.9 * std::sin(i * 2.3), 0.1, 1, i % 5 == 4 ? 4 : 0);
    } else if (fresh) {
        d.drive(95.322, 0.2), d.drive(93.871, -0.1), d.drive(94.690, 0.1), d.drive(93.6, 0.05, 0.66);
    } else if (screen == "results-first") {
        d.drive(95.322, 0.2), d.drive(93.871, -0.1), d.drive(93.6, 0.05, 0.66);
    } else if (screen != "out" && screen != "first" && screen != "results-none") {
        d.drive(96.540, 0.1, 1, 4), d.drive(94.218, 0.12), d.drive(95.006, -0.1), d.drive(93.6, 0.05, 0.66, screen == "invalid" ? 4 : 0);
    }

    if (headset || screen.starts_with("debug")) width = 1280, height = 720; // (the headset's panel canvas)
    // (as the launcher's pictures: a window's renderer, the window never shown)
    SDL_Window* window = SDL_Init(SDL_INIT_VIDEO) ? SDL_CreateWindow("open-ac", 64, 64, SDL_WINDOW_HIDDEN) : nullptr;
    SDL_Renderer* r = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    SDL_Texture* picture = r ? SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height) : nullptr;
    if (!picture) {
        std::fprintf(stderr, "no renderer: %s\n", SDL_GetError());
        return 1;
    }
    bool ok = false;
    if (screen.starts_with("debug")) { // the headset's debug panel: debug-drive, debug-display, debug-display-half, debug-light, debug-exposure, debug-wheel, debug-fades
        HeadsetMenu menu(r, DriveOptions{});
        HeadsetMenu::Live live = HeadsetMenu::everything_shown();
        if (screen.ends_with("-half")) live.space_warp = false, live.half_rate = true;
        if (screen == "debug-fades") live.splash_open = live.pad_steering_open = false, live.fades_open = true;
        if (screen.starts_with("debug-exposure")) live.splash_open = live.pad_steering_open = false; // (they would cover it)
        live.night = screen == "debug-exposure-night" ? 1.0f : 0.0f;
        menu.show(screen.starts_with("debug-display") ? HeadsetMenu::Tab::Display
                  : screen == "debug-wheel"           ? HeadsetMenu::Tab::Wheel
                  : screen == "debug-light"           ? HeadsetMenu::Tab::Light
                  : screen.starts_with("debug-exposure") ? HeadsetMenu::Tab::Exposure
                                                      : HeadsetMenu::Tab::Drive);
        SDL_SetRenderTarget(r, picture);
        for (int i = 0; i < 3; ++i) { // (the first frames lay it out)
            SDL_SetRenderDrawColor(r, 110, 125, 120, 255);
            SDL_RenderClear(r);
            menu.draw(width, height, 1.0 / 72, {}, live, "", false);
        }
    } else {
        const bool raced = screen.starts_with("race"), online = screen.starts_with("online"), roam = screen.starts_with("roam") || online;
        // Free roam's tabs: the Enhanced weather dry with some cloud and a light haze at dusk, or a heavy rain with a storm
        // in it at night; the game's weather by name; traffic on lanes but for roam-no-lanes.
        std::optional<ui::PauseView::Options::Weather> weather;
        std::optional<ui::PauseView::Options::Traffic> traffic;
        if (roam) {
            weather = ui::PauseView::Options::Weather{};
            weather->clouds = 0.45f, weather->fog_km = 2.7f, weather->hours = 18.25f;
            if (screen == "roam-rain") weather->rain = 0.49f, weather->storm = 0.4f, weather->wind = 22, weather->hours = 22.5f, weather->time_speed = 60;
            if (screen == "roam-vanilla") weather->made = false, weather->named = "Mid Clear", weather->sky = "sun", weather->hours = 10;
            if (screen != "roam-no-lanes")
                traffic = ui::PauseView::Options::Traffic{"heavy",
                                                          {{"Toyota AE86", "Street \xC2\xB7 122 bhp", ""}, {"Mazda MX-5 NA", "Street \xC2\xB7 113 bhp", ""},
                                                           {"Toyota GT86", "Street \xC2\xB7 200 bhp", ""}, {"Nissan 370Z Nismo", "Street \xC2\xB7 344 bhp", ""}},
                                                          "Lanes by a lane maker \xC2\xB7 104 lanes, 564 km"};
        }
        ui::PauseView::Actions a;
        if (headset) a.look = [](const std::string&) {}; // (the headset keeps Vanilla | Enhanced for the next drive; a PC doesn't)
        ui::PauseView::Options race_options{headset, headset, "Mazda MX-5 NA", "Brands Hatch Indy", true};
        if (screen == "race-online") race_options.online = ui::PauseView::Options::Online{false, true, "", {}}; // (its results: on to the lobby)
        auto view = raced ? ui::PauseView::create(r, race_options, {})
                    : roam ? ui::PauseView::create(r, {headset, headset, "Mazda MX-5 NA", roam && traffic ? "Shutoko Revival Project" : "Highlands", false, weather, traffic,
                                                       made_up_online(screen)},
                                                   std::move(a))
                           : ui::PauseView::create(r, {headset, headset, "Abarth 500 EsseEsse", "Magione", false}, {});
        if (!view) return 1;
        launcher::PlayerSettings settings; // (a new player's)
        settings.manual = screen == "controls-manual";
        settings.enhanced_lighting = !screen.ends_with("-vanilla"); // (view-vanilla, picture-vanilla)
        if (!headset) settings.msaa = launcher::PlayerSettings::Msaa::X4, settings.reflections = launcher::PlayerSettings::Reflections::Medium; // (other choices on)
        view->open(screen == "untimed" || roam ? nullptr : t.get(), settings);
        if (screen == "view-vanilla" || screen == "picture-vanilla") view->show(ui::PauseView::Screen::Settings, screen.substr(0, screen.find('-')));
        if (screen == "view" || screen == "picture" || screen == "wheel" || screen == "wheel-stick" || screen == "assists")
            view->show(ui::PauseView::Screen::Settings, screen);
        if (screen == "roam-traffic") view->show(ui::PauseView::Screen::Session, "traffic");
        if (screen == "controls" || screen == "controls-manual") view->show(ui::PauseView::Screen::Controls);
        if (screen == "online-guest-weather") view->show(ui::PauseView::Screen::Session, "weather");
        if (screen == "roam-settings") view->show(ui::PauseView::Screen::Settings, "view");
        if (screen.starts_with("results")) view->show(ui::PauseView::Screen::Results);
        if (raced && screen != "race-pause") view->race(made_up_race(screen == "race-finishing")), view->show(ui::PauseView::Screen::Results);
        for (int i = 0; i < 3; ++i) { // (the first frames lay it out)
            SDL_SetRenderTarget(r, picture);
            SDL_SetRenderDrawColor(r, 110, 125, 120, 255);
            SDL_RenderClear(r);
            view->render(width, height);
        }
    }
    {
        SDL_Surface* read = SDL_RenderReadPixels(r, nullptr);
        SDL_Surface* rgba = read ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_ABGR8888) : nullptr;
        if (rgba) {
            std::vector<gt3r::u32> px(size_t(width) * size_t(height));
            for (int y = 0; y < height; ++y)
                SDL_memcpy(px.data() + size_t(y) * size_t(width), static_cast<const Uint8*>(rgba->pixels) + size_t(y) * size_t(rgba->pitch), size_t(width) * 4);
            ok = gt3r::write_host_file(out, gt3r::encode_png(gt3r::u32(width), gt3r::u32(height), px));
        }
        SDL_DestroySurface(read), SDL_DestroySurface(rgba);
        SDL_SetRenderTarget(r, nullptr);
    }
    ui::stop();
    SDL_DestroyTexture(picture), SDL_DestroyRenderer(r), SDL_DestroyWindow(window);
    std::printf(ok ? "written %s\n" : "cannot write %s\n", out.c_str());
    return ok ? 0 : 1;
}

} // namespace openac::app
