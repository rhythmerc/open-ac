#include "openac/ui/pause_view.h"

#include "openac/hud/snapshot.h"
#include "openac/launcher/session.h"
#include "openac/light/day.h"
#include "openac/ui/launcher_elements.h"
#include "openac/ui/pause_elements.h"
#include "openac/ui/picture_element.h"
#include "openac/ui/surface.h"
#include "openac/ui/window_input.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace openac::ui {

using launcher::PlayerSettings;

namespace {

// Drawn this many times over a side, then halved: RmlUi's shapes and SDL's triangles have hard edges.
constexpr int kOver = 2;

// What the document binds. `gain`: less time than the best's; `loss`: more.
struct Line {
    Rml::String name, time, delta;
    bool off = false, gain = false;
};
struct Sector {
    Rml::String name, delta;
    bool done = false, here = false, gain = false, loss = false;
};
struct Part { // of the graph: a sector
    Rml::String name, delta, width;
    bool gain = false;
};
struct LapRow {
    Rml::String name, time, delta;
    std::vector<Rml::String> sectors;
    bool off = false, gain = false, best = false;
};

struct Choice { // a word of a choice: its id and the word shown
    Rml::String id, name;
};
struct TrafficRow { // free roam's Traffic tab: a car it is drawn as
    Rml::String name, note, picture;
};
struct PlayerRow { // online's Players tab: a player in the drive
    Rml::String initial, name, car, ping;
    bool you = false, host = false, stand_in = false;
};

struct Standing { // a car in a race's results
    Rml::String pos, car, time, best, moved;
    bool me = false, racing = false, up = false, down = false, fastest = false;
};

constexpr const char* kInvalid = "INVALID";
constexpr const char* kNewBest = "New best";
constexpr size_t kMostSectors = 5; // in the results' table: with more, the laps' times alone

Rml::String gap_text(double seconds) { return hud::signed_text(seconds, 3); }

const char* screen_name(PauseView::Screen s) {
    return s == PauseView::Screen::Session ? "session" : s == PauseView::Screen::Settings ? "settings" : s == PauseView::Screen::Controls ? "controls" : "results";
}

} // namespace

struct PauseView::State {
    SDL_Renderer* renderer = nullptr;
    std::unique_ptr<Surface> surface;
    Rml::ElementDocument* document = nullptr;
    Rml::DataModelHandle model;
    Options options;
    Actions actions;
    Screen screen = Screen::Session;
    PlayerSettings settings, told; // told: as the app has them
    SDL_Texture* picture = nullptr;
    int width = 0, height = 0;
    bool changed = true, pressed = false, pointed = false;
    // The pads' left stick: where it is pushed, and when it moves on again while held. Centered first, so a wheel held
    // turned as the drive was paused moves nothing.
    bool stick_free = false;
    Rml::Input::KeyIdentifier stick = Rml::Input::KI_UNKNOWN;
    Uint64 stick_next = 0, last_render = 0;

    // Bound.
    Rml::String v_screen = "session", v_tab = "view", where;
    Rml::String v_feel = "motion"; // the Wheel tab's haptics shown: "motion" or "stick"
    bool v_headset = false, v_debug = false, recentered = false, timed = false, race = false;
    Rml::String hero, hero_gain;
    bool hero_quiet = false, hero_long = false, fresh = false, waiting = false;
    std::vector<Line> lines;
    std::vector<Sector> sectors;
    Rml::String result, result_delta, saved;
    bool result_quiet = false, result_long = false, saved_long = false, graphed = false, scrolls = false;
    std::vector<Part> parts;
    std::vector<Rml::String> sector_names;
    std::vector<LapRow> laps;
    Rml::String v_mirrors, v_msaa, v_reflections, v_abs, v_tc;
    // Free roam's tabs beside the buttons (Options::weather, Options::traffic): whether there are, which shows ("weather",
    // "traffic"). The weather's: Enhanced (made) or the game's by name and its sky; Vanilla | Enhanced as chosen and its
    // note; the sliders (Rain and Storm in %, Clouds in % of the sky, Fog on the launcher's ruler, Wind in km/h, the time
    // in minutes) and as the app has them, their rulers' shares and figures; whether it rains (the Storm row in the
    // Clouds' place); the day's strip, the sun up or not, the clock's pace.
    bool roam = false, v_traffic = false, made = true, raining = false, sun_up = true, looks_fixed = false;
    Rml::String side = "weather", look = "enhanced", drive_look = "enhanced", look_note, named, sky = "sun";
    int v_rain = 0, told_rain = 0, v_clouds = 0, told_clouds = 0, v_fog = 0, told_fog = 0, v_wind = 0, told_wind = 0, v_storm = 0, told_storm = 0;
    int v_time = 0, told_time = 0;
    float rain_at = 0, clouds_at = 0, fog_at = 0, wind_at = 0, storm_at = 0, time_at = 0, day_from = 0.25f, day_to = 0.8f;
    Rml::String rain_fig, clouds_fig, fog_fig, wind_fig, storm_fig, time_fig, pace = "0", density = "normal", car_count, lanes_line;
    std::vector<Choice> looks{{"vanilla", "Vanilla"}, {"enhanced", "Enhanced"}}, paces,
        densities{{"off", "Off"}, {"light", "Light"}, {"normal", "Normal"}, {"heavy", "Heavy"}};
    std::vector<TrafficRow> traffic_cars;
    // Online's: whether it is, ours to host; the Players tab's rows and the lobby's code; a guest's conditions locked.
    bool v_online = false, online_host = false, locked = false;
    Rml::String code;
    std::vector<PlayerRow> players;
    void online_now(const Options::Online& o);
    // A race's results.
    openac::race::Result race_result;
    Rml::String r_where, r_place, r_of, r_gap_name, r_gap, r_started, r_moved, r_best, r_note;
    bool r_up = false, r_down = false, r_fastest = false;
    std::vector<Standing> standings;

