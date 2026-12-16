#include "openac/ui/launcher_view.h"

#include "openac_version.h"

#include "openac/formats/ac/track.h"
#include "openac/hud/lap_timer.h"
#include "openac/hud/track_map.h"
#include "openac/light/day.h"
#include "openac/light/made_weather.h"
#include "openac/formats/traffic_lanes.h"
#include "openac/stream/track_pack.h"
#include "openac/traffic/traffic.h"
#include "openac/ui/launcher_elements.h"
#include "openac/ui/pause_elements.h"
#include "openac/ui/picture_element.h"
#include "openac/ui/pictures.h"
#include "openac/ui/start_map.h"
#include "openac/ui/window_input.h"

#include "base/file.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <future>
#include <map>
#include <set>

namespace openac::ui {

using launcher::Session;

namespace {

// What the document binds.
// state: "" (in the library), "get" (Steam's, not downloaded), "waiting", "going", "failed"; share: how far it is.
// pack (a track's): "" or "wants" (its pack wanted), "going" (being packed; pack_share how far).
struct Card {
    Rml::String id, name, meta, picture, outline, state, share, pack, pack_share;
    bool operator==(const Card&) const = default;
};
// A row of Jobs: a download (Steam's, CSP's), a mod installed or a track packed. state "going", "waiting", "failed" or
// "done"; kind its words ("Pack", "Mod", "Steam download"); icon "pack" or "get"; tone of its line: "", "caution", "done".
struct JobRow {
    Rml::String key, name, kind, icon, state, line, share, tone;
    bool operator==(const JobRow&) const = default;
};
struct Choice {
    Rml::String id, name, note, picture;
    bool operator==(const Choice&) const = default;
};
struct Place { // on the grid
    Rml::String number, name, livery;
    bool player = false, right = false; // right: the second of its row
};
// The game's weathers of one sky (launcher::weather_kind), a row of the Vanilla weather's choices.
struct WeatherGroup {
    Rml::String kind; // "fog", "sun", "clouds": its icon
    std::vector<Choice> items;
};
struct Stepper {
    Rml::String id, name, value;
    bool least = false, most = false;
};
struct TrafficCar { // free roam's
    Rml::String id, name, note, picture;
    bool on = false; // among the chosen
};
struct Station {
    Rml::String id, label, value, sub;
};
// A car or a track on the Headset screen. status: "on" (on both), "pc" (only here), "risk" (only on the headset),
// "queued", "sending".
struct HsCard {
    Rml::String key, n, name, meta, picture, outline, status, status_text, action;
    bool chosen = false;
    bool operator==(const HsCard&) const = default;
};

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Every word of `query` somewhere in `text`.
bool matches(const std::string& text, const std::string& query) {
    const std::string in = lower(text), q = lower(query);
    for (size_t at = 0; at < q.size();) {
        const size_t end = std::min(q.find(' ', at), q.size());
        if (end > at && in.find(q.substr(at, end - at)) == std::string::npos) return false;
        at = end + 1;
    }
    return true;
}

std::string kilometres(int metres) {
    char out[32];
    std::snprintf(out, sizeof out, "%.1f", metres / 1000.0);
    return out;
}

std::string count_of(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

// Bytes as "2.5" (GB).
std::string gb(std::uint64_t bytes, int decimals = 1) {
    char out[32];
    std::snprintf(out, sizeof out, "%.*f", decimals, double(bytes) / 1e9);
    return out;
}

// Bytes as "114 MB", or "1.2 GB" from a gigabyte.
std::string size_of(std::uint64_t bytes) {
    char out[32];
    if (bytes >= 1'000'000'000) std::snprintf(out, sizeof out, "%.1f GB", double(bytes) / 1e9);
    else std::snprintf(out, sizeof out, "%d MB", int((bytes + 500'000) / 1'000'000));
    return out;
}

// Finer for what is small: "280 KB", "4.4 MB", then as size_of.
std::string size_small(std::uint64_t bytes) {
    char out[32];
    if (bytes < 1'000'000) std::snprintf(out, sizeof out, "%d KB", int((bytes + 500) / 1000));
    else if (bytes < 10'000'000) std::snprintf(out, sizeof out, "%.1f MB", double(bytes) / 1e6);
    else return size_of(bytes);
    return out;
}

std::string percent(double share) { return std::to_string(int(std::lround(std::clamp(share, 0.0, 1.0) * 100))) + "%"; }

std::string joined(const std::string& a, const std::string& b, const char* between) { return a.empty() ? b : b.empty() ? a : a + between + b; }

const char* screen_name(LauncherView::Screen s) {
    switch (s) {
    case LauncherView::Screen::Car: return "car";
    case LauncherView::Screen::Track: return "track";
    case LauncherView::Screen::Mode: return "mode";
    case LauncherView::Screen::Folder: return "folder";
    case LauncherView::Screen::Starting: return "starting";
    case LauncherView::Screen::Reading: return "reading";
    case LauncherView::Screen::Empty: return "empty";
    case LauncherView::Screen::GameFiles: return "game-files";
    case LauncherView::Screen::Headset: return "headset";
    case LauncherView::Screen::SignIn: return "sign-in";
    case LauncherView::Screen::Settings: return "settings";
    }
    return "";
}

// A layout's line and its places, read on a thread of its own.
struct Ground {
    std::shared_ptr<const hud::TrackMap> map;
    std::vector<ac::TrackPlace> places;
    bool lanes = false; // traffic lanes: the layout's ai/fast_lane.aip (docs/TRAFFIC.md)
    std::string lanes_line; // whose they are and how much road
};

Ground read_ground(const std::string& folder, const std::string& layout) {
    Ground g;
    // (A track sent with its pack alone: its models' places from the pack.)
    std::unique_ptr<stream::TrackPack> pack;
    if (const std::string at = stream::find_track_pack(folder); !at.empty()) pack = stream::TrackPack::open(at);
    const auto l = ac::track_layout(folder, layout, pack != nullptr);
    if (!l) return g;
    if (const auto lanes = read_traffic_lanes(l->traffic_dirs())) g.lanes = !lanes->lanes.empty(), g.lanes_line = lanes_credit(*lanes);
    for (const auto& m : l->models) {
        if (gt3r::host_path_exists(l->root + "/" + m.file)) {
            const auto p = ac::read_track_places(l->root + "/" + m.file);
            g.places.insert(g.places.end(), p.begin(), p.end());
        } else if (pack) {
            const int source = pack->source_of(m.file);
            for (const stream::TrackPack::Place& p : pack->places())
                if (source >= 0 && p.source == unsigned(source)) g.places.push_back(p.place);
        }
    }
    const auto line = ac::read_ai_line(*l);
    const auto gates = hud::timing_gates(g.places);
    if (line && !gates.empty()) g.map = hud::make_track_map(*line, hud::LapTimer(gates, &*line).start_along(), gates[0]);
    return g;
}

} // namespace

struct LauncherView::State {
    std::unique_ptr<Surface> surface;
    Rml::ElementDocument* document = nullptr;
    Rml::DataModelHandle model;
    Actions actions;
    bool headset = false, changed = true, scroll_to_chosen = false, scroll_to_you = false, scroll_to_opponent = false;
    Screen screen = Screen::Folder, back_to = Screen::Car;
    launcher::Library library;
    Session session;
    unsigned arrivals = 0;
    int columns = 0;
    // A finger (the headset's pointer is one) presses where it went down until it has clearly moved on: pulling the
    // trigger turns the hand a little. Then it scrolls, from there, and presses nothing.
    bool dragging = false; // scrolling: clicks do nothing
    bool holding = false;  // not moved on yet
    bool touching = false; // down: the mouse SDL may report beside it is the same pointer
    bool by_touch = false; // the last press a finger's (a touchscreen's)
    Rml::Vector2f touched{}, passed{}; // where it went down; how far it was from there when it moved on
    Uint64 touched_at = 0;
    bool held(Rml::Vector2f at, Uint64 now) const {
        const float far = (headset ? 32.f : 12.f) * (now - touched_at < 200'000'000 ? 2.f : 1.f) * dp;
        return std::hypot(at.x - touched.x, at.y - touched.y) <= far;
    }
    float dp = 1;

    // Bound.
    Rml::String v_screen = "folder";
    Rml::String car_name, car_bhp, car_line, car_picture, skin_name;
    Rml::String track_name, track_km, track_line, track_picture, track_outline;
    Rml::String car_id, skin_id, track_id, layout_id, weather_id, start_id, session_line;
    std::vector<Card> cars, tracks;
    std::vector<Choice> skins, layouts, weathers, starts, kinds, brands, countries;
    std::vector<Station> stations;
    Rml::String car_query, track_query, kind = "all", brand = "all", country = "all", car_hint, track_hint;
    int time = 600, car_letters = 0, track_letters = 0; // (the names' lengths: long ones are set smaller)
    Rml::String clock;
    // The race.
    Rml::String mode, fill, grid_count, grid_line, grid_query, choosing_title, chosen_id;
    std::vector<Choice> modes{{"hotlap", "Hot lap", "Alone, on the clock", ""}, {"race", "Race", "AI grid, laps", ""}, {"freeroam", "Free roam", "Open roads, traffic", ""}};
    // The weather and the time of day (docs/LAUNCHER.md "Mode"): its look; the Enhanced weather's rulers (their slid
    // values, what they were last shown at, where their needles are, their figures); the Vanilla one's rows; the day's
    // strip (the time's share of the day, the sun up between day_from and day_to); the clock's pace.
    Rml::String weather_look = "enhanced", rain_fig, clouds_fig, fog_fig, wind_fig, storm_fig, time_fig, pace = "0";
    int rain_pct = 0, clouds_pct = 35, fog_pos = 0, wind_kmh = 14, storm_pct = 0, rain_shown = -1, clouds_shown = -1, fog_shown = -1, wind_shown = -1, storm_shown = -1;
    float rain_at = 0, clouds_at = 0, fog_at = 0, wind_at = 0, storm_at = 0, time_at = 0, day_from = 0, day_to = 1;
    bool raining = false, sun_up = true;
    std::vector<Choice> looks{{"vanilla", "Vanilla", "", ""}, {"enhanced", "Enhanced", "", ""}};
    std::vector<Choice> paces;
    std::vector<WeatherGroup> weather_groups;
    // Free roam: the traffic's cars as they will be, and (choosing them) every car.
    Rml::String traffic_fill, traffic_density, traffic_query, lanes_line;
    std::vector<Choice> traffic_fills{{"default", "Default", "", ""}, {"chosen", "Choose cars", "", ""}};
    std::vector<Choice> traffic_densities{{"off", "Off", "", ""}, {"light", "Light", "", ""}, {"normal", "Normal", "", ""}, {"heavy", "Heavy", "", ""}};
    std::vector<TrafficCar> traffic_cards, traffic_list;
    bool traffic_choosing = false, traffic_lanes = true;
    Rml::String traffic_list_for = "\n";
    std::vector<Choice> fills{{"car", "Same car", "", ""}, {"class", "Same class", "", ""}, {"chosen", "Choose cars", "", ""}};
    std::vector<Choice> grid_cars; // to choose an opponent's from
    std::vector<Stepper> steppers;
    std::vector<Place> places;
    int choosing = -1; // the opponent whose car is being chosen
    std::vector<launcher::GridCar> grid;
    std::map<std::string, std::vector<std::string>> skins_of;
    Rml::String grid_cars_for = "\n";
    Rml::String app_version = "open-ac " OPENAC_VERSION, folder, folder_name, folder_found, progress_line, progress_share = "0%", notice, library_line;
    bool folder_usable = false, v_headset = false, base_files = true;
    // What the lists were last made for.
    std::array<Rml::String, 4> cars_for;
    std::array<Rml::String, 3> tracks_for;
    Rml::String have = "all"; // with Steam's catalog: "all", or "here" (downloaded only)
    Rml::String folder_for = "\n", content;

    // Steam (set_steam). `installed`: the library as read; `library` is it with the catalog's cars and tracks added.
    bool steam_on = false, skip_steam = false, st_reading = false, catalog_on = false;
    bool sign_in_back = false; // signing in from Settings: Back to it, not the way without Steam
    bool filters_open = false;  // the cars' Filters (class, brand) open, in the crowded row with Steam
    int filter_count = 0;       // how many of them are set
    Rml::String filter_show;    // "Show 12 cars"
    steam::Service::Snapshot steam;
    launcher::Library installed, catalog;
    std::uint64_t free_bytes = 0;
    Rml::String st_account = "signed-out", st_name, st_dlc_line, st_problem, st_code;
    Rml::String car_status, track_status, drive_mode = "drive";
    Rml::String st_read_share = "0%", set_storage_line, set_storage_share = "0%", base_line, base_share = "0%";
    bool base_going = false;
    std::vector<JobRow> job_rows;
    std::vector<Rml::String> folder_parts;
    // CSP's configs (set_configs): Settings' rows, and Drive's hint (any wait: Steam's too).
    bool csp_on = false;
    configs::Service::Snapshot csp;
    Rml::String csp_head, csp_sub, csp_act, csp_do, csp_tone, extras_line, extras_act; // csp_do: "check", "update", "retry"
    bool hint_on = false, hint_bar = false, hint_skip = false, hint_caution = false, hint_retry = false;
    Rml::String hint_head, hint_names, hint_share = "0%", hint_amount;
    std::string skipped;     // the car and track whose optional downloads Drive goes without
    std::string asked_track; // the last track whose extras were asked for
    std::vector<std::string> hint_failed; // the keys Try again asks for
    // Jobs: the heavy ones (set_jobs), the downloads (Steam's and the configs'), and the downloads that ended, kept
    // until dismissed (a key that left its queue without being given up here).
    std::vector<launcher::Job> heavy;
    std::vector<JobRow> ended;                 // downloads that ended, latest last
    std::map<std::string, JobRow> open_rows;   // the downloads waiting or going last time, by key
    std::set<std::string> given_up;            // downloads given up here (not "done" when they leave)
    bool jobs_open = false, jobs_bar = false, jobs_finished = false, jobs_any = false;
    Rml::String jobs_label, jobs_share = "0%", jobs_line;
    void describe_jobs(); // the rows and the header's item
    std::string job_line(const launcher::Job& j) const;
    std::string installed_line(const mods::Installed& m) const;
    // Packing (set_packing): the chosen track's band, the confirmation, Settings' Big tracks.
    bool packs_on = false, pack_only = false, confirm_open = false, cf_can = true, cf_short = false, models_go = true;
    Packing packing;
    Rml::String tp_state, tp_line, tp_share = "0%", tp_pct, tp_figures, tp_packed, cf_name, cf_pack, cf_warn, cf_size, cf_models, cf_minutes, cf_room;
    int to_pack_n = 0;
    std::string pack_for() const; // the chosen track's pack job's state: "", "waiting", "going", "failed", "done"
    const launcher::Job* pack_job(const std::string& track) const;
    void describe_packing(); // the chosen track's band and the confirmation
    std::string drive_why; // Drive grayed by "pack" (the track wants its pack) or "jobs" (a heavy job)
    // Its hint then (tip_kind "jobs" or "pack"): a title; the job going, how far (tip_pct, "" while it waits) and how
    // many more wait; or why the track is packed first.
    Rml::String tip_kind, tip_title, tip_job, tip_pct, tip_share = "0%", tip_more, tip_why;
    bool drive_tip = false, hint_pack = false; // the hint shown by a press on grayed Drive; its Pack now
    void describe_configs();   // Settings' rows
    Rml::String cars_owned, cars_here, tracks_owned, tracks_here; // (the stage with nothing chosen)
    bool signed_in() const { return steam_on && steam.account == steam::Service::Account::SignedIn; }
    // Steam's catalog in the lists: read, or kept from the last start while signing in again (or offline).
    bool catalog_shown() const {
        using Account = steam::Service::Account;
        return steam_on && steam.catalog && (steam.account == Account::SignedIn || steam.account == Account::Connecting || steam.account == Account::Offline);
    }
    // The queue's entry for a car or a track; null when it is not queued.
    const steam::Service::Download* queued(steam::Service::Kind kind, const std::string& id) const {
        if (!steam_on) return nullptr;
        for (const steam::Service::Download& d : steam.queue)
            if (d.kind == kind && lower(d.id) == lower(id)) return &d;
        return nullptr;
    }
    // The card's state of a car or a track, and how far its download is.
    std::pair<std::string, std::string> state_of(steam::Service::Kind kind, const std::string& id, bool here) const {
        if (here) return {"", "0%"};
        const steam::Service::Download* d = queued(kind, id);
        if (!d) return {"get", "0%"};
        using State = steam::Service::Download::State;
        if (d->state == State::Failed) return {"failed", "0%"};
        if (d->state == State::Waiting) return {"waiting", "0%"};
        return {"going", percent(d->bytes > 0 ? double(d->done) / double(d->bytes) : 0)};
    }
    std::string status_line(steam::Service::Kind kind, const std::string& id, bool here, std::uint64_t bytes) const;
    void take_library(bool fresh); // `library` made again from `installed` and the catalog
    void describe_steam();         // the header's downloads, the settings, the sign-in
    void download(steam::Service::Kind kind, const std::string& id);
    Screen first_screen() const; // for the library as it is
    std::string catalog_for;     // what `library` was last made of

    // The headset on a PC's cable (set_headset).
    bool hs_on = false, base_here = false;
    bool manager = false; // open-ac-manager: the Headset screen and the folder's alone
    // Settings' tabs: the player's settings (set_player_settings) as last told, and the names of their choices.
    launcher::PlayerSettings player, player_told;
    Rml::String set_tab = "view", s_mirrors = "basic", s_msaa = "off", s_reflections = "sky";
    void name_settings() {
        s_mirrors = launcher::name_of(player.mirrors), s_msaa = launcher::name_of(player.msaa), s_reflections = launcher::name_of(player.reflections);
    }
    void tell_settings() { // (the sliders write theirs themselves)
        if (player == player_told) return;
        player_told = player, dirty();
        if (actions.settings) actions.settings(player);
    }
    transfer::Snapshot hs;
    std::set<std::string> picked; // keys chosen to send
    Screen session_screen = Screen::Car; // where Back to the session goes
    Rml::String hs_plug = "none", hs_name = "Headset", hs_state, hs_tone, hs_send_share = "0%";
    bool hs_sending = false, hs_counting = false, hs_can_send = false, hs_too_much = false;
    Rml::String hs_free, hs_room_line, hs_w_cars = "0%", hs_w_tracks = "0%", hs_w_other = "0%", hs_w_arriving = "0%";
    Rml::String hs_gb_cars, hs_gb_tracks, hs_gb_other, hs_gb_arriving;
    Rml::String hs_base, hs_base_line, hs_base_share = "0%", hs_base_pct, hs_base_progress;
    Rml::String hs_tab = "cars", hs_which = "all", hs_query;
    int hs_n_all = 0, hs_n_on = 0, hs_n_pc = 0, hs_n_risk = 0, hs_pc_cars = 0, hs_pc_tracks = 0;
    std::vector<HsCard> hs_items;
    std::array<Rml::String, 3> hs_items_for; // the tab, the filter and the search the cards were made for
    Rml::String hs_picked_title, hs_picked_line, hs_send_label;
    Rml::String hs_going_act, hs_going, hs_going_title, hs_going_name, hs_going_pct, hs_going_share = "0%", hs_going_line, hs_cable_line;

    std::string ground_for; // the layout the map was asked for
    std::future<Ground> ground_coming;
    Ground ground;

    bool bind();
    void event(const std::string& name, const Rml::VariantList& args);
    void dirty() { model.DirtyAllVariables(), changed = true; }
    const launcher::Track* track() const { return library.track(session.track); }
    const launcher::Layout* layout() const {
        if (const launcher::Track* t = track())
            for (const launcher::Layout& l : t->layouts)
                if (l.id == session.layout) return &l;
        return nullptr;
    }
    // How many cars the chosen layout's grid holds, and the session held to it.
    int grid_places() const {
        int starts = -1;
        if (ground_for == session.track + "/" + session.layout && !ground.places.empty())
            for (starts = 0; has_place("AC_START_" + std::to_string(starts));) ++starts;
        return launcher::grid_places(starts, layout() ? layout()->boxes : 0);
    }
    bool has_place(const std::string& name) const {
        return std::any_of(ground.places.begin(), ground.places.end(), [&](const ac::TrackPlace& p) { return p.name == name; });
    }
    Session fitted() const {
        Session s = session;
        launcher::fit_grid(s, grid_places());
        return s;
    }
    void step(const std::string& what, int by);
    void press_place(size_t at);
    void choose_fill(const std::string& to);
    void choose_opponent(const std::string& car);
    void line_up(); // the grid and its texts
    void list_grid_cars();
    void list_traffic_cars();
    std::vector<std::string> traffic_kinds() const; // the cars the traffic will be drawn as, by id
    void pick_car(const std::string& id);
    void describe();  // the session's texts
    void describe_weather(); // the weather's and the time's controls
    void list_cars();
    void list_tracks();
    void look_at_folder();
    void read_map();
    void describe_headset();
    void list_headset();
    std::string item_name(transfer::Kind kind, const std::string& id) const;
    void set_screen(Screen s) {
        if (s == Screen::Starting && screen != s) back_to = screen;
        if (s == Screen::Car || s == Screen::Track || s == Screen::Mode) session_screen = s;
        screen = s, v_screen = screen_name(s);
        choosing = -1, filters_open = false;
        if (s == Screen::Mode) read_map(), scroll_to_you = true;
        describe();
    }
};

bool LauncherView::State::bind() {
    Rml::DataModelConstructor c = surface->context()->CreateDataModel("launcher");
    if (!c) return false;
    if (auto h = c.RegisterStruct<Card>())
        h.RegisterMember("id", &Card::id), h.RegisterMember("name", &Card::name), h.RegisterMember("meta", &Card::meta),
            h.RegisterMember("picture", &Card::picture), h.RegisterMember("outline", &Card::outline),
            h.RegisterMember("state", &Card::state), h.RegisterMember("share", &Card::share), h.RegisterMember("pack", &Card::pack),
            h.RegisterMember("pack_share", &Card::pack_share);
    if (auto h = c.RegisterStruct<JobRow>())
        h.RegisterMember("key", &JobRow::key), h.RegisterMember("name", &JobRow::name), h.RegisterMember("kind", &JobRow::kind),
            h.RegisterMember("icon", &JobRow::icon), h.RegisterMember("state", &JobRow::state), h.RegisterMember("line", &JobRow::line),
            h.RegisterMember("share", &JobRow::share), h.RegisterMember("tone", &JobRow::tone);
    if (auto h = c.RegisterStruct<Choice>())
        h.RegisterMember("id", &Choice::id), h.RegisterMember("name", &Choice::name), h.RegisterMember("note", &Choice::note),
            h.RegisterMember("picture", &Choice::picture);
    if (auto h = c.RegisterStruct<Station>())
        h.RegisterMember("id", &Station::id), h.RegisterMember("label", &Station::label), h.RegisterMember("value", &Station::value),
            h.RegisterMember("sub", &Station::sub);
    if (auto h = c.RegisterStruct<HsCard>())
        h.RegisterMember("key", &HsCard::key), h.RegisterMember("n", &HsCard::n), h.RegisterMember("name", &HsCard::name),
            h.RegisterMember("meta", &HsCard::meta), h.RegisterMember("picture", &HsCard::picture), h.RegisterMember("outline", &HsCard::outline),
            h.RegisterMember("status", &HsCard::status), h.RegisterMember("status_text", &HsCard::status_text),
            h.RegisterMember("action", &HsCard::action), h.RegisterMember("chosen", &HsCard::chosen);
    if (auto h = c.RegisterStruct<Place>())
        h.RegisterMember("number", &Place::number), h.RegisterMember("name", &Place::name), h.RegisterMember("livery", &Place::livery),
            h.RegisterMember("player", &Place::player), h.RegisterMember("right", &Place::right);
    if (auto h = c.RegisterStruct<TrafficCar>())
        h.RegisterMember("id", &TrafficCar::id), h.RegisterMember("name", &TrafficCar::name), h.RegisterMember("note", &TrafficCar::note),
            h.RegisterMember("picture", &TrafficCar::picture), h.RegisterMember("on", &TrafficCar::on);
    c.RegisterArray<std::vector<TrafficCar>>();
    if (auto h = c.RegisterStruct<Stepper>())
        h.RegisterMember("id", &Stepper::id), h.RegisterMember("name", &Stepper::name), h.RegisterMember("value", &Stepper::value),
            h.RegisterMember("least", &Stepper::least), h.RegisterMember("most", &Stepper::most);
    c.RegisterArray<std::vector<Place>>(), c.RegisterArray<std::vector<Stepper>>();
    c.RegisterArray<std::vector<Choice>>();
    if (auto h = c.RegisterStruct<WeatherGroup>()) h.RegisterMember("kind", &WeatherGroup::kind), h.RegisterMember("items", &WeatherGroup::items);
    c.RegisterArray<std::vector<WeatherGroup>>();
    c.RegisterArray<std::vector<Card>>(), c.RegisterArray<std::vector<Station>>();
    c.RegisterArray<std::vector<HsCard>>(), c.RegisterArray<std::vector<JobRow>>(), c.RegisterArray<std::vector<Rml::String>>();
    bool ok = true;
    const std::pair<const char*, Rml::String*> texts[] = {
        {"screen", &v_screen}, {"car_name", &car_name}, {"car_bhp", &car_bhp}, {"car_line", &car_line}, {"car_picture", &car_picture},
        {"skin_name", &skin_name}, {"track_name", &track_name}, {"track_km", &track_km}, {"track_line", &track_line},
        {"track_picture", &track_picture}, {"track_outline", &track_outline}, {"car_id", &car_id}, {"skin_id", &skin_id},
        {"track_id", &track_id}, {"layout_id", &layout_id}, {"weather_id", &weather_id}, {"start_id", &start_id},
        {"session_line", &session_line}, {"car_query", &car_query}, {"track_query", &track_query}, {"kind", &kind}, {"brand", &brand}, {"have", &have},
        {"country", &country}, {"car_hint", &car_hint}, {"track_hint", &track_hint}, {"clock", &clock}, {"folder", &folder}, {"folder_name", &folder_name}, {"app_version", &app_version},
        {"folder_found", &folder_found}, {"progress_line", &progress_line}, {"progress_share", &progress_share}, {"notice", &notice},
        {"library_line", &library_line}, {"hs_plug", &hs_plug}, {"hs_name", &hs_name}, {"hs_state", &hs_state}, {"hs_tone", &hs_tone},
        {"hs_send_share", &hs_send_share}, {"hs_free", &hs_free}, {"hs_room_line", &hs_room_line}, {"hs_w_cars", &hs_w_cars},
        {"hs_w_tracks", &hs_w_tracks}, {"hs_w_other", &hs_w_other}, {"hs_w_arriving", &hs_w_arriving}, {"hs_gb_cars", &hs_gb_cars},
        {"hs_gb_tracks", &hs_gb_tracks}, {"hs_gb_other", &hs_gb_other}, {"hs_gb_arriving", &hs_gb_arriving}, {"hs_base", &hs_base},
        {"hs_base_line", &hs_base_line}, {"hs_base_share", &hs_base_share}, {"hs_base_pct", &hs_base_pct},
        {"hs_base_progress", &hs_base_progress}, {"hs_tab", &hs_tab}, {"hs_which", &hs_which}, {"hs_query", &hs_query},
        {"hs_picked_title", &hs_picked_title}, {"hs_picked_line", &hs_picked_line}, {"hs_send_label", &hs_send_label},
        {"hs_going", &hs_going}, {"hs_going_title", &hs_going_title}, {"hs_going_name", &hs_going_name}, {"hs_going_pct", &hs_going_pct},
        {"hs_going_share", &hs_going_share}, {"hs_going_line", &hs_going_line}, {"hs_cable_line", &hs_cable_line}, {"hs_going_act", &hs_going_act},
        {"mode", &mode}, {"fill", &fill}, {"grid_count", &grid_count}, {"grid_line", &grid_line}, {"grid_query", &grid_query},
        {"choosing_title", &choosing_title}, {"chosen_id", &chosen_id}, {"traffic_fill", &traffic_fill}, {"traffic_density", &traffic_density}, {"lanes_line", &lanes_line},
        {"traffic_query", &traffic_query}, {"st_account", &st_account}, {"st_name", &st_name},
        {"st_dlc_line", &st_dlc_line}, {"st_problem", &st_problem}, {"st_code", &st_code}, {"jobs_label", &jobs_label},
        {"jobs_share", &jobs_share}, {"jobs_line", &jobs_line}, {"car_status", &car_status}, {"track_status", &track_status},
        {"drive_mode", &drive_mode}, {"st_read_share", &st_read_share}, {"cars_owned", &cars_owned}, {"cars_here", &cars_here},
        {"tracks_owned", &tracks_owned}, {"tracks_here", &tracks_here}, {"set_storage_line", &set_storage_line},
        {"set_storage_share", &set_storage_share}, {"base_line", &base_line}, {"base_share", &base_share}, {"filter_show", &filter_show},
        {"csp_head", &csp_head}, {"csp_sub", &csp_sub}, {"csp_act", &csp_act}, {"csp_do", &csp_do}, {"csp_tone", &csp_tone}, {"extras_line", &extras_line},
        {"extras_act", &extras_act}, {"tp_state", &tp_state}, {"tp_line", &tp_line}, {"tp_share", &tp_share}, {"tp_pct", &tp_pct},
        {"tp_figures", &tp_figures}, {"tp_packed", &tp_packed}, {"cf_name", &cf_name},
        {"cf_pack", &cf_pack}, {"tip_kind", &tip_kind}, {"tip_title", &tip_title}, {"tip_job", &tip_job}, {"tip_pct", &tip_pct},
        {"tip_share", &tip_share}, {"tip_more", &tip_more}, {"tip_why", &tip_why}, {"cf_warn", &cf_warn}, {"cf_size", &cf_size}, {"cf_models", &cf_models}, {"cf_minutes", &cf_minutes}, {"cf_room", &cf_room}, {"hint_head", &hint_head}, {"hint_names", &hint_names}, {"hint_share", &hint_share}, {"hint_amount", &hint_amount},
        {"weather_look", &weather_look}, {"rain_fig", &rain_fig}, {"clouds_fig", &clouds_fig}, {"fog_fig", &fog_fig}, {"wind_fig", &wind_fig}, {"storm_fig", &storm_fig}, {"time_fig", &time_fig}, {"pace", &pace}};
    for (const auto& [name, to] : texts) ok &= c.Bind(name, to);
    ok &= c.Bind("cars", &cars) && c.Bind("tracks", &tracks) && c.Bind("hs_items", &hs_items) && c.Bind("job_rows", &job_rows) && c.Bind("folder_parts", &folder_parts);
    ok &= c.Bind("to_pack_n", &to_pack_n);
    for (const auto& [name, to] : {std::pair{"jobs_open", &jobs_open}, std::pair{"jobs_bar", &jobs_bar}, std::pair{"jobs_finished", &jobs_finished},
                                   std::pair{"jobs_any", &jobs_any}, std::pair{"packs_on", &packs_on}, std::pair{"pack_only", &pack_only},
                                   std::pair{"drive_tip", &drive_tip}, std::pair{"hint_pack", &hint_pack}, std::pair{"confirm_open", &confirm_open}, std::pair{"cf_can", &cf_can},
                                   std::pair{"cf_short", &cf_short}, std::pair{"models_go", &models_go}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"steam_on", &steam_on}, std::pair{"skip_steam", &skip_steam}, std::pair{"st_reading", &st_reading}, std::pair{"catalog_on", &catalog_on}, std::pair{"sign_in_back", &sign_in_back}, std::pair{"filters_open", &filters_open}, std::pair{"base_going", &base_going},
                                   std::pair{"csp_on", &csp_on}, std::pair{"hint_on", &hint_on}, std::pair{"hint_bar", &hint_bar}, std::pair{"hint_skip", &hint_skip},
                                   std::pair{"hint_caution", &hint_caution}, std::pair{"hint_retry", &hint_retry}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"hs_on", &hs_on}, std::pair{"hs_sending", &hs_sending}, std::pair{"hs_counting", &hs_counting},
                                   std::pair{"hs_can_send", &hs_can_send}, std::pair{"hs_too_much", &hs_too_much}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"hs_n_all", &hs_n_all}, std::pair{"hs_n_on", &hs_n_on}, std::pair{"hs_n_pc", &hs_n_pc},
                                   std::pair{"hs_n_risk", &hs_n_risk}, std::pair{"filter_count", &filter_count}, std::pair{"hs_pc_cars", &hs_pc_cars}, std::pair{"hs_pc_tracks", &hs_pc_tracks}})
        ok &= c.Bind(name, to);
    const std::pair<const char*, std::vector<Choice>*> choices[] = {{"skins", &skins}, {"layouts", &layouts}, {"weathers", &weathers},
                                                                    {"starts", &starts}, {"kinds", &kinds}, {"brands", &brands},
                                                                    {"countries", &countries}, {"modes", &modes}, {"fills", &fills},
                                                                    {"grid_cars", &grid_cars}, {"looks", &looks}, {"paces", &paces}};
    for (const auto& [name, to] : choices) ok &= c.Bind(name, to);
    ok &= c.Bind("steppers", &steppers) && c.Bind("places", &places) && c.Bind("choosing", &choosing);
    ok &= c.Bind("weather_groups", &weather_groups) && c.Bind("rain_pct", &rain_pct) && c.Bind("clouds_pct", &clouds_pct) && c.Bind("fog_pos", &fog_pos) && c.Bind("wind_kmh", &wind_kmh) && c.Bind("storm_pct", &storm_pct);
    for (const auto& [name, to] : {std::pair{"rain_at", &rain_at}, std::pair{"clouds_at", &clouds_at}, std::pair{"fog_at", &fog_at}, std::pair{"wind_at", &wind_at}, std::pair{"storm_at", &storm_at},
                                   std::pair{"time_at", &time_at}, std::pair{"day_from", &day_from}, std::pair{"day_to", &day_to}})
        ok &= c.Bind(name, to);
    ok &= c.Bind("raining", &raining) && c.Bind("sun_up", &sun_up);
    ok &= c.Bind("traffic_densities", &traffic_densities) && c.Bind("traffic_fills", &traffic_fills) && c.Bind("traffic_cards", &traffic_cards) && c.Bind("traffic_list", &traffic_list);
    ok &= c.Bind("traffic_choosing", &traffic_choosing) && c.Bind("traffic_lanes", &traffic_lanes);
    ok &= c.Bind("stations", &stations) && c.Bind("time", &time) && c.Bind("car_letters", &car_letters) && c.Bind("track_letters", &track_letters) && c.Bind("folder_usable", &folder_usable) && c.Bind("headset", &v_headset) && c.Bind("base_files", &base_files);
    ok &= c.Bind("manager", &manager);
    for (const auto& [name, to] : {std::pair{"set_tab", &set_tab}, std::pair{"s_mirrors", &s_mirrors}, std::pair{"s_msaa", &s_msaa},
                                   std::pair{"s_reflections", &s_reflections}, std::pair{"transmission", &session.transmission}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"s_in_car", &player.in_car}, std::pair{"s_hud", &player.hud}, std::pair{"s_tutorial", &player.tutorial},
                                   std::pair{"s_taa", &player.taa}, std::pair{"s_sharpen", &player.sharpen}, std::pair{"s_grass", &player.grass},
                                   std::pair{"s_dynamic", &player.dynamic_resolution}, std::pair{"s_warp", &player.space_warp}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"s_least", &player.min_resolution}, std::pair{"s_wheel", &player.wheel_degrees},
                                   std::pair{"s_force", &player.steering_force}, std::pair{"s_lock", &player.wheel_lock}, std::pair{"s_tires", &player.tires},
                                   std::pair{"s_road", &player.road}, std::pair{"s_hits", &player.hits}})
        ok &= c.Bind(name, to);
    for (const char* name : {"go", "pick_car", "pick_skin", "pick_track", "pick_layout", "pick_weather", "pick_start", "pick_kind", "drive",
                             "cancel", "choose_folder", "use_folder", "look_again", "hs_pick", "hs_tab", "hs_which", "hs_send", "send_base",
                             "try_again", "back", "pick_mode", "pick_fill", "less", "more", "press_place", "pick_opponent", "to_grid",
                             "pick_traffic_fill", "pick_density", "press_traffic", "toggle_traffic", "to_traffic",
                             "sign_in", "skip_steam", "sign_out", "jobs", "job", "sign_in_back", "downloaded_only", "filters", "pick_brand", "clear_filters",
                             "csp", "extras_all", "hint_open", "hint_skip", "hint_retry", "add_mod", "pick_look", "pick_pace", "confirm", "drive_tip", "pack_now",
                             "pack_only", "pack_retry", "set_tab", "set", "transmission"})
        ok &= c.BindEventCallback(name, [this, name = std::string(name)](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
            if (!dragging) event(name, args);
        });
    model = c.GetModelHandle();
    return ok;
}

void LauncherView::State::event(const std::string& name, const Rml::VariantList& args) {
    if (name != "drive_tip" && name.rfind("hint_", 0) != 0 && name != "pack_now") drive_tip = false; // (a press elsewhere hides Drive's hint)
    const std::string arg = args.empty() ? std::string() : args[0].Get<Rml::String>();
    if (name == "cancel") {
        if (actions.cancel) actions.cancel();
        return;
    }
    if (name == "choose_folder") {
        if (actions.choose_folder) actions.choose_folder();
        return;
    }
    if (name == "look_again") {
        if (actions.look_again) actions.look_again();
        return;
    }
    using Kind = steam::Service::Kind;
    if (name == "sign_in") {
        if (screen != Screen::SignIn) sign_in_back = screen == Screen::Settings;
        skip_steam = false;
        if (actions.sign_in) actions.sign_in();
        if (screen != Screen::SignIn) set_screen(Screen::SignIn);
        return;
    }
    if (name == "filters") { // the Filters button, and its panel's Show and backdrop: open or close
        filters_open = !filters_open, dirty();
        return;
    }
    if (name == "pick_brand" || name == "clear_filters") {
        if (name == "clear_filters") kind = "all";
        brand = name == "pick_brand" ? arg : "all";
        list_cars();
        return;
    }
    if (name == "downloaded_only") {
        have = have == "here" ? "all" : "here", dirty();
        return;
    }
    if (name == "sign_in_back") { // the code given up, back to Settings
        if (actions.stop_signing_in) actions.stop_signing_in();
        set_screen(Screen::Settings);
        return;
    }
    if (name == "skip_steam") { // "Not on Steam?": the open-ac folder, filled from a PC
        skip_steam = true;
        if (actions.stop_signing_in) actions.stop_signing_in();
        set_screen(Screen::Folder);
        return;
    }
    if (name == "sign_out") {
        if (actions.sign_out) actions.sign_out();
        return;
    }
    if (name == "jobs") {
        jobs_open = arg == "open", confirm_open = false, dirty();
        return;
    }
    if (name == "job") { // job('cancel' | 'retry' | 'dismiss' | 'clear', key)
        const std::string key = args.size() > 1 ? std::string(args[1].Get<Rml::String>()) : std::string();
        const auto heavy_key = [](const std::string& k) { return k.rfind("pack/", 0) == 0 || k.rfind("mod/", 0) == 0; };
        const auto download = [&](const std::string& what, const std::string& k) { // Steam's or the configs'
            const bool csp = k.rfind("csp:", 0) == 0;
            if (what == "retry") {
                if (csp && actions.configs_try_again) actions.configs_try_again(k.substr(4));
                if (!csp && actions.try_download_again) {
                    const Kind kind = k.rfind("cars/", 0) == 0 ? Kind::Car : k.rfind("tracks/", 0) == 0 ? Kind::Track : Kind::BaseFiles;
                    actions.try_download_again(kind, k.substr(k.find('/') + 1));
                }
                return;
            }
            given_up.insert(k); // (cancel, or dismiss a failed one: gone, not done)
            if (csp && actions.configs_cancel) actions.configs_cancel(k.substr(4));
            if (!csp && actions.cancel_download) {
                const Kind kind = k.rfind("cars/", 0) == 0 ? Kind::Car : k.rfind("tracks/", 0) == 0 ? Kind::Track : Kind::BaseFiles;
                actions.cancel_download(kind, k.substr(k.find('/') + 1));
            }
        };
        if (arg == "clear") {
            if (actions.clear_jobs) actions.clear_jobs();
            ended.clear();
            for (const JobRow& r : job_rows)
                if (r.state == "failed" && !heavy_key(r.key)) download("dismiss", r.key);
        } else if (heavy_key(key)) {
            const auto& act = arg == "cancel" ? actions.cancel_job : arg == "retry" ? actions.retry_job : actions.dismiss_job;
            if (act) act(key);
        } else if (key.rfind("done:", 0) == 0) {
            std::erase_if(ended, [&](const JobRow& r) { return r.key == key; });
        } else {
            download(arg, key);
        }
        describe_jobs(), dirty();
        return;
    }
    if (name == "confirm") { // the pack's confirmation: opened, closed, or Pack
        if (arg == "pack") {
            if (!cf_can) return;
            if (actions.pack) actions.pack(session.track);
            confirm_open = false, jobs_open = true;
        } else {
            confirm_open = arg == "open", jobs_open = false;
        }
        describe_packing(), dirty();
        return;
    }
    if (name == "pack_retry") {
        if (actions.retry_job) actions.retry_job("pack/" + session.track);
        return;
    }
    if (name == "pack_only") {
        pack_only = !pack_only, list_tracks();
        return;
    }
    if (name == "csp") { // Settings: Check, Update, Download, Try again
        if (arg == "check" && actions.configs_check) actions.configs_check();
        if (arg == "update" && actions.configs_update) actions.configs_update();
        if (arg == "retry" && actions.configs_try_again) actions.configs_try_again("configs");
        return;
    }
    if (name == "extras_all") {
        if (actions.configs_all_extras) actions.configs_all_extras();
        return;
    }
    if (name == "hint_open") { // what it waits for: Jobs (a pack wanted: the hint's Pack now)
        if (drive_why != "pack" && jobs_any) jobs_open = true;
        drive_tip = false, dirty();
        return;
    }
    if (name == "drive_tip") { // grayed Drive pressed on a touchscreen, which does not hover: its hint shown (a PC's mouse
        // and the headset's pointer hover: the hint is shown while they are over Drive)
        if (headset || !by_touch) return;
        drive_tip = hint_on && !drive_tip, dirty();
        return;
    }
    if (name == "pack_now") { // the band's Pack, the hint's Pack now: queued at once
        if (actions.pack) actions.pack(session.track);
        drive_tip = false, dirty();
        return;
    }
    if (name == "hint_skip") { // Drive without what is optional
        skipped = session.car + "|" + session.track, describe();
        return;
    }
    if (name == "hint_retry") {
        for (const std::string& key : hint_failed) {
            if (key.rfind("csp:", 0) == 0) {
                if (actions.configs_try_again) actions.configs_try_again(key.substr(4));
            } else if (actions.try_download_again) {
                const Kind kind = key.rfind("cars/", 0) == 0 ? Kind::Car : key.rfind("tracks/", 0) == 0 ? Kind::Track : Kind::BaseFiles;
                actions.try_download_again(kind, key.substr(key.find('/') + 1));
            }
        }
        return;
    }
    if (name == "hs_tab" || name == "hs_which") {
        (name == "hs_tab" ? hs_tab : hs_which) = arg;
        if (name == "hs_tab") hs_which = "all";
        list_headset();
        return;
    }
    if (name == "hs_pick") {
        for (const HsCard& c : hs_items)
            if (c.key == arg && !c.action.empty()) picked.count(arg) ? void(picked.erase(arg)) : void(picked.insert(arg));
        describe_headset(), list_headset();
        return;
    }
    if (name == "hs_send") {
        if (!hs_can_send) return;
        for (const std::string& key : picked)
            if (actions.send) actions.send(key.rfind("cars/", 0) == 0 ? transfer::Kind::Car : transfer::Kind::Track, key.substr(key.find('/') + 1));
        picked.clear();
        return;
    }
    if (name == "send_base") {
        if (actions.send) actions.send(transfer::Kind::BaseFiles, "");
        return;
    }
    if (name == "try_again") {
        if (actions.try_again) actions.try_again();
        return;
    }
    if (name == "add_mod") {
        if (actions.add_mod) actions.add_mod();
        return;
    }
    if (name == "back") {
        set_screen(library.empty() ? first_screen() : session_screen);
        return;
    }
    if (name == "set_tab") {
        if (arg == "view" || arg == "picture" || (arg == "wheel" && headset) || arg == "general") set_tab = arg, dirty();
        return;
    }
    if (name == "set") {
        if (launcher::set_setting(player, arg, args.size() > 1 ? args[1].Get<Rml::String>() : Rml::String())) name_settings(), tell_settings();
        return;
    }
    if (name == "transmission") { // (two choices: either arrow steps to the other)
        session.transmission = session.transmission == "manual" ? "auto" : "manual";
        dirty();
        return;
    }
    notice.clear();
    if (name == "use_folder") {
        if (folder_usable && actions.use_folder) actions.use_folder(content);
        return;
    }
    if (name == "drive") {
        if (drive_mode == "finish") set_screen(Screen::GameFiles); // "Finish on your PC"
        else if (drive_mode == "drive" && !library.empty() && actions.drive) actions.drive();
        return;
    }
    if (name == "go") {
        for (const Screen s : {Screen::Car, Screen::Track, Screen::Mode, Screen::Folder, Screen::GameFiles, Screen::Headset, Screen::SignIn, Screen::Settings})
            if (arg == screen_name(s)) set_screen(s);
        return;
    }
    if (name == "pick_car") {
        pick_car(arg);
        if (const launcher::Car* c = library.car(arg); c && !c->here) download(Kind::Car, c->id); // (pressing one gets it)
    } else if (name == "pick_skin") session.skin = arg;
    else if (name == "pick_track") {
        if (arg != session.track) {
            session.track = arg;
            if (const launcher::Track* t = track()) session.layout = t->layouts.front().id;
        }
        if (const launcher::Track* t = track(); t && !t->here) download(Kind::Track, t->id);
    } else if (name == "pick_layout") session.layout = arg;
    else if (name == "pick_weather") session.weather = arg;
    else if (name == "pick_look") session.weather_look = arg == "vanilla" ? "vanilla" : "enhanced";
    else if (name == "pick_pace") session.time_speed = std::atoi(arg.c_str());
    else if (name == "pick_start") session.start = arg;
    else if (name == "pick_kind") kind = arg;
    else if (name == "pick_mode") session.mode = arg, choosing = -1, traffic_choosing = false, scroll_to_you = true;
    else if (name == "pick_traffic_fill") {
        if (arg == "chosen" && session.traffic_cars.empty()) session.traffic_cars = traffic_kinds(); // (from the defaults)
        session.traffic_fill = arg;
    } else if (name == "pick_density") session.traffic_density = arg;
    else if (name == "press_traffic" && session.traffic_fill == "chosen") traffic_choosing = true, traffic_query.clear(), list_traffic_cars();
    else if (name == "toggle_traffic") {
        auto& t = session.traffic_cars;
        if (const auto at = std::find(t.begin(), t.end(), arg); at != t.end()) t.erase(at);
        else t.push_back(arg);
        for (TrafficCar& c : traffic_list) // (marked where they are: the list does not move under the finger)
            if (c.id == arg) c.on = !c.on;
    } else if (name == "to_traffic") traffic_choosing = false;
    else if (name == "pick_fill") choose_fill(arg);
    else if (name == "less" || name == "more") step(arg, name == "more" ? 1 : -1), scroll_to_you |= arg != "laps" && arg != "strength";
    else if (name == "press_place") press_place(args.empty() ? 0 : size_t(std::max(args[0].Get<int>(), 0)));
    else if (name == "pick_opponent") choose_opponent(arg);
    else if (name == "to_grid") choosing = -1;
    describe();
}

void LauncherView::State::pick_car(const std::string& id) {
    if (id == session.car && !skins.empty()) return;
    if (id != session.car) session.skin.clear();
    session.car = id;
    skins.clear();
    for (const launcher::Skin& k : launcher::car_skins(library.car_folder(id))) skins.push_back({k.id, k.name, k.picture, k.badge});
    if (std::none_of(skins.begin(), skins.end(), [&](const Choice& k) { return k.id == session.skin; }))
        session.skin = skins.empty() ? "" : skins.front().id;
}

void LauncherView::State::describe() {
    car_id = session.car, skin_id = session.skin, track_id = session.track, layout_id = session.layout;
    weather_id = session.weather, start_id = session.start, time = session.time;
    car_name.clear(), car_bhp.clear(), car_line.clear(), car_picture.clear(), skin_name.clear();
    if (const launcher::Car* c = library.car(session.car)) {
        car_name = c->name, car_bhp = c->bhp > 0 ? std::to_string(c->bhp) : "";
        car_line = joined(c->weight > 0 ? std::to_string(c->weight) + " kg" : "", c->kind, " \xC2\xB7 ");
        car_picture = c->picture;
    }
    for (const Choice& k : skins)
        if (k.id == session.skin) skin_name = k.name, car_picture = k.note;
    track_name.clear(), track_km.clear(), track_line.clear(), track_picture.clear(), track_outline.clear(), layouts.clear();
    std::string track_sub;
    if (const launcher::Track* t = track()) {
        track_name = t->name, track_line = t->country;
        if (t->layouts.size() > 1)
            for (const launcher::Layout& l : t->layouts) layouts.push_back({l.id, l.name, "", ""});
        if (const launcher::Layout* l = layout()) {
            if (l->length > 0) track_km = kilometres(l->length);
            track_line = joined(track_line, l->boxes > 0 ? count_of(l->boxes, "pit box", "pit boxes") : "", " \xC2\xB7 ");
            track_picture = l->picture, track_outline = l->outline;
            track_sub = joined(l->name, track_km.empty() ? "" : track_km + " km", ", ");
        }
    }
    std::string weather;
    for (const Choice& w : weathers)
        if (w.id == session.weather) weather = w.name;
    clock = launcher::clock(session.time), car_letters = int(car_name.size()), track_letters = int(track_name.size());
    const std::string sky = launcher::weather_line(session, weather);
    describe_weather();
    if (session.mode == "race" || session.mode == "freeroam") read_map(); // (how many places there are; the lanes)
    line_up();
    const std::string race = count_of(session.laps, "lap", "laps") + ", " + count_of(int(grid.size()), "car", "cars");
    const bool roam = session.mode == "freeroam";
    const std::string& dense = session.traffic_density;
    const std::string traffic = dense != "off" && traffic_lanes ? std::string(1, char(std::toupper(dense[0]))) + dense.substr(1) + " traffic" : "No traffic";
    const std::string mode_name = roam ? "Free roam" : grid.empty() ? "Hot lap" : "Race";
    session_line = car_name + " \xC2\xB7 " + (roam ? "Free roam, " + traffic : grid.empty() ? "Hot lap" : "Race, " + race) + " \xC2\xB7 " + sky;
    using Kind = steam::Service::Kind;
    const launcher::Car* the_car = library.car(session.car);
    const launcher::Track* the_track = track();
    const bool car_here = !the_car || the_car->here, track_here = !the_track || the_track->here;
    car_status = the_car ? status_line(Kind::Car, the_car->id, car_here, the_car->bytes) : "";
    track_status = the_track ? status_line(Kind::Track, the_track->id, track_here, the_track->bytes) : "";
    const auto station_sub = [&](Kind kind, const std::string& id, bool here, const std::string& otherwise) -> std::string {
        if (here) return otherwise;
        const auto [state, share] = state_of(kind, id, here);
        return state == "going" ? "Downloading " + share : state == "waiting" ? "Waiting" : state == "failed" ? "Could not download" : "Not downloaded";
    };
    stations = {{"car", "Car", the_car ? car_name : "Choose one", the_car ? station_sub(Kind::Car, the_car->id, car_here, skin_name) : ""},
                {"track", "Track", the_track ? track_name : "Choose one", the_track ? station_sub(Kind::Track, the_track->id, track_here, track_sub) : ""},
                {"mode", "Mode", mode_name, roam ? traffic + ", " + sky : grid.empty() ? sky : race}};
    // Drive: grayed until the game's files (from Steam once signed in; else Finish on your PC) and the chosen car and
    // track are here. Pressing a card downloads it; the card and the station say how far it is.
    drive_mode = !base_files ? (signed_in() ? "wait" : "finish") : !the_car || !the_track || !car_here || !track_here ? "wait" : "drive";
    // The chosen track's extras asked for (its config may name none: then nothing comes).
    if (csp_on && the_track && lower(the_track->id) != asked_track) {
        asked_track = lower(the_track->id);
        if (actions.configs_track) actions.configs_track(the_track->id);
    }
    // What Drive waits for, and its hint: the game's files, the car and the track (needed), CSP's first set and the
    // track's extras (optional: Drive may go without them).
    struct Wait {
        std::string key, name;
        std::uint64_t bytes = 0, done = 0;
        bool needed = false, failed = false, queued = true;
    };
    std::vector<Wait> waits;
    using DState = steam::Service::Download::State;
    const auto steam_wait = [&](Kind kind, const std::string& id, const std::string& name) {
        Wait w;
        w.key = std::string(kind == Kind::Car ? "cars/" : kind == Kind::Track ? "tracks/" : "base/") + id, w.name = name, w.needed = true;
        if (const steam::Service::Download* d = queued(kind, id)) w.bytes = d->bytes, w.done = d->done, w.failed = d->state == DState::Failed;
        else w.queued = false;
        waits.push_back(w);
    };
    if (!base_files && signed_in()) steam_wait(Kind::BaseFiles, "", "the game's files");
    if (the_car && !car_here) steam_wait(Kind::Car, the_car->id, car_name);
    if (the_track && !track_here) steam_wait(Kind::Track, the_track->id, track_name);
    if (csp_on) {
        using JState = configs::Service::Job::State;
        const auto csp_wait = [&](const std::string& key, const std::string& name) {
            for (const configs::Service::Job& j : csp.queue)
                if (j.key == key) waits.push_back({"csp:" + key, name, j.bytes, j.done, false, j.state == JState::Failed, true});
        };
        if (csp.commit.empty()) csp_wait("configs", "CSP configs");
        if (the_track) csp_wait("tracks/" + the_track->id, track_name + "'s extras");
    }
    const bool skip = skipped == session.car + "|" + session.track;
    if (skip) std::erase_if(waits, [](const Wait& w) { return !w.needed; });
    std::vector<Wait> going, failed;
    for (const Wait& w : waits) (w.failed ? failed : going).push_back(w);
    const bool needed_going = std::any_of(going.begin(), going.end(), [](const Wait& w) { return w.needed; });
    const bool needed_failed = std::any_of(failed.begin(), failed.end(), [](const Wait& w) { return w.needed; });
    if (drive_mode == "drive" && !going.empty()) drive_mode = "wait"; // (optional ones going)
    // A track that wants its pack is packed first; while a heavy job (a mod installed, a track packed) waits or goes,
    // Drive waits for it. Either way Drive is grayed, its hint saying why (below).
    drive_why.clear(), tip_kind.clear(), tip_job.clear(), tip_pct.clear(), tip_more.clear(), tip_share = "0%";
    describe_packing();
    if (drive_mode == "drive" && packs_on && (tp_state == "wants" || tp_state == "failed")) drive_why = "pack";
    if (drive_mode == "drive") {
        const launcher::Job* busy = nullptr;
        int open = 0;
        for (const launcher::Job& j : heavy) {
            if (j.state == launcher::Job::State::Going || (!busy && j.state == launcher::Job::State::Waiting)) busy = &j;
            open += j.state == launcher::Job::State::Going || j.state == launcher::Job::State::Waiting;
        }
        if (busy) {
            std::string name = busy->kind == launcher::Job::Kind::Pack ? busy->id : busy->name;
            if (busy->kind == launcher::Job::Kind::Pack)
                if (const launcher::Track* t = installed.track(busy->id); t && !t->name.empty()) name = t->name;
            drive_why = "jobs", tip_kind = "jobs", tip_title = "Waiting for Jobs";
            tip_job = std::string(busy->kind == launcher::Job::Kind::Pack ? "Packing " : "Installing ") + name;
            if (busy->state == launcher::Job::State::Going) tip_pct = percent(busy->share), tip_share = tip_pct;
            if (open > 1) tip_more = "+" + std::to_string(open - 1) + " more";
        }
    }
    if (!drive_why.empty()) drive_mode = "wait";
    hint_pack = false;
    hint_on = false, hint_bar = false, hint_skip = false, hint_caution = false, hint_retry = false;
    hint_head.clear(), hint_names.clear(), hint_amount.clear(), hint_share = "0%", hint_failed.clear();
    for (const Wait& w : failed) hint_failed.push_back(w.key);
    if (drive_mode != "finish" && (!going.empty() || !failed.empty())) {
        hint_on = true;
        if (!going.empty() && !needed_failed) {
            std::uint64_t bytes = 0, done = 0;
            for (const Wait& w : going) bytes += w.bytes, done += w.done, hint_names = joined(hint_names, w.name, " \xC2\xB7 ");
            const bool one = going.size() == 1;
            hint_head = one ? (going[0].queued ? "Waiting for " + going[0].name : going[0].name + " isn't downloaded")
                            : "Waiting for " + std::to_string(going.size()) + " downloads";
            if (one) hint_names.clear();
            hint_bar = bytes > 0, hint_share = percent(bytes > 0 ? double(done) / double(bytes) : 0);
            hint_amount = bytes > 0 ? size_small(done) + " of " + size_small(bytes) : "";
            hint_skip = !needed_going;
        } else { // what failed: needed ones keep Drive off, optional ones leave it on
            hint_caution = true, hint_retry = true;
            hint_head = failed.size() == 1 ? failed[0].name + " didn't download" : std::to_string(failed.size()) + " downloads failed";
            if (failed.size() > 1)
                for (const Wait& w : failed) hint_names = joined(hint_names, w.name, " \xC2\xB7 ");
        }
        if (!hint_head.empty()) hint_head[0] = char(std::toupper(static_cast<unsigned char>(hint_head[0])));
    }
    // (a download's hint first, in its own words; else the job's or the pack's)
    if (hint_on) tip_kind.clear();
    else if (drive_why == "jobs") hint_on = true;
    else if (drive_why == "pack")
        hint_on = true, hint_pack = true, tip_kind = "pack", tip_title = "Pack it first", tip_why = "This track needs to be packed to perform correctly on this headset.";
    if (!hint_on) drive_tip = false;
    // The places the track has (all of them until they are read).
    starts.clear();
    const Choice all[] = {{"hotlap", "Hot lap start", "A run-up to the line", ""}, {"pits", "Pit box", "An out lap first", ""}, {"grid", "Grid", "Standing, first place", ""}};
    for (const Choice& s : all)
        if (ground.places.empty() || std::any_of(ground.places.begin(), ground.places.end(), [&](const ac::TrackPlace& p) { return p.name == launcher::start_place(s.id); }))
            starts.push_back(s);
    if (screen == Screen::Mode) read_map();
    dirty();
}

void LauncherView::State::describe_weather() {
    weather_look = session.weather_look;
    raining = session.rain > 0;
    rain_pct = rain_shown = int(std::lround(session.rain / Session::kMostRain * 100));
    rain_at = float(rain_pct) / 100, rain_fig = std::to_string(rain_pct);
    // The clouds overcast while it rains (held at 100, their own value kept for when it stops).
    clouds_pct = clouds_shown = int(std::lround(session.clouds * 100));
    clouds_at = light::cover_with_rain(session.clouds, session.rain), clouds_fig = std::to_string(int(std::lround(clouds_at * 100)));
    fog_at = launcher::fog_ruler(session.fog_km) / 100, fog_pos = fog_shown = int(std::lround(fog_at * 100));
    fog_fig = launcher::kilometres_shown(session.fog_km);
    // The storm (while it rains: held at its value, dimmed, while dry).
    storm_pct = storm_shown = int(std::lround(session.storm * 100));
    storm_at = float(storm_pct) / 100, storm_fig = std::to_string(storm_pct);
    // The wind near the ground, in whole km/h.
    wind_kmh = wind_shown = int(std::lround(session.wind));
    wind_at = std::clamp(session.wind / Session::kMostWind, 0.0f, 1.0f), wind_fig = std::to_string(wind_kmh);
    // The day's strip: the sun up from its rising to its setting (the drive's own sun: on the game's paths it rises and
    // sets at the same hours whatever the track's).
    time_at = float(session.time) / (24 * 60);
    char hm[16];
    std::snprintf(hm, sizeof hm, "%02d:%02d", session.time / 60, session.time % 60);
    time_fig = hm;
    const light::Daylight d = light::daylight();
    day_from = d.rise / 24, day_to = d.set / 24;
    const float h = float(session.time) / 60;
    sun_up = d.rise <= d.set ? h >= d.rise && h < d.set : h >= d.rise || h < d.set;
    pace = std::to_string(session.time_speed);
    if (paces.empty())
        for (const int p : Session::kTimeSpeeds) paces.push_back({std::to_string(p), launcher::pace_shown(p), "", ""});
}

void LauncherView::State::line_up() {
    mode = session.mode, fill = session.fill;
    grid.clear(), places.clear(), steppers.clear(), traffic_cards.clear();
    if (mode == "freeroam") {
        traffic_fill = session.traffic_fill, traffic_density = session.traffic_density;
        const bool known = ground_for == session.track + "/" + session.layout && !ground_coming.valid();
        traffic_lanes = !known || ground.lanes, lanes_line = known ? ground.lanes_line : ""; // (until it is known: lanes)
        for (const std::string& id : traffic_kinds())
            if (const launcher::Car* c = library.car(id))
                traffic_cards.push_back({c->id, c->name, joined(c->kind, c->bhp > 0 ? std::to_string(c->bhp) + " bhp" : "", " \xC2\xB7 "), c->picture, true});
        return;
    }
    if (mode != "race") return;
    const Session s = fitted();
    const int most = grid_places();
    grid = launcher::race_grid(s, installed, [&](const std::string& car) -> std::vector<std::string> {
        const auto [it, fresh] = skins_of.try_emplace(car);
        if (fresh) it->second = launcher::skin_ids(installed.car_folder(car));
        return it->second;
    });
    for (size_t i = 0; i < grid.size(); ++i) {
        const launcher::GridCar& g = grid[i];
        const launcher::Car* c = library.car(g.car);
        const std::string name = c ? c->name : g.car;
        places.push_back({std::to_string(i + 1), g.player ? "You, " + name : name,
                          g.skin.empty() ? "" : library.car_folder(g.car) + "/skins/" + g.skin + "/livery.png", g.player, i % 2 == 1});
    }
    grid_count = std::to_string(grid.size()), grid_line = "of " + std::to_string(most);
    steppers = {{"laps", "Laps", std::to_string(s.laps), s.laps <= 1, s.laps >= Session::kMostLaps},
                {"opponents", "Opponents", std::to_string(s.opponents), s.opponents <= std::min(1, most - 1), s.opponents >= most - 1},
                {"place", "You start", std::to_string(s.place), s.place <= 1, s.place > s.opponents},
                {"strength", "Strength", std::to_string(s.strength) + "%", s.strength <= Session::kWeakest, s.strength >= Session::kStrongest}};
    if (choosing >= s.opponents) choosing = -1;
    if (choosing < 0) return;
    size_t at = size_t(choosing) + (choosing + 1 >= s.place); // (the player's place passed over)
    choosing_title = "Place " + std::to_string(at + 1), chosen_id = grid[at].car;
}

void LauncherView::State::step(const std::string& what, int by) {
    const Session s = fitted();
    if (what == "laps") {
        const int n = s.laps + by; // by fives from 20 on
        session.laps = std::clamp(by > 0 && s.laps >= 20 ? s.laps / 5 * 5 + 5 : by < 0 && s.laps > 20 ? (s.laps - 1) / 5 * 5 : n, 1, Session::kMostLaps);
        return;
    }
    if (what == "strength") {
        session.strength = std::clamp(s.strength + by, Session::kWeakest, Session::kStrongest);
        return;
    }
    session.opponents = s.opponents, session.place = s.place;
    if (what == "opponents") session.opponents += by, session.place += s.place > s.opponents ? by : 0; // (the last stays last)
    if (what == "place") session.place += by;
    launcher::fit_grid(session, grid_places());
}

void LauncherView::State::press_place(size_t at) {
    const Session s = fitted();
    if (at >= grid.size() || grid[at].player) return;
    if (session.fill != "chosen") session.opponents = s.opponents, session.place = int(at) + 1;
    else choosing = int(at) - (int(at) + 1 > s.place), grid_query.clear(), list_grid_cars(), scroll_to_opponent = true;
}

void LauncherView::State::choose_fill(const std::string& to) {
    if (to == "chosen" && session.chosen.empty()) // from the grid as it stands
        for (const launcher::GridCar& g : grid)
            if (!g.player) session.chosen.push_back(g.car);
    session.fill = to;
}

void LauncherView::State::choose_opponent(const std::string& car) {
    if (choosing < 0) return;
    while (session.chosen.size() <= size_t(choosing)) session.chosen.push_back(session.car);
    session.chosen[size_t(choosing)] = car, choosing = -1;
}

void LauncherView::State::list_grid_cars() {
    grid_cars_for = grid_query, grid_cars.clear();
    for (const launcher::Car& c : installed.cars)
        if (matches(c.name + " " + c.brand + " " + c.group, grid_query))
            grid_cars.push_back({c.id, c.name, joined(c.kind, c.bhp > 0 ? std::to_string(c.bhp) + " bhp" : "", " \xC2\xB7 "), c.picture});
    dirty();
}

std::vector<std::string> LauncherView::State::traffic_kinds() const {
    if (session.traffic_fill == "chosen") return session.traffic_cars;
    return traffic::default_cars([&](const std::string& id) { return library.car(id) != nullptr; });
}

void LauncherView::State::list_traffic_cars() {
    traffic_list_for = traffic_query, traffic_list.clear();
    for (const launcher::Car& c : library.cars)
        if (matches(c.name + " " + c.brand + " " + c.group, traffic_query))
            traffic_list.push_back({c.id, c.name, joined(c.kind, c.bhp > 0 ? std::to_string(c.bhp) + " bhp" : "", " \xC2\xB7 "), c.picture,
                                    std::find(session.traffic_cars.begin(), session.traffic_cars.end(), c.id) != session.traffic_cars.end()});
    std::stable_partition(traffic_list.begin(), traffic_list.end(), [](const TrafficCar& c) { return c.on; }); // the chosen first
    dirty();
}

void LauncherView::State::read_map() {
    const std::string key = session.track + "/" + session.layout;
    if (key != ground_for && !ground_coming.valid()) {
        ground_for = key, ground = {};
        ground_coming = std::async(std::launch::async, read_ground, library.track_folder(session.track), session.layout);
    }
    std::optional<std::array<float, 2>> car;
    for (const ac::TrackPlace& p : ground.places)
        if (!car && p.name == launcher::start_place(session.start)) car = {p.position()[0], p.position()[2]};
    if (document)
        if (auto* map = dynamic_cast<StartMapElement*>(document->GetElementById("start-map"))) map->set(ground.map, car);
}

void LauncherView::State::list_cars() {
    cars_for = {car_query, kind, brand, have};
    cars.clear();
    for (const launcher::Car& c : library.cars) {
        if (kind != "all" && c.kind != kind) continue;
        if (brand != "all" && c.brand != brand) continue;
        if (have == "here" && !c.here) continue;
        if (!matches(c.name + " " + c.brand, car_query)) continue;
        const auto [state, share] = state_of(steam::Service::Kind::Car, c.id, c.here);
        std::string meta = joined(c.kind, c.bhp > 0 ? std::to_string(c.bhp) + " bhp" : "", " \xC2\xB7 ");
        if (state == "get" && c.bytes > 0) meta = joined(c.bhp > 0 ? std::to_string(c.bhp) + " bhp" : "", size_of(c.bytes), " \xC2\xB7 ");
        if (state == "going") meta = "Downloading \xC2\xB7 " + share;
        if (state == "waiting") meta = "Waiting" + (c.bytes > 0 ? " \xC2\xB7 " + size_of(c.bytes) : "");
        if (state == "failed") meta = "Could not download";
        cars.push_back({c.id, c.name, meta, c.picture, "", state, share});
    }
    filter_count = (kind != "all") + (brand != "all");
    filter_show = "Show " + count_of(int(cars.size()), "car", "cars");
    dirty();
}

void LauncherView::State::list_tracks() {
    tracks_for = {track_query, country, have};
    tracks.clear();
    for (const launcher::Track& t : library.tracks) {
        if (country != "all" && t.country != country) continue;
        if (have == "here" && !t.here) continue;
        std::string words = t.name + " " + t.country + " " + t.id;
        for (const launcher::Layout& l : t.layouts) words += " " + l.name;
        if (!matches(words, track_query)) continue;
        const launcher::Layout& l = t.layouts.front();
        const auto [state, share] = state_of(steam::Service::Kind::Track, t.id, t.here);
        std::string meta = t.layouts.size() > 1 ? count_of(int(t.layouts.size()), "layout", "layouts") : l.length > 0 ? kilometres(l.length) + " km" : "";
        if (state == "get" && t.bytes > 0) meta = joined(meta, size_of(t.bytes), " \xC2\xB7 ");
        if (state == "going") meta = "Downloading \xC2\xB7 " + share;
        if (state == "waiting") meta = "Waiting" + (t.bytes > 0 ? " \xC2\xB7 " + size_of(t.bytes) : "");
        if (state == "failed") meta = "Could not download";
        // Packing (the headset's): the tracks that want it marked, the one packing with its bar, packed ones said.
        std::string pack, pack_share = "0%";
        if (packs_on && t.here) {
            const auto p = packing.tracks.find(t.id);
            const launcher::Job* job = pack_job(t.id);
            if (job && (job->state == launcher::Job::State::Going || job->state == launcher::Job::State::Waiting))
                pack = "going", pack_share = percent(job->share);
            else if (p != packing.tracks.end() && p->second.state == stream::TrackPacking::State::Wants) pack = "wants";
            else if (p != packing.tracks.end() && p->second.state == stream::TrackPacking::State::Packed) meta = joined(meta, "packed", " \xC2\xB7 ");
        }
        if (pack_only && pack.empty()) continue;
        tracks.push_back({t.id, t.name, meta, l.picture, l.outline, state, share, pack, pack_share});
    }
    dirty();
}

std::string LauncherView::State::item_name(transfer::Kind kind, const std::string& id) const {
    if (kind == transfer::Kind::BaseFiles) return "Base files";
    if (kind == transfer::Kind::Car)
        if (const launcher::Car* c = library.car(id)) return c->name;
    if (kind == transfer::Kind::Track)
        if (const launcher::Track* t = library.track(id)) return t->name;
    return id;
}

void LauncherView::State::describe_headset() {
    using namespace transfer;
    const Snapshot& h = hs;
    const bool read = h.plug == Plug::Connected && h.read;
    hs_plug = h.plug == Plug::None ? "none" : h.plug == Plug::AccessOff ? "access" : h.plug == Plug::Unreachable ? "unreachable" : read ? "connected" : "reading";
    hs_name = h.plug == Plug::None ? "Headset" : h.name;
    hs_pc_cars = int(library.cars.size()), hs_pc_tracks = int(library.tracks.size());

    // The queue: the first item going, unless a failure stopped it.
    const Queued* first = h.queue.empty() ? nullptr : &h.queue.front();
    const bool going = first && read && (h.failure == Failure::None || h.failure == Failure::NoApp);
    const double share = going && first->bytes > 0 ? double(h.done) / double(first->bytes) : 0;
    const std::string left = going && h.seconds_left >= 0 ? " \xC2\xB7 " + time_left(h.seconds_left) : "";

    // The header's item.
    std::uint64_t on_cars = 0, on_tracks = 0;
    for (const std::string& id : h.contents.cars)
        if (const auto n = h.sizes.find(key_of(Kind::Car, id)); n != h.sizes.end()) on_cars += n->second;
    for (const std::string& id : h.contents.tracks)
        if (const auto n = h.sizes.find(key_of(Kind::Track, id)); n != h.sizes.end()) on_tracks += n->second;
    const Figures f = room_figures(h.room, on_cars, on_tracks, h.arriving);
    hs_sending = going, hs_send_share = percent(share), hs_tone = "quiet";
    if (h.plug == Plug::None) hs_state.clear();
    else if (h.plug == Plug::AccessOff) hs_state = "file access off", hs_tone = "caution";
    else if (h.plug == Plug::Unreachable) hs_state = "held by another program", hs_tone = "caution";
    else if (!read) hs_state = "reading";
    else if (going) hs_state = "sending " + percent(share), hs_tone = "accent";
    else if (!h.contents.base_files) hs_state = "needs base files", hs_tone = "caution";
    else hs_state = gb(f.free) + " GB free";

    // The room on it.
    const double capacity = double(std::max<std::uint64_t>(h.room.capacity, 1));
    const auto width = [&](std::uint64_t n) { return std::to_string(100.0 * double(n) / capacity) + "%"; };
    hs_free = gb(f.free), hs_room_line = "on " + h.name + " \xC2\xB7 " + gb(h.room.capacity, 0) + " GB in all";
    hs_w_cars = width(f.cars), hs_w_tracks = width(f.tracks), hs_w_other = width(f.other), hs_w_arriving = width(f.arriving);
    hs_gb_cars = gb(f.cars), hs_gb_tracks = gb(f.tracks), hs_gb_other = gb(f.other), hs_gb_arriving = f.arriving > 0 ? gb(f.arriving) : "";
    hs_counting = h.counting;

    // The base files.
    const auto base_size = h.sizes.find(kBaseFolder);
    const std::string base_mb = base_size == h.sizes.end() ? "" : std::to_string((base_size->second + 500'000) / 1'000'000) + " MB";
    const auto base_queued = std::find_if(h.queue.begin(), h.queue.end(), [](const Queued& q) { return q.kind == Kind::BaseFiles; });
    hs_base_line.clear(), hs_base_progress.clear();
    if (!h.contents.app) {
        hs_base = "no-app", hs_base_line = "Open open-ac on the headset once. Then it can take Assetto Corsa's base files from here.";
    } else if (h.contents.base_files) {
        hs_base = "ready";
    } else if (base_queued != h.queue.end()) {
        const bool now = going && base_queued == h.queue.begin();
        hs_base = "sending", hs_base_share = percent(now ? share : 0), hs_base_pct = percent(now ? share : 0);
        hs_base_progress = now ? std::to_string((h.done + 500'000) / 1'000'000) + " of " + base_mb + left
                               : "After " + item_name(first->kind, first->id);
    } else if (!base_here) {
        hs_base = "no-install", hs_base_line = "It needs Assetto Corsa's base files, and open-ac on this PC doesn't know where the game is.";
    } else {
        hs_base = "missing", hs_base_line = "It needs Assetto Corsa's base files from your install" + (base_mb.empty() ? "" : ": " + base_mb) + ", once.";
    }

    // The footer: what is chosen, and what is going.
    std::uint64_t chosen = 0;
    for (const std::string& key : picked)
        if (const auto n = h.sizes.find(key); n != h.sizes.end()) chosen += n->second;
    const int n = int(picked.size());
    hs_too_much = n > 0 && chosen + kLeaveFree > f.free;
    hs_can_send = n > 0 && !hs_too_much;
    hs_picked_title = std::to_string(n) + " chosen";
    hs_picked_line = n == 0       ? "Choose what goes to the headset"
                     : hs_too_much ? gb(chosen) + " GB \xC2\xB7 " + gb(chosen + kLeaveFree - std::min(chosen + kLeaveFree, f.free)) + " GB more than fits"
                                   : gb(chosen) + " GB \xC2\xB7 leaves " + gb(f.free - chosen) + " GB free";
    hs_send_label = n == 0 ? "Send" : "Send " + std::to_string(n) + " \xC2\xB7 " + gb(chosen) + " GB";
    hs_going_act.clear(), hs_going.clear(), hs_going_title.clear(), hs_going_name.clear(), hs_going_pct.clear(), hs_going_line.clear();
    int behind_n = 0;
    std::uint64_t behind = 0;
    for (const Queued& q : h.queue)
        if (q.kind != Kind::BaseFiles) ++behind_n, behind += q.bytes;
    const std::string more = h.queue.size() > 1 ? " \xC2\xB7 " + std::to_string(h.queue.size() - 1) + " more" : "";
    if (h.failure == Failure::NoRoom) {
        hs_going = "failed", hs_going_title = "Not enough room";
        hs_going_line = gb(h.short_by) + " GB short", hs_going_act = "Choose fewer";
    } else if (h.failure == Failure::Failed) {
        hs_going = "failed", hs_going_title = item_name(first ? first->kind : Kind::Car, h.failed) + " did not arrive";
        hs_going_line = "The headset refused a file.", hs_going_act = "Try again";
    } else if (h.failure == Failure::CableOut || (first && !read)) {
        hs_going = "waiting", hs_going_title = "The cable came out";
        hs_going_line = std::to_string(h.arrived) + "/" + std::to_string(h.batch) + " arrived \xC2\xB7 the rest go when it's back";
    } else if (going && first->kind == Kind::BaseFiles && behind_n > 0) {
        hs_going = "waiting", hs_going_title = "Waiting on base files";
        hs_going_line = count_of(behind_n, "item", "items") + " \xC2\xB7 " + gb(behind) + " GB";
    } else if (going && first->kind != Kind::BaseFiles) {
        hs_going = "sending", hs_going_title = "Transferring", hs_going_name = item_name(first->kind, first->id);
        hs_going_pct = percent(share), hs_going_share = percent(share);
        hs_going_line = gb(h.done) + " of " + gb(first->bytes) + " GB" + left + more;
    }
    hs_cable_line = h.failure == Failure::CableOut
                        ? std::to_string(h.arrived) + "/" + std::to_string(h.batch) + " arrived. The others go when it's back; a half-sent one never shows on the headset."
                        : "";
}

void LauncherView::State::list_headset() {
    using namespace transfer;
    hs_items_for = {hs_tab, hs_which, hs_query};
    const bool cars_tab = hs_tab != "tracks";
    const Kind kind = cars_tab ? Kind::Car : Kind::Track;
    const bool read = hs.plug == Plug::Connected && hs.read;
    struct Row {
        std::string id, name, meta, picture, outline;
        bool here = true, there = false;
    };
    std::vector<Row> rows;
    if (cars_tab)
        for (const launcher::Car& c : library.cars) rows.push_back({c.id, c.name, c.kind, c.picture, ""});
    else
        for (const launcher::Track& t : library.tracks) {
            const launcher::Layout& l = t.layouts.front();
            rows.push_back({t.id, t.name, t.layouts.size() > 1 ? count_of(int(t.layouts.size()), "layout", "layouts") : l.length > 0 ? kilometres(l.length) + " km" : "",
                            l.picture, l.outline});
        }
    if (read)
        for (const std::string& id : cars_tab ? hs.contents.cars : hs.contents.tracks) {
            const auto row = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.id == id; });
            if (row != rows.end()) row->there = true;
            else rows.push_back({id, id, "", "", "", false, true});
        }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return lower(a.name) < lower(b.name); });
    hs_n_all = int(rows.size()), hs_n_on = hs_n_pc = hs_n_risk = 0;
    for (const Row& r : rows) (r.here && r.there ? hs_n_on : r.here ? hs_n_pc : hs_n_risk)++;
    hs_items.clear();
    for (const Row& r : rows) {
        const std::string which = r.here && r.there ? "on" : r.here ? "pc" : "risk";
        if (hs_which != "all" && hs_which != which) continue;
        if (!matches(r.name + " " + r.id, hs_query)) continue;
        HsCard c;
        c.key = key_of(kind, r.id), c.name = r.name, c.picture = cars_tab ? r.picture : r.outline;
        char n[16];
        std::snprintf(n, sizeof n, "%02d", int(hs_items.size()) + 1);
        c.n = n;
        const auto size = hs.sizes.find(c.key);
        c.meta = joined(r.meta, size != hs.sizes.end() ? gb(size->second) + " GB" : hs.counting && !r.here ? "counting" : "", " \xC2\xB7 ");
        const auto q = std::find_if(hs.queue.begin(), hs.queue.end(), [&](const Queued& q) { return q.kind == kind && q.id == r.id; });
        if (q != hs.queue.end()) {
            const bool now = q == hs.queue.begin() && read && (hs.failure == Failure::None || hs.failure == Failure::NoApp);
            c.status = now ? "sending" : "queued";
            c.status_text = now && q->bytes > 0 ? "Sending " + percent(double(hs.done) / double(q->bytes)) : "Waiting";
        } else {
            c.status = which, c.status_text = which == "on" ? "On headset" : which == "pc" ? "Only here" : "Only on headset";
            if (which == "pc" && read) c.chosen = picked.count(c.key) > 0, c.action = c.chosen ? "Chosen" : "Choose";
        }
        hs_items.push_back(std::move(c));
    }
    dirty();
}

void LauncherView::State::look_at_folder() {
    folder_for = folder;
    content = launcher::content_folder(folder);
    int n_cars = 0, n_tracks = 0;
    if (!library.empty() && content == library.content) n_cars = int(library.cars.size()), n_tracks = int(library.tracks.size());
    else launcher::count_content(content, n_cars, n_tracks);
    folder_usable = n_cars > 0 && n_tracks > 0;
    folder_found = folder_usable     ? "Found here: " + count_of(n_cars, "car", "cars") + ", " + count_of(n_tracks, "track", "tracks")
                   : folder.empty() ? ""
                                    : "No cars and tracks here";
    dirty();
}

std::string LauncherView::State::status_line(steam::Service::Kind kind, const std::string& id, bool here, std::uint64_t bytes) const {
    if (here || !steam_on) return "";
    const steam::Service::Download* d = queued(kind, id);
    const auto [state, share] = state_of(kind, id, here);
    if (state == "going") return "Downloading " + share + " \xC2\xB7 " + size_of(d->done) + " of " + size_of(d->bytes);
    if (state == "waiting") return "Waiting to download" + (bytes > 0 ? " \xC2\xB7 " + size_of(bytes) : "");
    if (state == "failed") return "Could not download: " + d->why;
    return "Not on this headset yet" + (bytes > 0 ? " \xC2\xB7 " + size_of(bytes) : "");
}

void LauncherView::State::download(steam::Service::Kind kind, const std::string& id) {
    const steam::Service::Download* d = queued(kind, id);
    if (d && d->state == steam::Service::Download::State::Failed) {
        if (actions.try_download_again) actions.try_download_again(kind, id);
    } else if (!d && actions.download) {
        actions.download(kind, id);
    }
}

LauncherView::Screen LauncherView::State::first_screen() const {
    using Account = steam::Service::Account;
    if (manager) return library.empty() ? Screen::Folder : Screen::Headset;
    const bool steam_account = signed_in() || (steam_on && steam.account == Account::Connecting);
    if (steam_on && session.folder.empty()) return !skip_steam && !steam_account ? Screen::SignIn : Screen::Folder;
    if (!library.empty()) return base_files || signed_in() ? Screen::Car : Screen::GameFiles;
    if (steam_on && st_reading && !session.folder.empty()) return Screen::Car; // (its stage says it is reading)
    if (headset && !session.folder.empty()) return Screen::Empty;
    if (steam_on && !skip_steam && !steam_account) return Screen::SignIn;
    return Screen::Folder;
}

void LauncherView::State::take_library(bool fresh) {
    library = catalog_shown() ? launcher::with_catalog(installed, catalog, steam.owned) : installed;
    if (!(catalog_on = catalog_shown())) have = "all";
    catalog_for = (catalog_shown() ? catalog.content : "") + "/" + std::to_string(installed.cars.size()) + "/" +
                  std::to_string(installed.tracks.size()) + "/" + std::to_string(catalog.cars.size()) + "/" + std::to_string(catalog.tracks.size());
    if (!library.car(session.car)) skins.clear();
    // A car and a track not chosen yet are chosen from what is downloaded, never from Steam's catalog: with none, none
    // (the stage asks for one).
    const bool car_kept = library.car(session.car) != nullptr, track_kept = library.track(session.track) != nullptr;
    launcher::Session own = session;
    launcher::settle(own, installed);
    launcher::settle(session, library);
    if (!car_kept) session.car = own.car, session.skin = own.skin;
    if (!track_kept) session.track = own.track, session.layout = own.layout;
    cars_owned = std::to_string(library.cars.size()), tracks_owned = std::to_string(library.tracks.size());
    cars_here = std::to_string(installed.cars.size()), tracks_here = std::to_string(installed.tracks.size());
    weathers.clear(), kinds.clear(), brands.clear(), countries.clear();
    for (const launcher::Weather& w : library.weathers) weathers.push_back({w.id, w.name, "", ""});
    weather_groups.clear();
    for (const char* kind : {"fog", "clear", "clouds"}) {
        WeatherGroup g{std::string(kind) == "clear" ? "sun" : kind, {}};
        for (const launcher::Weather& w : library.weathers)
            if (launcher::weather_kind(w) == kind) g.items.push_back({w.id, w.name, "", ""});
        if (!g.items.empty()) weather_groups.push_back(std::move(g));
    }
    std::set<std::string> all_kinds, all_brands, all_countries;
    for (const launcher::Car& c : library.cars) all_kinds.insert(c.kind), all_brands.insert(c.brand);
    for (const launcher::Track& t : library.tracks) all_countries.insert(t.country);
    all_kinds.erase(""), all_brands.erase(""), all_countries.erase("");
    kinds.push_back({"all", "All", "", ""}), brands.push_back({"all", "All brands", "", ""}), countries.push_back({"all", "All countries", "", ""});
    for (const char* k : {"Street", "Race"}) // (mods' other classes: under All)
        if (all_kinds.size() > 1 && all_kinds.count(k)) kinds.push_back({k, k, "", ""});
    for (const std::string& b : all_brands) brands.push_back({b, b, "", ""});
    for (const std::string& c : all_countries) countries.push_back({c, c, "", ""});
    if (fresh || !all_brands.count(brand)) brand = "all";
    if (fresh || !all_countries.count(country)) country = "all";
    if (fresh) kind = "all", car_query.clear(), track_query.clear();
    car_hint = "Search " + count_of(int(library.cars.size()), "car", "cars");
    track_hint = "Search " + count_of(int(library.tracks.size()), "track", "tracks");
    skins.clear();
    if (!session.car.empty()) pick_car(session.car);
    list_cars(), list_tracks();
    scroll_to_chosen = fresh;
    library_line = "Your " + count_of(int(library.cars.size()), "car", "cars") + " and " + count_of(int(library.tracks.size()), "track", "tracks") +
                   " are here. To drive them, open-ac also needs Assetto Corsa's base files.";
    describe();
}

void LauncherView::State::describe_steam() {
    using Account = steam::Service::Account;
    using State = steam::Service::Download::State;
    using Kind = steam::Service::Kind;
    const steam::Service::Snapshot& st = steam;
    st_account = st.account == Account::SignedOut    ? "signed-out"
                 : st.account == Account::SigningIn  ? "signing-in"
                 : st.account == Account::Connecting ? "connecting"
                 : st.account == Account::SignedIn   ? "signed-in"
                 : st.account == Account::Expired    ? "expired"
                                                     : "offline";
    st_name = st.name, st_problem = st.problem;
    st_dlc_line = "Owns Assetto Corsa" + (st.dlc_total > 0 ? " and " + std::to_string(st.dlc_owned) + " of " + std::to_string(st.dlc_total) + " DLC" : "");
    if (st.account == Account::Connecting) st_dlc_line = "Reading your Steam library";
    // Reading the account's library: the header says so, with how far it is, until its cars and tracks are in.
    st_reading = !st.catalog && (st.account == Account::Connecting || st.account == Account::SignedIn);
    st_read_share = percent(st_reading ? st.reading : 0);
    describe_jobs();
    // The settings: what is downloaded, and the room left.
    std::uint64_t downloaded = 0;
    std::map<std::string, std::uint64_t> sizes;
    for (const auto& [key, size] : st.owned) sizes[lower(key)] = size;
    for (const launcher::Car& c : installed.cars)
        if (const auto n = sizes.find(lower("cars/" + c.id)); n != sizes.end()) downloaded += n->second;
    for (const launcher::Track& t : installed.tracks)
        if (const auto n = sizes.find(lower("tracks/" + t.id)); n != sizes.end()) downloaded += n->second;
    set_storage_line = size_of(downloaded) + " downloaded" + (free_bytes > 0 ? " \xC2\xB7 " + gb(free_bytes) + " GB free" : "");
    set_storage_share = percent(downloaded + free_bytes > 0 ? double(downloaded) / double(downloaded + free_bytes) : 0);
    // The game's files, on the folder's screen.
    const steam::Service::Download* base = queued(Kind::BaseFiles, "");
    base_going = base != nullptr && base->state != State::Failed;
    base_share = percent(base && base->bytes > 0 ? double(base->done) / double(base->bytes) : 0);
    base_line = base ? size_of(base->done) + " of " + size_of(base->bytes) : "";
}

// Jobs: the heavy jobs (mods installed, tracks packed) and the downloads (Steam's, CSP's), going first, then waiting,
// failed and done; the downloads that ended kept as done until dismissed. The header's item says what goes.
void LauncherView::State::describe_jobs() {
    using DState = steam::Service::Download::State;
    using Kind = steam::Service::Kind;
    using JState = configs::Service::Job::State;
    const steam::Service::Snapshot& st = steam;
    std::vector<JobRow> rows;
    std::map<std::string, JobRow> now_open;
    // The heavy jobs: one goes at a time.
    const launcher::Job* first = nullptr;
    for (const launcher::Job& j : heavy)
        if (j.state == launcher::Job::State::Going) first = &j;
    for (const launcher::Job& j : heavy) {
        JobRow r;
        const bool pack = j.kind == launcher::Job::Kind::Pack;
        r.key = j.key(), r.icon = pack ? "pack" : "get", r.kind = pack ? "Pack" : "Mod", r.share = percent(j.share);
        r.name = pack ? j.id : j.name;
        if (pack)
            if (const launcher::Track* t = installed.track(j.id); t && !t->name.empty()) r.name = t->name;
        using S = launcher::Job::State;
        if (j.state == S::Going) r.state = "going", r.line = job_line(j);
        else if (j.state == S::Waiting) r.state = "waiting", r.line = first && first->kind == launcher::Job::Kind::Pack && pack ? "Waiting: one pack at a time" : "Waiting: one job at a time";
        else if (j.state == S::Failed) r.state = "failed", r.tone = "caution", r.line = "Failed: " + j.why;
        else r.state = "done", r.tone = "done", r.line = job_line(j);
        rows.push_back(std::move(r));
    }
    // Steam's downloads.
    std::uint64_t steam_bytes = 0, steam_done = 0;
    for (const steam::Service::Download& d : steam_on ? st.queue : std::vector<steam::Service::Download>{}) {
        JobRow r;
        r.share = "0%", r.icon = "get", r.kind = d.kind == Kind::BaseFiles ? "Steam download" : "Steam download";
        r.key = std::string(d.kind == Kind::Car ? "cars/" : d.kind == Kind::Track ? "tracks/" : "base/") + d.id;
        r.name = d.kind == Kind::BaseFiles ? "Game files" : d.id;
        if (d.kind == Kind::Car)
            if (const launcher::Car* c = library.car(d.id)) r.name = c->name;
        if (d.kind == Kind::Track)
            if (const launcher::Track* t = library.track(d.id)) r.name = t->name;
        const double share = d.bytes > 0 ? double(d.done) / double(d.bytes) : 0;
        if (d.state == DState::Failed) r.state = "failed", r.tone = "caution", r.line = "Failed: " + d.why;
        else if (d.state == DState::Going) r.state = "going", r.share = percent(share), r.line = size_of(d.done) + " of " + size_of(d.bytes);
        else r.state = "waiting", r.line = "Waiting" + (d.bytes > 0 ? " \xC2\xB7 " + size_of(d.bytes) : "");
        if (d.state != DState::Failed) steam_bytes += d.bytes, steam_done += d.done, now_open[r.key] = r;
        rows.push_back(std::move(r));
    }
    // The configs' jobs.
    for (const configs::Service::Job& j : csp_on ? csp.queue : std::vector<configs::Service::Job>{}) {
        JobRow r;
        r.share = "0%", r.icon = "get", r.key = "csp:" + j.key;
        // (the name is the header's too: "Downloading CSP configs")
        if (j.key == "configs") r.name = "CSP configs", r.kind = csp.commit.empty() ? "Every track and car" : "Update \xC2\xB7 every track and car";
        else if (j.key == "extras") r.name = "CSP track extras", r.kind = "Every track";
        else {
            const std::string id = j.key.substr(j.key.find('/') + 1);
            const launcher::Track* t = library.track(id);
            r.name = t ? t->name : id, r.kind = "Track extras (CSP)";
        }
        const double share = j.bytes > 0 ? double(j.done) / double(j.bytes) : 0;
        const std::string files = j.files > 1 ? std::to_string(j.files_done) + " of " + std::to_string(j.files) + " files \xC2\xB7 " : "";
        if (j.state == JState::Failed) r.state = "failed", r.tone = "caution", r.line = "Failed: " + j.why;
        else if (j.state == JState::Going) r.state = "going", r.share = percent(share), r.line = files + size_small(j.done) + " of " + size_small(j.bytes);
        else r.state = "waiting", r.line = "Waiting" + (j.bytes > 0 ? " \xC2\xB7 " + size_small(j.bytes) : "");
        if (j.state != JState::Failed) now_open[r.key] = r;
        rows.push_back(std::move(r));
    }
    // A download that left its queue without failing or being given up here: done, kept until dismissed.
    for (const auto& [key, r] : open_rows) {
        if (now_open.count(key) || std::any_of(rows.begin(), rows.end(), [&](const JobRow& o) { return o.key == key; })) continue;
        if (given_up.erase(key)) continue;
        JobRow done = r;
        done.key = "done:" + key, done.state = "done", done.tone = "done", done.share = "100%";
        done.line = r.key.rfind("csp:", 0) == 0 ? "Done" : "Done" + (r.line.find(" of ") != std::string::npos ? ": " + r.line.substr(r.line.find(" of ") + 4) : std::string());
        std::erase_if(ended, [&](const JobRow& e) { return e.key == done.key; });
        ended.push_back(std::move(done));
    }
    open_rows = std::move(now_open);
    for (const JobRow& r : ended) rows.push_back(r);
    // Going first, then waiting, failed, done (each in the order queued).
    const auto rank = [](const JobRow& r) { return r.state == "going" ? 0 : r.state == "waiting" ? 1 : r.state == "failed" ? 2 : 3; };
    std::stable_sort(rows.begin(), rows.end(), [&](const JobRow& a, const JobRow& b) { return rank(a) < rank(b); });
    int going = 0, waiting = 0, failed = 0, done = 0;
    for (const JobRow& r : rows) going += r.state == "going", waiting += r.state == "waiting", failed += r.state == "failed", done += r.state == "done";
    const std::uint64_t free = packs_on && packing.free > 0 ? packing.free : free_bytes;
    std::string head;
    if (going) head = std::to_string(going) + " going";
    if (waiting) head = joined(head, std::to_string(waiting) + " waiting", ", ");
    if (failed) head = joined(head, std::to_string(failed) + " failed", ", ");
    if (head.empty() && done) head = std::to_string(done) + " done";
    if (free > 0) head = joined(head, gb(free) + " GB free", " \xC2\xB7 ");
    if (steam_on && st.bytes_per_second > 0 && steam_bytes > steam_done) {
        char speed[32];
        std::snprintf(speed, sizeof speed, "%.1f MB/s", st.bytes_per_second / 1e6);
        head = joined(head, speed, " \xC2\xB7 ");
    }
    jobs_line = head, jobs_finished = failed + done > 0;
    // The header's item: what goes (a heavy job before a download), else what ended.
    const JobRow* lead = nullptr;
    for (const JobRow& r : rows)
        if (r.state == "going" && !lead) lead = &r;
    for (const JobRow& r : rows)
        if (r.state == "going" && (r.key.rfind("pack/", 0) == 0 || r.key.rfind("mod/", 0) == 0)) {
            lead = &r;
            break;
        }
    jobs_bar = lead != nullptr, jobs_share = lead ? lead->share : "0%";
    const auto verb = [](const JobRow& r) {
        return r.key.rfind("pack/", 0) == 0 ? "Packing " : r.key.rfind("mod/", 0) == 0 ? "Installing " : "Downloading ";
    };
    if (lead) jobs_label = std::string(verb(*lead)) + lead->name + (going > 1 ? " +" + std::to_string(going - 1) : "");
    else if (waiting) jobs_label = std::to_string(waiting) + " waiting";
    else if (failed) jobs_label = std::to_string(failed) + " failed";
    else if (done) jobs_label = std::to_string(done) + " done";
    else jobs_label.clear();
    jobs_any = !rows.empty();
    job_rows = std::move(rows);
    if (!jobs_any && !packs_on) jobs_open = false;
}

// A heavy job's line, going or done.
std::string LauncherView::State::job_line(const launcher::Job& j) const {
    using S = launcher::Job::State;
    if (j.kind == launcher::Job::Kind::Install) {
        if (j.state == S::Going) return j.of > 0 ? "Installing: " + size_of(j.done) + " of " + size_of(j.of) : "Installing";
        return installed_line(j.installed);
    }
    if (j.state == S::Done) {
        return "Done: " + size_of(j.packed.pack_bytes); // (its size: a pack frees no room now, being bigger than its models)
    }
    switch (stream::PackStep(j.step)) {
    case stream::PackStep::Models: return j.of > 0 ? "Packing models: " + size_of(j.done) + " of " + size_of(j.of) : "Packing models";
    case stream::PackStep::Pictures: return "Packing pictures: " + std::to_string(j.done) + " of " + std::to_string(j.of);
    case stream::PackStep::Placing: return j.of > 0 ? "Placing the pack: " + size_of(j.done) + " of " + size_of(j.of) : "Placing the pack";
    case stream::PackStep::Removing: return "Removing its models";
    }
    return "Packing";
}

// What an install placed, briefly: by name ("Pacific Coast, 3 skins for Mazda MX-5 NA"), what was left in the archive.
std::string LauncherView::State::installed_line(const mods::Installed& m) const {
    const auto car_name = [&](const std::string& id) {
        const launcher::Car* c = installed.car(id);
        return c && !c->name.empty() ? c->name : id;
    };
    const auto track_name = [&](const std::string& id) {
        const launcher::Track* t = installed.track(id);
        return t && !t->name.empty() ? t->name : id;
    };
    std::vector<std::string> names;
    std::map<std::string, int> skins; // by car
    for (const auto* list : {&m.added, &m.updated})
        for (const std::string& p : *list) {
            if (p.rfind("tracks/", 0) == 0) names.push_back(track_name(p.substr(7)));
            else if (const size_t at = p.find("/skins/"); at != std::string::npos) ++skins[p.substr(5, at - 5)];
            else if (p.rfind("cars/", 0) == 0) names.push_back(car_name(p.substr(5)));
        }
    for (const auto& [car, n] : skins) names.push_back(count_of(n, "skin", "skins") + " for " + car_name(car));
    std::string line;
    for (size_t i = 0; i < names.size() && i < 2; ++i) line = joined(line, names[i], ", ");
    if (names.size() > 2) line += " and " + std::to_string(names.size() - 2) + " more";
    line = line.empty() ? "Nothing to install: no car, track or skin it knows" : "Done: " + line;
    if (!m.skipped.empty()) line += " \xC2\xB7 " + std::to_string(m.skipped.size()) + " not installed";
    if (!m.left.empty()) {
        std::string l = m.left.front();
        if (const size_t cut = l.find_last_of('/'); cut != std::string::npos) l = l.substr(cut + 1);
        line += " \xC2\xB7 Left in the archive: " + l + (m.left.size() > 1 ? " +" + std::to_string(m.left.size() - 1) : "");
    }
    return line;
}

const launcher::Job* LauncherView::State::pack_job(const std::string& track) const {
    for (const launcher::Job& j : heavy)
        if (j.kind == launcher::Job::Kind::Pack && j.id == track) return &j;
    return nullptr;
}

// The chosen track as packing has it: its band (wants, waiting, going, failed), packed, or nothing; the confirmation's
// figures; Settings' Big tracks.
void LauncherView::State::describe_packing() {
    using T = stream::TrackPacking::State;
    tp_state.clear(), tp_line.clear(), tp_pct.clear(), tp_packed.clear(), tp_share = "0%";
    to_pack_n = 0;
    for (const auto& [id, t] : packing.tracks)
        if (t.state == T::Wants && !pack_job(id) && installed.track(id)) ++to_pack_n;
    if (!packs_on) return;
    const auto it = packing.tracks.find(session.track);
    const launcher::Job* job = pack_job(session.track);
    const stream::TrackPacking* t = it == packing.tracks.end() ? nullptr : &it->second;
    using S = launcher::Job::State;
    if (job && job->state == S::Going) tp_state = "going", tp_line = job_line(*job), tp_share = percent(job->share), tp_pct = percent(job->share);
    else if (job && job->state == S::Waiting) tp_state = "waiting", tp_line = "Waiting in Jobs: one at a time";
    else if (job && job->state == S::Failed) tp_state = "failed", tp_line = "Failed: " + job->why;
    else if (t && t->state == T::Packed) {
        tp_state = "packed";
        tp_packed = "\xC2\xB7 " + size_of(t->pack_bytes);
    } else if (t && t->state == T::Wants) tp_state = "wants";
    if (t) {
        const stream::PackNeed& n = t->need;
        // The confirmation.
        cf_name = "Pack " + track_name + "?";
        cf_warn = models_go ? "Its " + count_of(n.models, "model file", "model files") +
                                  " (.kn5) are deleted once the pack is built. Its layouts, AI lines and other files stay."
                            : "Its " + count_of(n.models, "model file", "model files") + " (.kn5) stay; the pack is kept in open-ac's cache.";
        // The pack's size beside the models' (not smaller now that it holds far levels and blocks besides), and its time.
        cf_size = size_of(n.pack_bytes), cf_models = size_of(n.model_bytes);
        cf_minutes = std::to_string(std::max(1, int(std::lround(n.quest_seconds / 60)))) + "\xC2\xA0min"; // (no break before "min")
        // Only when the room is short: what it needs, the Pack button greyed (the free room itself not said).
        cf_can = packing.free == 0 || packing.free >= n.work_bytes, cf_short = !cf_can;
        cf_room = size_of(n.work_bytes);
    }
}

void LauncherView::State::describe_configs() {
    using Set = configs::Service::Set;
    using JState = configs::Service::Job::State;
    const configs::Service::Job* job = nullptr;
    for (const configs::Service::Job& j : csp.queue)
        if (j.key == "configs") job = &j;
    const std::string counts = csp.tracks > 0 ? std::to_string(csp.tracks) + " tracks and " + std::to_string(csp.cars) + " cars" : "";
    csp_tone.clear(), csp_act.clear(), csp_do.clear();
    if (job && job->state != JState::Failed) {
        csp_head = csp.commit.empty() ? "Downloading" : "Updating";
        csp_sub = std::to_string(job->files_done) + " of " + std::to_string(job->files) + " files \xC2\xB7 " + size_small(job->done) + " of " + size_small(job->bytes);
    } else if (job) {
        csp_head = csp.commit.empty() ? "Not downloaded" : "Couldn't update";
        csp_sub = "Could not download: " + job->why, csp_tone = "caution", csp_act = "Try again", csp_do = "retry";
    } else if (csp.set == Set::Checking) {
        csp_head = "Checking for updates", csp_sub = counts.empty() ? "" : counts;
    } else if (csp.set == Set::Offline) {
        csp_head = "Can't reach GitHub", csp_tone = "caution", csp_act = "Try again", csp_do = "check";
        csp_sub = csp.commit.empty() ? "Lights by night need them once" : "Using the set you have \xC2\xB7 " + counts;
    } else if (csp.set == Set::Missing) {
        csp_head = "Not downloaded", csp_act = "Download", csp_do = "update";
        csp_sub = "Night lights for tracks and cars" + (csp.update_bytes > 0 ? " \xC2\xB7 " + size_small(csp.update_bytes) : std::string());
    } else if (csp.set == Set::Updates) {
        csp_head = count_of(csp.update_files, "update", "updates") + " \xC2\xB7 " + size_small(csp.update_bytes), csp_act = "Update", csp_do = "update";
        // Theirs first: the tracks and cars in the library that change.
        int mine_t = 0, mine_c = 0;
        for (const std::string& t : csp.update_tracks) mine_t += installed.track(t) != nullptr;
        for (const std::string& c : csp.update_cars) mine_c += installed.car(c) != nullptr;
        csp_sub = mine_t + mine_c > 0 ? "Changes to " + count_of(mine_t, "of your tracks", "of your tracks") + " and " + count_of(mine_c, "of your cars", "of your cars")
                                      : "Changes to " + count_of(int(csp.update_tracks.size()), "track", "tracks") + " and " + count_of(int(csp.update_cars.size()), "car", "cars");
    } else {
        csp_head = "Up to date", csp_sub = counts + " \xC2\xB7 checked at launch", csp_act = "Check", csp_do = "check";
    }
    extras_line = csp.extras_bytes > 0 ? size_small(csp.extras_bytes) + " of track extras" : "None yet";
    extras_act = csp.extras_left_bytes > 0 && !csp.commit.empty() ? "Get all \xC2\xB7 " + size_small(csp.extras_left_bytes) : "";
    for (const configs::Service::Job& j : csp.queue)
        if (j.key == "extras" && j.state != JState::Failed) extras_act.clear(), extras_line = "Getting all \xC2\xB7 " + size_small(j.done) + " of " + size_small(j.bytes);
}

LauncherView::LauncherView() : s_(std::make_unique<State>()) {}

LauncherView::~LauncherView() {
    if (s_->ground_coming.valid()) s_->ground_coming.wait();
}

std::unique_ptr<LauncherView> LauncherView::create(SDL_Renderer* renderer, int width, int height, float dp, bool headset, Actions actions,
                                                   bool manager) {
    if (!start()) return nullptr;
    PictureElement::register_element(), StartMapElement::register_element(), register_launcher_elements();
    register_pause_elements(); // (Settings' Wheel tab: the pause screen's gauges)
    std::unique_ptr<LauncherView> v(new LauncherView);
    State& s = *v->s_;
    s.actions = std::move(actions), s.headset = s.v_headset = headset, s.manager = manager && !headset;
    s.surface = Surface::create(renderer, "launcher", width, height);
    if (!s.surface || !s.bind()) return nullptr;
    s.surface->set_theme("headset", headset);
    v->resize(width, height, dp);
    s.document = s.surface->show(asset("launcher/launcher.rml"));
    if (!s.document) return nullptr;
    return v;
}

void LauncherView::set_library(launcher::Library library, const Session& session) {
    State& s = *s_;
    if (s.ground_coming.valid()) s.ground_coming.get();
    s.installed = std::move(library), s.session = session, s.ground = {}, s.ground_for.clear(), s.skins_of.clear();
    s.take_library(true);
    s.set_screen(s.first_screen());
}

void LauncherView::refresh_library(launcher::Library library) {
    State& s = *s_;
    s.installed = std::move(library), s.skins_of.clear();
    s.take_library(false);
    s.describe_jobs(), s.describe_packing(), s.dirty(); // (the names of what arrived)
}

void LauncherView::set_jobs(const std::vector<launcher::Job>& jobs) {
    State& s = *s_;
    s.heavy = jobs;
    s.describe_jobs(), s.describe_packing(), s.list_tracks(), s.describe();
}

void LauncherView::set_packing(const Packing& packing) {
    State& s = *s_;
    s.packs_on = true, s.packing = packing, s.models_go = packing.models_go;
    s.describe_jobs(), s.describe_packing(), s.list_tracks(), s.describe();
}

void LauncherView::show_jobs(bool open) {
    s_->jobs_open = open, s_->confirm_open = false;
    s_->describe_jobs(), s_->dirty();
}

void LauncherView::show_pack_confirm() {
    s_->confirm_open = true, s_->jobs_open = false;
    s_->describe_packing(), s_->dirty();
}

void LauncherView::set_steam(const steam::Service::Snapshot& steam, const launcher::Library& catalog, std::uint64_t free) {
    using Account = steam::Service::Account;
    State& s = *s_;
    const bool first = !s.steam_on;
    s.steam_on = true, s.steam = steam, s.catalog = catalog, s.free_bytes = free;
    const std::string made_of = (s.catalog_shown() ? catalog.content : "") + "/" + std::to_string(s.installed.cars.size()) + "/" +
                                std::to_string(s.installed.tracks.size()) + "/" + std::to_string(catalog.cars.size()) + "/" + std::to_string(catalog.tracks.size());
    if (made_of != s.catalog_for) s.take_library(false);
    s.describe_steam(), s.list_cars(), s.list_tracks(), s.describe();
    const bool account = steam.account == Account::SignedIn || steam.account == Account::Connecting;
    if (first && (s.screen == Screen::Folder || s.screen == Screen::Empty || s.screen == Screen::GameFiles)) s.set_screen(s.first_screen());
    // The code up at once the first time sign-in is shown.
    if (first && s.screen == Screen::SignIn && (steam.account == Account::SignedOut || steam.account == Account::Expired) && s.actions.sign_in) s.actions.sign_in();
    else if (s.screen == Screen::SignIn && account) s.set_screen(s.first_screen());
    else if ((s.screen == Screen::Empty || s.screen == Screen::GameFiles) && ((s.signed_in() && !s.library.empty()) || s.st_reading)) s.set_screen(Screen::Car);
}

void LauncherView::set_configs(const configs::Service::Snapshot& configs) {
    State& s = *s_;
    s.csp_on = true, s.csp = configs;
    s.describe_jobs(), s.describe_configs(), s.describe();
}

void LauncherView::set_sign_in_code(const std::string& picture) { s_->st_code = picture, s_->dirty(); }

bool LauncherView::can_drive() const { return s_->drive_mode == "drive"; }

void LauncherView::set_headset(const transfer::Snapshot& headset, bool base_files_here) {
    State& s = *s_;
    s.hs_on = true, s.hs = headset, s.base_here = base_files_here;
    // What was chosen and has gone, or is going, is not chosen any more.
    for (auto it = s.picked.begin(); it != s.picked.end();) {
        const bool cars = it->rfind("cars/", 0) == 0;
        const std::string id = it->substr(it->find('/') + 1);
        const auto& there = cars ? headset.contents.cars : headset.contents.tracks;
        const bool gone = std::find(there.begin(), there.end(), id) != there.end() ||
                          std::any_of(headset.queue.begin(), headset.queue.end(), [&](const transfer::Queued& q) { return transfer::key_of(q.kind, q.id) == *it; });
        it = gone ? s.picked.erase(it) : std::next(it);
    }
    s.describe_headset(), s.list_headset();
}

void LauncherView::set_base_files(bool there) {
    State& s = *s_;
    if (s.base_files == there) return;
    s.base_files = there, s.describe();
    if (there && s.screen == Screen::GameFiles) s.set_screen(Screen::Car); // (they arrived)
}

const Session& LauncherView::session() const { return s_->session; }
const std::vector<launcher::GridCar>& LauncherView::grid() const { return s_->grid; }

void LauncherView::show(Screen screen) { s_->set_screen(screen); }

void LauncherView::leave_starting() {
    if (s_->screen == Screen::Starting) s_->set_screen(s_->back_to);
}

LauncherView::Screen LauncherView::screen() const { return s_->screen; }

void LauncherView::set_folder(const std::string& path, const std::string& shown) {
    s_->folder = path, s_->folder_name = shown.empty() ? path : shown;
    // In pieces each ending in '/', for Settings: a line breaks between them (RmlUi breaks only at spaces).
    s_->folder_parts.clear();
    for (size_t at = 0; at < s_->folder_name.size();) {
        const size_t slash = s_->folder_name.find('/', at);
        const size_t end = slash == std::string::npos ? s_->folder_name.size() : slash + 1;
        s_->folder_parts.push_back(s_->folder_name.substr(at, end - at)), at = end;
    }
    s_->folder_for = "\n", s_->dirty(); // (looked at on its screen: counting the cars and tracks lists each folder)
}

void LauncherView::set_progress(const std::string& line, float share) {
    s_->progress_line = line, s_->progress_share = std::to_string(int(std::lround(std::clamp(share, 0.0f, 1.0f) * 100))) + "%";
    s_->dirty();
}

void LauncherView::set_notice(const std::string& text) { s_->notice = text, s_->dirty(); }

void LauncherView::resize(int width, int height, float dp) {
    s_->surface->resize(width, height);
    s_->surface->context()->SetDensityIndependentPixelRatio(dp);
    s_->dp = dp, s_->changed = true;
}

void LauncherView::event(const SDL_Event& e, float scale) {
    State& s = *s_;
    Rml::Context* c = s.surface->context();
    const int mods = key_modifiers();
    const auto touch = [&] {
        const Rml::Vector2i size = c->GetDimensions();
        return Rml::Touch{Rml::TouchId(e.tfinger.fingerID), {e.tfinger.x * float(size.x), e.tfinger.y * float(size.y)}};
    };
    s.changed = true;
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.which != SDL_TOUCH_MOUSEID && !s.touching) s.by_touch = false;
        [[fallthrough]];
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (s.touching) break;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) s.dragging = false;
        window_input(*c, e, scale);
        break;
    case SDL_EVENT_FINGER_DOWN:
        s.by_touch = true;
        s.dragging = false, s.holding = s.touching = true, s.passed = {}, s.touched = touch().position, s.touched_at = e.tfinger.timestamp;
        c->ProcessTouchStart(Rml::TouchList{touch()}, mods);
        // What is dragged itself (the slider, a scroll bar) follows at once.
        for (Rml::Element* at = c->GetHoverElement(); at; at = at->GetParentNode())
            if (at->GetComputedValues().drag() != Rml::Style::Drag::None) s.holding = false;
        break;
    case SDL_EVENT_FINGER_MOTION: {
        Rml::Touch t = touch();
        if (s.holding) {
            if (s.held(t.position, e.tfinger.timestamp)) break;
            s.holding = false;
            Rml::Element* on = c->GetHoverElement();
            if (on && on->GetClosestScrollableContainer()) s.dragging = true, s.passed = t.position - s.touched;
        }
        t.position -= s.passed;
        c->ProcessTouchMove(Rml::TouchList{t}, mods);
        break;
    }
    case SDL_EVENT_FINGER_UP: {
        Rml::Touch t = touch();
        t.position = s.holding ? s.touched : t.position - s.passed;
        s.holding = s.touching = false;
        c->ProcessTouchEnd(Rml::TouchList{t}, mods), c->ProcessMouseLeave();
        break;
    }
    case SDL_EVENT_FINGER_CANCELED: s.dragging = true, s.holding = s.touching = false, c->ProcessTouchCancel(Rml::TouchList{touch()}); break;
    default:
        if (e.type == SDL_EVENT_KEY_DOWN) s.dragging = false;
        window_input(*c, e, scale);
        break;
    }
}

void LauncherView::set_player_settings(const launcher::PlayerSettings& settings) {
    State& s = *s_;
    s.player = s.player_told = settings;
    s.name_settings();
    s.dirty();
}

void LauncherView::show_settings_tab(const std::string& tab) { s_->event("set_tab", {Rml::Variant(Rml::String(tab))}); }

bool LauncherView::update() {
    State& s = *s_;
    Rml::Context* c = s.surface->context();
    if (s.ground_coming.valid() && s.ground_coming.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        s.ground = s.ground_coming.get();
        if (s.ground_for != s.session.track + "/" + s.session.layout) s.ground = {}; // another was chosen meanwhile
        s.describe();
        if (!s.starts.empty() && std::none_of(s.starts.begin(), s.starts.end(), [&](const Choice& k) { return k.id == s.session.start; }))
            s.session.start = s.starts.front().id, s.describe();
    }
    c->Update(); // (typed and slid values in)
    if (s.cars_for != std::array<Rml::String, 4>{s.car_query, s.kind, s.brand, s.have}) s.list_cars();
    if (s.tracks_for != std::array<Rml::String, 3>{s.track_query, s.country, s.have}) s.list_tracks();
    if (s.hs_on && s.hs_items_for != std::array<Rml::String, 3>{s.hs_tab, s.hs_which, s.hs_query}) s.list_headset();
    if (s.choosing >= 0 && s.grid_cars_for != s.grid_query) s.list_grid_cars();
    if (s.traffic_choosing && s.traffic_list_for != s.traffic_query) s.list_traffic_cars();
    if (s.screen == Screen::Folder && s.folder != s.folder_for) s.look_at_folder();
    if (s.time != s.session.time) s.session.time = std::min(s.time, Session::kLatest), s.describe(); // (the strip runs to 24:00)
    if (s.rain_pct != s.rain_shown) s.session.rain = float(std::clamp(s.rain_pct, 0, 100)) / 100 * Session::kMostRain, s.describe();
    if (s.clouds_pct != s.clouds_shown && !s.raining) s.session.clouds = float(std::clamp(s.clouds_pct, 0, 100)) / 100, s.describe();
    if (s.fog_pos != s.fog_shown) s.session.fog_km = launcher::fog_on_ruler(s.fog_pos), s.describe();
    if (s.storm_pct != s.storm_shown && s.raining) s.session.storm = float(std::clamp(s.storm_pct, 0, 100)) / 100, s.describe();
    if (s.wind_kmh != s.wind_shown) s.session.wind = float(std::clamp(s.wind_kmh, 0, int(Session::kMostWind))), s.describe();
    s.tell_settings(); // (Settings' sliders)
    // As many cards to a row as fit at the least width they read at.
    for (const char* id : {"cars", "tracks", "hs-items"})
        if (Rml::Element* list = s.document->GetElementById(id); list && list->GetClientWidth() > 0) {
            const float least = std::string(id) == "hs-items" ? 260 : s.headset ? 180 : 190; // (three to a row on the Quest)
            const int columns = std::clamp(int(list->GetClientWidth() / (least * s.dp)), 1, 8);
            if (columns == s.columns) continue;
            for (int n = 1; n <= 8; ++n) s.document->SetClass("cols-" + std::to_string(n), n == columns);
            s.columns = columns, s.changed = true;
        }
    if (s.scroll_to_chosen && s.columns > 0) {
        c->Update();
        if (Rml::Element* chosen = s.document->QuerySelector("#cars .card.on")) chosen->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        s.scroll_to_chosen = false;
    }
    if (s.scroll_to_you && s.screen == Screen::Mode && s.choosing < 0 && !s.grid.empty()) {
        c->Update();
        if (Rml::Element* you = s.document->QuerySelector(".place.you:not(.car)")) you->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        s.scroll_to_you = false;
    }
    if (s.scroll_to_opponent && s.choosing >= 0) {
        c->Update();
        if (Rml::Element* car = s.document->QuerySelector(".place.car.you")) car->ScrollIntoView(Rml::ScrollAlignment::Center);
        s.scroll_to_opponent = false;
    }
    if (const unsigned n = pictures().arrivals(); n != s.arrivals) s.arrivals = n, s.changed = true;
    const bool moving = c->GetNextUpdateDelay() <= 0.02; // (a caret, a scroll under way)
    const bool changed = s.changed || moving;
    s.changed = false;
    return changed;
}