    bool bind();
    void event(const std::string& name, const Rml::VariantList& args);
    void set(const std::string& key, const std::string& value);
    void show_names() { // (the document's names of the settings' choices)
        v_mirrors = name_of(settings.mirrors), v_msaa = name_of(settings.msaa), v_reflections = name_of(settings.reflections);
        v_abs = sim::aid_name(settings.aids.abs), v_tc = sim::aid_name(settings.aids.traction_control);
    }
    void tell(); // the app the settings, when they are others (the sliders write them themselves)
    void describe_weather(); // the rows' rulers and figures from the sliders
    void weather_now(const Options::Weather& w);
    void describe(const hud::LapTimer* timer);
    void describe_results(const hud::LapTimer& timer);
    void describe_race();
    void dirty() { model.DirtyAllVariables(), changed = true; }
    void set_screen(Screen s) {
        screen = s, v_screen = screen_name(s);
        dirty();
    }
    void focus(const char* id) {
        surface->context()->Update();
        if (Rml::Element* e = document->GetElementById(id)) e->Focus(false);
    }
    void key(Rml::Input::KeyIdentifier k) {
        surface->context()->ProcessKeyDown(k, 0), surface->context()->ProcessKeyUp(k, 0);
        changed = true, tell();
    }
    void read_sticks(double dt);
};