void LauncherView::render() { s_->surface->render(); }

bool LauncherView::reading() const { return s_->ground_coming.valid() || pictures().reading(); }

namespace {

struct Edges {
    float left, top, right, bottom;
};

Edges content_of(Rml::Element* e) {
    const Rml::Vector2f at = e->GetAbsoluteOffset(Rml::BoxArea::Content), size = e->GetBox().GetSize(Rml::BoxArea::Content);
    return {at.x, at.y, at.x + size.x, at.y + size.y};
}

Edges margins_of(Rml::Element* e) {
    const Rml::Box& b = e->GetBox();
    const Rml::Vector2f at = e->GetAbsoluteOffset(Rml::BoxArea::Border), size = b.GetSize(Rml::BoxArea::Border);
    return {at.x - b.GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Left), at.y - b.GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Top),
            at.x + size.x + b.GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Right), at.y + size.y + b.GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Bottom)};
}

bool laid_out(Rml::Element* e) { // (in its parent's flow)
    const Rml::Style::ComputedValues& v = e->GetComputedValues();
    return v.display() != Rml::Style::Display::None && v.position() != Rml::Style::Position::Absolute && v.position() != Rml::Style::Position::Fixed;
}

// An element's own text as wide as it is drawn, `wider` times (its spans' padding as it is); -1 when it holds a box.
float text_width(Rml::Element* e, float wider) {
    float w = 0;
    for (int i = 0; i < e->GetNumChildren(); ++i) {
        Rml::Element* c = e->GetChild(i);
        if (auto* t = rmlui_dynamic_cast<Rml::ElementText*>(c)) w += wider * float(Rml::ElementUtilities::GetStringWidth(e, t->GetText()));
        else if (c->GetComputedValues().display() == Rml::Style::Display::Inline) {
            const float in = text_width(c, wider);
            if (in < 0) return -1;
            w += in + c->GetBox().GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Left) + c->GetBox().GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Right);
        } else return -1;
    }
    return w;
}