bool PauseView::State::bind() {
    Rml::DataModelConstructor c = surface->context()->CreateDataModel("pause");
    if (!c) return false;
    c.RegisterArray<std::vector<Rml::String>>();
    if (auto h = c.RegisterStruct<Line>())
        h.RegisterMember("name", &Line::name), h.RegisterMember("time", &Line::time), h.RegisterMember("delta", &Line::delta),
            h.RegisterMember("off", &Line::off), h.RegisterMember("gain", &Line::gain);
    if (auto h = c.RegisterStruct<Sector>())
        h.RegisterMember("name", &Sector::name), h.RegisterMember("delta", &Sector::delta), h.RegisterMember("done", &Sector::done),
            h.RegisterMember("here", &Sector::here), h.RegisterMember("gain", &Sector::gain), h.RegisterMember("loss", &Sector::loss);
    if (auto h = c.RegisterStruct<Part>())
        h.RegisterMember("name", &Part::name), h.RegisterMember("delta", &Part::delta), h.RegisterMember("width", &Part::width), h.RegisterMember("gain", &Part::gain);
    if (auto h = c.RegisterStruct<LapRow>())
        h.RegisterMember("name", &LapRow::name), h.RegisterMember("time", &LapRow::time), h.RegisterMember("delta", &LapRow::delta),
            h.RegisterMember("sectors", &LapRow::sectors), h.RegisterMember("off", &LapRow::off), h.RegisterMember("gain", &LapRow::gain),
            h.RegisterMember("best", &LapRow::best);
    if (auto h = c.RegisterStruct<Standing>())
        h.RegisterMember("pos", &Standing::pos), h.RegisterMember("car", &Standing::car), h.RegisterMember("time", &Standing::time),
            h.RegisterMember("best", &Standing::best), h.RegisterMember("moved", &Standing::moved), h.RegisterMember("me", &Standing::me),
            h.RegisterMember("racing", &Standing::racing), h.RegisterMember("up", &Standing::up), h.RegisterMember("down", &Standing::down),
            h.RegisterMember("fastest", &Standing::fastest);
    c.RegisterArray<std::vector<Standing>>();
    c.RegisterArray<std::vector<Line>>(), c.RegisterArray<std::vector<Sector>>(), c.RegisterArray<std::vector<Part>>(), c.RegisterArray<std::vector<LapRow>>();
    bool ok = true;
    const std::pair<const char*, Rml::String*> texts[] = {
        {"screen", &v_screen}, {"tab", &v_tab}, {"feel", &v_feel}, {"where", &where}, {"hero", &hero}, {"hero_gain", &hero_gain}, {"result", &result},
        {"result_delta", &result_delta}, {"saved", &saved}, {"mirrors", &v_mirrors}, {"msaa", &v_msaa}, {"reflections", &v_reflections}, {"abs", &v_abs}, {"tc", &v_tc},
        {"r_where", &r_where}, {"r_place", &r_place}, {"r_of", &r_of}, {"r_gap_name", &r_gap_name}, {"r_gap", &r_gap},
        {"r_started", &r_started}, {"r_moved", &r_moved}, {"r_best", &r_best}, {"r_note", &r_note}, {"fog_fig", &fog_fig},
        {"side", &side}, {"look", &look}, {"look_note", &look_note}, {"named", &named}, {"sky", &sky}, {"rain_fig", &rain_fig},
        {"clouds_fig", &clouds_fig}, {"wind_fig", &wind_fig}, {"storm_fig", &storm_fig}, {"time_fig", &time_fig}, {"pace", &pace},
        {"density", &density}, {"car_count", &car_count}, {"lanes_line", &lanes_line}, {"code", &code}};
    for (const auto& [name, to] : texts) ok &= c.Bind(name, to);
    const std::pair<const char*, bool*> flags[] = {
        {"headset", &v_headset}, {"debug", &v_debug}, {"manual", &settings.manual}, {"tutorial", &settings.tutorial}, {"recentered", &recentered}, {"timed", &timed}, {"race", &race}, {"hero_quiet", &hero_quiet},
        {"hero_long", &hero_long}, {"fresh", &fresh}, {"waiting", &waiting}, {"result_quiet", &result_quiet}, {"result_long", &result_long},
        {"saved_long", &saved_long}, {"graphed", &graphed}, {"scrolls", &scrolls}, {"in_car", &settings.in_car}, {"hud", &settings.hud}, {"sharpen", &settings.sharpen}, {"taa", &settings.taa}, {"grass", &settings.grass}, {"lit", &settings.enhanced_lighting}, {"filmic", &settings.filmic},
        {"dynamic", &settings.dynamic_resolution}, {"warp", &settings.space_warp}, {"r_up", &r_up}, {"r_down", &r_down}, {"r_fastest", &r_fastest},
        {"roam", &roam}, {"traffic", &v_traffic}, {"made", &made}, {"raining", &raining}, {"sun_up", &sun_up}, {"looks_fixed", &looks_fixed},
        {"online", &v_online}, {"online_host", &online_host}, {"locked", &locked}};
    for (const auto& [name, to] : flags) ok &= c.Bind(name, to);
    const std::pair<const char*, int*> numbers[] = {{"wheel", &settings.wheel_degrees}, {"least", &settings.min_resolution}, {"force", &settings.motion_haptics.steering_force}, {"lock", &settings.motion_haptics.wheel_lock},
                                                    {"tires", &settings.motion_haptics.tires}, {"road", &settings.motion_haptics.road}, {"hits", &settings.motion_haptics.hits},
                                                    {"shifts", &settings.motion_haptics.shifts}, {"abs_cue", &settings.motion_haptics.abs},
                                                    {"stick_tires", &settings.stick_haptics.tires}, {"stick_road", &settings.stick_haptics.road},
                                                    {"stick_hits", &settings.stick_haptics.hits}, {"stick_shifts", &settings.stick_haptics.shifts},
                                                    {"stick_abs_cue", &settings.stick_haptics.abs}, {"stick", &settings.stick_assist}, {"tc_level", &settings.aids.tc_level}, {"stability", &settings.aids.stability},
                                                    {"rain", &v_rain}, {"clouds", &v_clouds}, {"fog", &v_fog}, {"wind", &v_wind}, {"storm", &v_storm},
                                                    {"time", &v_time}};
    for (const auto& [name, to] : numbers) ok &= c.Bind(name, to);
    const std::pair<const char*, float*> shares[] = {{"rain_at", &rain_at}, {"clouds_at", &clouds_at}, {"fog_at", &fog_at}, {"wind_at", &wind_at},
                                                     {"storm_at", &storm_at}, {"time_at", &time_at}, {"day_from", &day_from}, {"day_to", &day_to}};
    for (const auto& [name, to] : shares) ok &= c.Bind(name, to);
    if (auto h = c.RegisterStruct<Choice>()) h.RegisterMember("id", &Choice::id), h.RegisterMember("name", &Choice::name);
    c.RegisterArray<std::vector<Choice>>();
    if (auto h = c.RegisterStruct<TrafficRow>())
        h.RegisterMember("name", &TrafficRow::name), h.RegisterMember("note", &TrafficRow::note), h.RegisterMember("picture", &TrafficRow::picture);
    c.RegisterArray<std::vector<TrafficRow>>();
    if (auto h = c.RegisterStruct<PlayerRow>())
        h.RegisterMember("initial", &PlayerRow::initial), h.RegisterMember("name", &PlayerRow::name), h.RegisterMember("car", &PlayerRow::car),
            h.RegisterMember("ping", &PlayerRow::ping), h.RegisterMember("you", &PlayerRow::you), h.RegisterMember("host", &PlayerRow::host),
            h.RegisterMember("stand_in", &PlayerRow::stand_in);
    c.RegisterArray<std::vector<PlayerRow>>();
    ok &= c.Bind("players", &players);
    ok &= c.Bind("looks", &looks) && c.Bind("paces", &paces) && c.Bind("densities", &densities) && c.Bind("traffic_cars", &traffic_cars);
    ok &= c.Bind("lines", &lines) && c.Bind("sectors", &sectors) && c.Bind("parts", &parts) && c.Bind("sector_names", &sector_names) && c.Bind("laps", &laps) && c.Bind("standings", &standings);
    for (const char* name : {"resume", "to_start", "recenter", "settings", "controls", "debug", "end", "exit", "restart", "tab", "feel", "set", "side", "pick_look", "pick_pace", "pick_density"})
        ok &= c.BindEventCallback(name, [this, name = std::string(name)](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) { event(name, args); });
    model = c.GetModelHandle();
    return ok;
}

void PauseView::State::event(const std::string& name, const Rml::VariantList& args) {
    const auto arg = [&](size_t i) { return i < args.size() ? args[i].Get<Rml::String>() : Rml::String(); };
    const auto call = [](const std::function<void()>& f) {
        if (f) f();
    };
    if (name == "settings") set_screen(screen == Screen::Settings ? Screen::Session : Screen::Settings);
    else if (name == "controls") set_screen(screen == Screen::Controls ? Screen::Session : Screen::Controls);
    else if (name == "tab" && !(v_headset && arg(0) == "picture")) v_tab = arg(0), dirty(); // (the headset's picture: its defaults)
    else if (name == "feel" && (arg(0) == "motion" || arg(0) == "stick")) v_feel = arg(0), dirty();
    else if (name == "side" && (arg(0) == "weather" || (arg(0) == "traffic" && v_traffic) || (arg(0) == "players" && v_online)))
        side = arg(0), dirty();
    else if ((name == "pick_look" || name == "pick_pace" || name == "pick_density") && locked) {
        // (a guest's: the host's conditions)
    } else if (name == "pick_look" && actions.look && arg(0) != look) { // (for the next drive: this one keeps its own)
        look = arg(0), look_note = look == drive_look ? "" : "Changes on restart", dirty();
        actions.look(look);
    } else if (name == "pick_pace" && arg(0) != pace) {
        pace = arg(0), dirty();
        if (actions.time_speed) actions.time_speed(std::atoi(pace.c_str()));
    } else if (name == "pick_density" && arg(0) != density) {
        density = arg(0), dirty();
        if (actions.density) actions.density(density);
    }
    else if (name == "set") set(arg(0), arg(1));
    else if (name == "end" && timed && !race && !v_online) set_screen(Screen::Results), focus("restart"); // (a race's results come at its end)
    else if (name == "end" || name == "exit") call(actions.exit);
    else if (name == "restart") call(actions.restart);
    else if (name == "resume") call(actions.resume);
    else if (name == "to_start") call(actions.to_start);
    else if (name == "recenter") recentered = true, dirty(), call(actions.recenter);
    else if (name == "debug") call(actions.debug);
}

void PauseView::State::online_now(const Options::Online& o) {
    v_online = true, online_host = o.host, locked = o.locked;
    code = o.code.size() == 6 ? o.code.substr(0, 3) + "-" + o.code.substr(3) : o.code;
    players.clear();
    for (const Options::OnlinePlayer& p : o.players) {
        PlayerRow r;
        r.initial = p.name.empty() ? "?" : Rml::String(1, char(std::toupper(static_cast<unsigned char>(p.name[0]))));
        r.name = p.name, r.car = p.car, r.you = p.you, r.host = p.host, r.stand_in = p.stand_in;
        r.ping = p.ping_ms >= 0 ? std::to_string(p.ping_ms) + " ms" : "";
        players.push_back(std::move(r));
    }
}

void PauseView::State::set(const std::string& key, const std::string& value) {
    if (key == "reset_weather" && !locked) {
        const launcher::Session d;
        look = d.weather_look; look_note = look == drive_look ? "" : "Changes on restart";
        if (actions.reset_weather) actions.reset_weather();
        else {
            if (actions.look) actions.look(look);
            if (actions.rain) actions.rain(d.rain);
            if (actions.clouds) actions.clouds(d.clouds);
            if (actions.fog_km) actions.fog_km(d.fog_km);
            if (actions.storm) actions.storm(d.storm);
            if (actions.wind) actions.wind(d.wind);
            if (actions.hours) actions.hours(float(d.time)/60);
            if (actions.time_speed) actions.time_speed(d.time_speed);
        }
        v_rain=told_rain=0; v_storm=told_storm=0; v_clouds=told_clouds=int(d.clouds*100);
        v_wind=told_wind=int(std::lround(d.wind)); v_fog=told_fog=int(std::lround(launcher::fog_ruler(d.fog_km)));
        v_time=told_time=d.time; pace=std::to_string(d.time_speed);
        describe_weather(); dirty(); return;
    }
    if (key == "reset_traffic" && !locked) {
        density=launcher::Session{}.traffic_density; if (actions.density) actions.density(density); dirty(); return;
    }
    if (key.rfind("reset_", 0) == 0 && actions.reset_settings) {
        settings = actions.reset_settings(key, settings); show_names(); tell(); dirty(); return;
    }
    if (!launcher::set_setting(settings, key, value)) return;
    show_names();
    tell();
}

void PauseView::State::tell() {
    // (each slider the app's from now on: the rain's showing the Storm row or the Clouds', the fog's its visibility)
    const auto slid = [this](int& v, int& told, const std::function<void(float)>& to, float value) {
        if (v == told) return;
        told = v;
        describe_weather();
        dirty();
        if (to) to(value);
    };
    if (locked) // (a guest's: the host's conditions, which the sliders go back to)
        v_rain = told_rain, v_storm = told_storm, v_clouds = told_clouds, v_fog = told_fog, v_wind = told_wind, v_time = told_time;
    if (roam && made) {
        slid(v_rain, told_rain, actions.rain, float(v_rain) / 100 * launcher::Session::kMostRain);
        if (raining) slid(v_storm, told_storm, actions.storm, float(v_storm) / 100);
        else slid(v_clouds, told_clouds, actions.clouds, float(v_clouds) / 100);
        slid(v_fog, told_fog, actions.fog_km, launcher::fog_on_ruler(v_fog));
        slid(v_wind, told_wind, actions.wind, float(v_wind));
    }
    if (roam) v_time = std::min(v_time, launcher::Session::kLatest), slid(v_time, told_time, actions.hours, float(v_time) / 60); // (the strip runs to 24:00)
    if (settings == told) return;
    told = settings;
    dirty();
    if (actions.change) actions.change(settings);
}