float column_gap(Rml::Element* e) {
    const Rml::Style::LengthPercentage g = e->GetComputedValues().column_gap();
    return g.type == Rml::Style::LengthPercentage::Length ? g.value : 0;
}

bool in_a_row(Rml::Element* e) {
    const Rml::Style::ComputedValues& v = e->GetComputedValues();
    return v.display() == Rml::Style::Display::Flex &&
           (v.flex_direction() == Rml::Style::FlexDirection::Row || v.flex_direction() == Rml::Style::FlexDirection::RowReverse);
}

// What a row's other boxes take of it beside `e`, their text `wider` (where a box is as wide as its text); the ones
// that grow take nothing.
float beside(Rml::Element* e, float wider) {
    Rml::Element* row = e->GetParentNode();
    if (!row || !in_a_row(row)) return 0;
    float taken = 0;
    for (int i = 0; i < row->GetNumChildren(); ++i) {
        Rml::Element* c = row->GetChild(i);
        if (c == e || !laid_out(c)) continue;
        taken += column_gap(row);
        if (c->GetComputedValues().flex_grow() > 0) continue;
        const Edges m = margins_of(c);
        taken += m.right - m.left;
        const float t = text_width(c, 1);
        if (t > 0 && std::abs(c->GetBox().GetSize(Rml::BoxArea::Content).x - t) < 1.5f) taken += (wider - 1) * t;
    }
    return taken;
}