// Free roam's weather as the drive has it: the sliders (and as told) at it.
void PauseView::State::weather_now(const Options::Weather& w) {
    made = w.made, named = w.named.empty() ? "As the track has it" : w.named, sky = w.sky.empty() ? "sun" : w.sky;
    const int rain = int(std::lround(std::clamp(w.rain / launcher::Session::kMostRain, 0.0f, 1.0f) * 100));
    v_rain = told_rain = w.rain > 0 ? std::max(rain, 1) : 0; // (a drizzle under 1% still rains)
    v_clouds = told_clouds = int(std::lround(std::clamp(w.clouds, 0.0f, 1.0f) * 100));
    v_fog = told_fog = int(std::lround(launcher::fog_ruler(w.fog_km)));
    v_storm = told_storm = int(std::lround(std::clamp(w.storm, 0.0f, 1.0f) * 100));
    v_wind = told_wind = int(std::lround(w.wind));
    v_time = told_time = std::clamp(int(std::lround(w.hours * 4)) * 15, 0, launcher::Session::kLatest); // (in quarters, as the launcher)
    pace = std::to_string(w.time_speed);
    describe_weather();
    fog_fig = launcher::kilometres_shown(w.fog_km); // (as the drive has it, not the ruler's step)
}

// Free roam's weather rows as the sliders have them, as the launcher's Mode screen shows them (LauncherView's
// describe_weather): the clouds overcast while it rains, the storm only then.
void PauseView::State::describe_weather() {
    raining = v_rain > 0;
    rain_at = float(v_rain) / 100, rain_fig = std::to_string(v_rain);
    clouds_at = raining ? 1.0f : float(v_clouds) / 100, clouds_fig = std::to_string(int(std::lround(clouds_at * 100)));
    storm_at = float(v_storm) / 100, storm_fig = std::to_string(v_storm);
    fog_at = float(v_fog) / 100, fog_fig = launcher::kilometres_shown(launcher::fog_on_ruler(v_fog));
    wind_at = std::clamp(float(v_wind) / launcher::Session::kMostWind, 0.0f, 1.0f), wind_fig = std::to_string(v_wind);
    time_at = float(v_time) / (24 * 60);
    char hm[16];
    std::snprintf(hm, sizeof hm, "%02d:%02d", v_time / 60, v_time % 60);
    time_fig = hm;
    const light::Daylight d = light::daylight();
    day_from = d.rise / 24, day_to = d.set / 24;
    const float h = float(v_time) / 60;
    sun_up = d.rise <= d.set ? h >= d.rise && h < d.set : h >= d.rise || h < d.set;
}

// The card of the session so far, as the lap stands.
void PauseView::State::describe(const hud::LapTimer* timer) {
    timed = timer != nullptr;
    hero.clear(), hero_gain.clear(), hero_quiet = true, fresh = waiting = false, lines.clear(), sectors.clear();
    if (!timer) {
        hero = "No lap timing";
        hero_long = true;
        return;
    }
    const hud::LapState& s = timer->state();
    const hud::TracedLap* before = timer->best_before_session();
    fresh = s.session_best && (!before || s.session_best->time < before->lap.time);
    // A lap that is done, against the best.
    const auto done = [&](const char* name, const hud::Lap& lap) {
        Line l{name, hud::lap_time_text(lap.time), "", !lap.valid, false};
        if (!lap.valid) l.delta = kInvalid;
        else if (fresh && lap.time == s.best->time) l.delta = kNewBest, l.gain = true;
        else if (s.best) l.delta = gap_text(lap.time - s.best->time);
        return l;
    };
    if (s.best) {
        hero = hud::lap_time_text(s.best->time), hero_quiet = false;
        if (fresh && before) hero_gain = gap_text(s.session_best->time - before->lap.time);
        if (s.session_best && !fresh) lines.push_back(done("Best this session", *s.session_best));
    } else {
        hero = s.out_lap() && s.laps.empty() ? "Out lap" : "No time";
    }
    hero_long = hero.size() > 8;
    if (s.last) lines.push_back(done("Last lap", *s.last));
    if (s.out_lap()) {
        waiting = hero != "Out lap";
        return;
    }
    Line now{"This lap, number " + std::to_string(s.lap), hud::lap_time_text(s.time), "", !s.valid, false};
    if (!s.valid) now.delta = kInvalid;
    else if (s.delta) now.delta = gap_text(*s.delta), now.gain = *s.delta < 0;
    lines.push_back(now);
    hud::Snapshot values;
    hud::fill_timing(values, s, timer->now());
    for (size_t i = 0; i < values.timing.sectors.size(); ++i) {
        const hud::SectorValues& v = values.timing.sectors[i];
        Sector out;
        out.name = "Sector " + std::to_string(i + 1);
        out.here = v.state == "current", out.gain = v.state == "faster", out.loss = v.state == "slower";
        out.done = out.gain || out.loss || v.state == "done";
        out.delta = out.gain || out.loss ? gap_text(v.delta) : out.done ? hud::lap_time_text(v.time) : out.here ? "You are here" : "";
        sectors.push_back(out);
    }
}

void PauseView::State::describe_results(const hud::LapTimer& timer) {
    const hud::LapState& s = timer.state();
    const hud::TracedLap *before = timer.best_before_session(), *best = timer.session_best();
    result_quiet = !best, result = best ? hud::lap_time_text(best->lap.time) : "No time", result_long = result.size() > 8;
    result_delta = best && before ? gap_text(best->lap.time - before->lap.time) : "";
    saved = s.best ? hud::lap_time_text(s.best->time) : "", saved_long = saved.size() > 8;
    // The session's best lap against the best before it, along the lap.
    parts.clear();
    std::vector<hud::LapGap> gap;
    const std::vector<double> splits = timer.splits();
    if (best && before) gap = hud::lap_gap(*best, *before);
    graphed = !gap.empty();
    if (graphed && best->lap.sectors.size() == splits.size() + 1 && before->lap.sectors.size() == best->lap.sectors.size())
        for (size_t i = 0; i < best->lap.sectors.size(); ++i) {
            const double from = i ? splits[i - 1] : 0, to = i < splits.size() ? splits[i] : 1, d = best->lap.sectors[i] - before->lap.sectors[i];
            char width[16];
            std::snprintf(width, sizeof width, "%.2f%%", std::max(to - from, 0.0) * 100);
            parts.push_back({"Sector " + std::to_string(i + 1), gap_text(d), width, d < 0});
        }
    if (auto* graph = dynamic_cast<LapGraphElement*>(document->GetElementById("lap-graph"))) graph->set(std::move(gap), splits);
    // Every lap, against the best there is now.
    laps.clear(), sector_names.clear();
    const size_t shown = s.sector_count > 1 && size_t(s.sector_count) <= kMostSectors ? size_t(s.sector_count) : 0;
    for (size_t i = 0; i < shown; ++i) sector_names.push_back("Sector " + std::to_string(i + 1));
    for (size_t n = 0; n < s.laps.size(); ++n) {
        const hud::Lap& lap = s.laps[n];
        LapRow r;
        r.name = std::to_string(n + 1), r.time = hud::lap_time_text(lap.time), r.off = !lap.valid;
        for (size_t i = 0; i < shown; ++i) r.sectors.push_back(i < lap.sectors.size() ? hud::lap_time_text(lap.sectors[i]) : "");
        r.best = best && lap.valid && lap.time == best->lap.time;
        if (!lap.valid) r.delta = kInvalid;
        else if (r.best && fresh) r.delta = kNewBest, r.gain = true;
        else if (s.best) r.delta = gap_text(lap.time - s.best->time);
        laps.push_back(std::move(r));
    }
    scrolls = laps.size() > (options.headset ? 3u : 4u); // (the list's height in pause.rcss)
}

// A race's results: the player's place and how it came, then everyone.
void PauseView::State::describe_race() {
    const openac::race::Result& r = race_result;
    const std::string laps = std::to_string(r.laps) + (r.laps == 1 ? " lap" : " laps");
    r_where = options.track.empty() ? laps : options.track + " · " + laps;
    if (!options.car.empty()) r_where += " · " + options.car;
    const auto down = [](int n) { return "+" + std::to_string(n) + (n == 1 ? " lap" : " laps"); };
    const auto after = [&](const openac::race::Placing& p) -> Rml::String {
        if (p.laps_down > 0) return down(p.laps_down);
        return p.finished ? hud::signed_text(p.time, 3) : "Last lap";
    };
    double fastest = 0;
    for (const openac::race::Placing& p : r.placings)
        if (p.best > 0 && (fastest == 0 || p.best < fastest)) fastest = p.best;
    standings.clear();
    int racing = 0;
    const openac::race::Placing* me = nullptr;
    for (const openac::race::Placing& p : r.placings) {
        Standing s;
        s.pos = std::to_string(p.position), s.car = p.car, s.me = p.me;
        s.racing = !p.finished, racing += !p.finished;
        s.time = p.position == 1 && p.finished ? hud::lap_time_text(p.time) : after(p);
        s.best = p.best > 0 ? hud::lap_time_text(p.best) : "–";
        s.fastest = p.best > 0 && p.best == fastest;
        const int moved = p.grid > 0 ? p.grid - p.position : 0;
        s.up = moved > 0, s.down = moved < 0, s.moved = moved == 0 ? "–" : std::to_string(std::abs(moved));
        if (p.me) me = &p;
        standings.push_back(std::move(s));
    }
    r_note = racing == 0 ? "" : racing == 1 ? "A car is still on its last lap: its place fills in as it finishes."
                                            : std::to_string(racing) + " cars are still on their last lap: their places fill in as they finish.";
    r_place = r_of = r_gap_name = r_gap = r_started = r_moved = r_best = "", r_up = r_down = r_fastest = false;
    if (!me) return;
    r_place = std::to_string(me->position), r_of = "of " + std::to_string(r.placings.size());
    if (me->position == 1) {
        r_gap_name = "Ahead of P2";
        r_gap = r.placings.size() < 2 ? "–" : r.placings[1].finished || r.placings[1].laps_down > 0 ? after(r.placings[1]) : "Still racing";
    } else {
        r_gap_name = "To the winner", r_gap = after(*me);
    }
    const int moved = me->grid > 0 ? me->grid - me->position : 0;
    r_started = me->grid > 0 ? "Started P" + std::to_string(me->grid) : "";
    r_up = moved > 0, r_down = moved < 0;
    r_moved = moved == 0 ? "No change" : std::to_string(std::abs(moved)) + (std::abs(moved) == 1 ? " place" : " places");
    r_best = me->best > 0 ? hud::lap_time_text(me->best) : "No lap";
    r_fastest = me->best > 0 && me->best == fastest;
}