// The width `e` may take with its margins, its text and its row's `wider`: its row's, less the row's other boxes; a
// column's, or where the column is as wide as what it holds (in a row, not growing), what the column may take.
float room_for(Rml::Element* e, float wider) {
    Rml::Element* up = e->GetParentNode();
    if (!up) return 0;
    const Edges c = content_of(up);
    if (in_a_row(up)) return c.right - c.left - beside(e, wider);
    Rml::Element* row = up->GetParentNode();
    if (!row || !in_a_row(row) || up->GetComputedValues().flex_grow() > 0) return c.right - c.left;
    const Edges m = margins_of(up);
    return room_for(up, wider) - (m.right - m.left - (c.right - c.left));
}

} // namespace

std::vector<std::string> LauncherView::cut_off(float wider, float spare) const {
    const State& s = *s_;
    std::vector<std::string> cut;
    Rml::Element* main = s.screen == Screen::Mode && s.document ? s.document->GetElementById("mode") : nullptr;
    if (!main) return cut;
    s.surface->context()->Update();
    const auto say = [&](Rml::Element* e, const std::string& text, const char* what, float px) {
        char line[64];
        std::snprintf(line, sizeof line, " %s %.1f dp", what, double(px / s.dp));
        cut.push_back(e->GetAddress(false, false) + (text.empty() ? "" : " \"" + text + "\"") + line);
    };
    const auto text_of = [](Rml::Element* e) {
        for (Rml::Element* c = e; c; c = c->GetNumChildren() > 0 ? c->GetChild(0) : nullptr)
            if (auto* t = rmlui_dynamic_cast<Rml::ElementText*>(c)) return std::string(t->GetText());
        return std::string();
    };
    // A choice of words: on one line, and within what its row leaves it with its words' text wider.
    const auto choice = [&](Rml::Element* ch) {
        std::vector<Rml::Element*> words;
        for (int i = 0; i < ch->GetNumChildren(); ++i)
            if (laid_out(ch->GetChild(i))) words.push_back(ch->GetChild(i));
        if (words.empty()) return;
        const float top = words.front()->GetAbsoluteOffset(Rml::BoxArea::Border).y;
        if (std::any_of(words.begin(), words.end(), [&](Rml::Element* w) { return std::abs(w->GetAbsoluteOffset(Rml::BoxArea::Border).y - top) > 1; }))
            say(ch, text_of(words.back()), "on a second line, its words", 0);
        const Rml::Box& b = ch->GetBox();
        float need = b.GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Left) + b.GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Right) + column_gap(ch) * float(words.size() - 1);
        for (Rml::Element* w : words) {
            Rml::Element* keep = w->GetNumChildren() > 0 && w->GetChild(0)->IsClassSet("keep") ? w->GetChild(0) : w;
            need += w->GetBox().GetSize(Rml::BoxArea::Border).x + (wider - 1) * std::max(text_width(keep, 1), 0.0f);
        }
        const float room = room_for(ch, wider);
        if (need > room + 0.5f) say(ch, text_of(words.back()), "past its row by", need - room);
    };
    // A line of text that does not wrap: within its box, or where its box is as wide as the text, within its row.
    const auto text = [&](Rml::Element* e, float natural) {
        const Edges c = content_of(e);
        float room = c.right - c.left;
        if (std::abs(room - natural) < 1.5f) {
            const Edges m = margins_of(e);
            room = room_for(e, wider) - (m.right - m.left - room);
        }
        if (const float need = text_width(e, wider); need > room + 0.5f) say(e, text_of(e), "past its box by", need - room);
    };
    std::function<void(Rml::Element*)> walk = [&](Rml::Element* e) {
        if (e->GetComputedValues().display() == Rml::Style::Display::None) return;
        if (e->IsClassSet("grid")) return; // (its places' long names end in an ellipsis)
        if (e->IsClassSet("choice")) return choice(e);
        if (const float t = text_width(e, 1); t > 0) {
            if (e->GetComputedValues().white_space() == Rml::Style::WhiteSpace::Nowrap) text(e, t);
            return;
        }
        for (int i = 0; i < e->GetNumChildren(); ++i) walk(e->GetChild(i));
    };
    walk(main);
    // Each side's rows within it; the left side's with room to spare.
    for (int i = 0; i < main->GetNumChildren(); ++i) {
        Rml::Element* side = main->GetChild(i);
        if (!laid_out(side)) continue;
        const float bottom = content_of(side).bottom - (side->IsClassSet("stage") ? spare * s.dp : 0);
        float lowest = 0;
        Rml::Element* last = nullptr;
        for (int k = 0; k < side->GetNumChildren(); ++k)
            if (Rml::Element* c = side->GetChild(k); laid_out(c) && margins_of(c).bottom > lowest) lowest = margins_of(c).bottom, last = c;
        if (last && lowest > bottom + 0.5f) say(last, "", "past its side's bottom by", lowest - bottom);
    }
    return cut;
}

} // namespace openac::ui