void PauseView::State::read_sticks(double dt) {
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    float x = 0, y = 0, scroll = 0;
    const auto furthest = [](float& to, Sint16 v) {
        if (const float f = float(v) / 32767.0f; std::fabs(f) > std::fabs(to)) to = f;
    };
    for (int i = 0; i < count; ++i)
        if (SDL_Gamepad* p = SDL_GetGamepadFromID(ids[i])) {
            furthest(x, SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTX)), furthest(y, SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY));
            furthest(scroll, SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHTY));
        }
    SDL_free(ids);
    if (std::fabs(scroll) > 0.2f) {
        // What the pointer is on, else the laps.
        Rml::Context* c = surface->context();
        Rml::Element* list = document->GetElementById(race ? "standings" : "laps");
        if (c->GetHoverElement() && pointed) c->ProcessMouseWheel(Rml::Vector2f(0, scroll * float(dt) * 12), 0);
        else if (list) list->SetScrollTop(list->GetScrollTop() + scroll * float(dt) * 900 * c->GetDensityIndependentPixelRatio());
        changed = true;
    }
    const float far = std::max(std::fabs(x), std::fabs(y));
    if (far < 0.3f) stick_free = true, stick = Rml::Input::KI_UNKNOWN;
    if (!stick_free || far < 0.6f) return;
    using namespace Rml::Input;
    const KeyIdentifier k = std::fabs(x) > std::fabs(y) ? (x < 0 ? KI_LEFT : KI_RIGHT) : (y < 0 ? KI_UP : KI_DOWN);
    const Uint64 now = SDL_GetTicks();
    if (k == stick && now < stick_next) return;
    stick_next = now + (k == stick ? 110 : 400), stick = k;
    key(k);
}

PauseView::PauseView() : s_(std::make_unique<State>()) {}

PauseView::~PauseView() {
    if (s_->picture) SDL_DestroyTexture(s_->picture);
}

std::unique_ptr<PauseView> PauseView::create(SDL_Renderer* renderer, const Options& options, Actions actions) {
    if (!start()) return nullptr;
    register_pause_elements(), register_launcher_elements(), PictureElement::register_element();
    std::unique_ptr<PauseView> v(new PauseView);
    State& s = *v->s_;
    s.renderer = renderer, s.options = options, s.actions = std::move(actions);
    s.v_headset = options.headset, s.v_debug = options.debug_panel, s.race = options.race;
    if (const auto& t = options.traffic; t && options.weather) {
        s.v_traffic = true, s.density = t->density, s.lanes_line = t->lanes;
        for (const Options::TrafficCar& c : t->cars) s.traffic_cars.push_back({c.name, c.note, c.picture});
        s.car_count = std::to_string(t->cars.size()) + (t->cars.size() == 1 ? " car" : " cars");
    }
    for (const int p : launcher::Session::kTimeSpeeds) s.paces.push_back({std::to_string(p), launcher::pace_shown(p)});
    s.looks_fixed = !s.actions.look;
    if (options.weather) s.roam = true, s.drive_look = s.look = options.weather->made ? "enhanced" : "vanilla";
    if (s.looks_fixed) s.look_note = "Set in the launcher";
    if (options.online) s.online_now(*options.online), s.side = "players";
    s.weather_now(options.weather.value_or(Options::Weather{}));
    s.where = options.track.empty() ? options.car : options.car.empty() ? options.track : options.car + " at " + options.track;
    s.surface = Surface::create(renderer, "pause", 1280, 720);
    if (!s.surface || !s.bind()) return nullptr;
    s.surface->set_theme("headset", options.headset);
    s.document = s.surface->show(asset("pause/pause.rml"));
    return s.document ? std::move(v) : nullptr;
}

void PauseView::open(const hud::LapTimer* timer, const PlayerSettings& settings, bool stick) {
    State& s = *s_;
    s.settings = s.told = settings;
    s.v_feel = stick ? "stick" : "motion";
    s.show_names();
    if ((!s.options.headset && s.v_tab == "wheel") || (s.options.headset && s.v_tab == "picture")) s.v_tab = "view";
    s.recentered = s.pressed = s.stick_free = false;
    s.describe(timer);
    if (timer) s.describe_results(*timer);
    s.set_screen(Screen::Session);
    s.focus("resume");
}

void PauseView::race(const openac::race::Result& result) {
    State& s = *s_;
    if (result == s.race_result && !s.standings.empty()) return;
    s.race_result = result;
    s.describe_race();
    s.dirty();
}

void PauseView::weather(const Options::Weather& now) {
    s_->weather_now(now);
    s_->dirty();
}

void PauseView::online(const Options::Online& now) {
    s_->online_now(now);
    s_->dirty();
}

void PauseView::show(Screen screen, const std::string& tab) {
    if (tab == "weather" || (tab == "traffic" && s_->v_traffic) || (tab == "players" && s_->v_online)) s_->side = tab;
    else if (tab == "wheel-stick") s_->v_tab = "wheel", s_->v_feel = "stick";
    else if (!tab.empty() && tab != "traffic" && tab != "players") s_->v_tab = s_->v_headset && tab == "picture" ? "view" : tab;
    s_->set_screen(screen);
    if (screen == Screen::Results) s_->focus(s_->race ? "continue" : "restart");
}

PauseView::Screen PauseView::screen() const { return s_->screen; }

void PauseView::back() {
    State& s = *s_;
    if (s.screen == Screen::Settings) s.set_screen(Screen::Session), s.focus("settings");
    else if (s.screen == Screen::Controls) s.set_screen(Screen::Session), s.focus("controls");
    else if (s.screen == Screen::Session && s.actions.resume) s.actions.resume();
}

void PauseView::event(const SDL_Event& e, float scale) {
    State& s = *s_;
    const bool paused = s.screen != Screen::Results; // the buttons the pause screen names work while it shows
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) {
        if (!e.key.repeat) back();
        return;
    }
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_BACKSPACE) {
        if (paused && !e.key.repeat) s.event("to_start", {});
        return;
    }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        using namespace Rml::Input;
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return s.key(KI_UP);
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return s.key(KI_DOWN);
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return s.key(KI_LEFT);
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return s.key(KI_RIGHT);
        case SDL_GAMEPAD_BUTTON_SOUTH: return s.key(KI_RETURN);
        case SDL_GAMEPAD_BUTTON_EAST: return back();
        default: return;
        }
    }
    // A finger (the Quest's panel, a touchscreen) points and presses as the mouse does.
    if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_UP) {
        Rml::Context* c = s.surface->context();
        const Rml::Vector2i size = c->GetDimensions();
        c->ProcessMouseMove(int(e.tfinger.x * float(size.x)), int(e.tfinger.y * float(size.y)), 0);
        if (e.type == SDL_EVENT_FINGER_DOWN) c->ProcessMouseButtonDown(0, 0);
        if (e.type == SDL_EVENT_FINGER_UP) c->ProcessMouseButtonUp(0, 0);
        s.changed = true;
        s.tell();
        return;
    }
    if (window_input(*s.surface->context(), e, scale * kOver)) s.changed = true, s.pointed |= e.type == SDL_EVENT_MOUSE_MOTION;
    s.tell();
}

void PauseView::pointer(bool on, float u, float v, bool pressed) {
    State& s = *s_;
    Rml::Context* c = s.surface->context();
    if (on) {
        const Rml::Vector2i size = c->GetDimensions();
        c->ProcessMouseMove(int(u * float(size.x)), int(v * float(size.y)), 0);
        if (pressed != s.pressed) pressed ? c->ProcessMouseButtonDown(0, 0) : c->ProcessMouseButtonUp(0, 0);
        s.pressed = pressed, s.changed = true;
    } else if (s.pointed) {
        if (s.pressed) c->ProcessMouseButtonUp(0, 0);
        c->ProcessMouseLeave();
        s.pressed = false, s.changed = true;
    }
    s.pointed = on;
    s.tell();
}

void PauseView::render(int width, int height) {
    State& s = *s_;
    if (width <= 0 || height <= 0) return;
    const Uint64 now = SDL_GetTicksNS();
    const double dt = s.last_render ? std::min(double(now - s.last_render) / 1e9, 0.1) : 0;
    s.last_render = now;
    Rml::Context* c = s.surface->context();
    if (!s.picture || width != s.width || height != s.height) {
        if (s.picture) SDL_DestroyTexture(s.picture);
        s.picture = SDL_CreateTexture(s.renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width * kOver, height * kOver);
        if (!s.picture) {
            std::fprintf(stderr, "no picture of %dx%d for the pause screen: %s\n", width * kOver, height * kOver, SDL_GetError());
            return;
        }
        SDL_SetTextureBlendMode(s.picture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        SDL_SetTextureScaleMode(s.picture, SDL_SCALEMODE_LINEAR);
        s.width = width, s.height = height, s.changed = true;
        s.surface->resize(width * kOver, height * kOver);
        const float fit = s.options.headset ? std::min(float(width) / 1280, float(height) / 720) : std::min(float(width) / 1600, float(height) / 900);
        c->SetDensityIndependentPixelRatio(std::max(fit, 0.4f) * kOver);
    }
    s.read_sticks(dt);
    c->Update();
    s.tell();
    if (s.changed || c->GetNextUpdateDelay() <= 0.02) {
        s.changed = false;
        SDL_Texture* target = SDL_GetRenderTarget(s.renderer);
        SDL_SetRenderTarget(s.renderer, s.picture);
        SDL_SetRenderDrawColor(s.renderer, 0, 0, 0, 0);
        SDL_RenderClear(s.renderer);
        s.surface->render();
        SDL_SetRenderTarget(s.renderer, target);
    }
    SDL_RenderTexture(s.renderer, s.picture, nullptr, nullptr);
}

} // namespace openac::ui
