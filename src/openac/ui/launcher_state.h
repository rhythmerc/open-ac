#pragma once
// The launcher view's state (launcher_view.cpp), shared with the files that describe parts of it: the online screens
// (launcher_online.cpp). Not for anything outside the view.

#include "openac/ui/launcher_view.h"

#include "openac/formats/ac/track.h"
#include "openac/hud/track_map.h"
#include "openac/ui/launcher_elements.h"

#include "openac_version.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace openac::ui {

namespace launcher_view {

using launcher::Session;

// What the document binds.
// state: "" (in the library), "get" (Steam's, not downloaded), "waiting", "going", "failed"; share: how far it is.
// pack (a track's): "" or "wants" (its pack wanted), "going" (being packed; pack_share how far).
struct Card {
    Rml::String id, name, meta, picture, outline, state, share, pack, pack_share;
    bool operator==(const Card&) const = default;
};
// A row of Jobs: a download (Steam's, CSP's), a mod installed, a track packed, a car's LODs or the shaders built. state "going", "waiting", "failed" or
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
    bool locked = false; // a guest's Track and Mode: the host's
};
// Online: a slot of the lobby's code (the Join screen's, the host's before it is open); a row of the lobby's players
// (an open seat: `open`).
struct CodeSlot {
    Rml::String letter;
    bool current = false;
};
struct LobbyRow {
    Rml::String initial, name, line;
    bool host = false, you = false, open = false;
    // Where it is, as a mark and words: "ready" (a dot), "wait" (a ring), "drive" (driving), "get" (installing: `got` its
    // share), "no" (it lacks the track), "idle" (words alone: in the lobby while the others drive); "" none. `stand_in`: we lack its car (drawn as a stand-in).
    Rml::String mark, said, share = "0%"; // share: `got` as a width ("40%")
    bool stand_in = false;
    float got = -1;
    // Its car, when we lack it but Steam's catalog has it: "get" (a Download link, `get_line` its words), "waiting",
    // "going" (`get_line`: how far), "failed" (Try again); "" none. `get_id`: the car's.
    Rml::String get, get_id, get_line;
};
// A car or a track on the Headset screen. status: "on" (on both), "pc" (only here), "risk" (only on the headset),
// "queued", "sending".
struct HsCard {
    Rml::String key, n, name, meta, picture, outline, status, status_text, action;
    bool chosen = false;
    bool operator==(const HsCard&) const = default;
};

// A layout's line and its places, read on a thread of its own.
struct Ground {
    std::shared_ptr<const hud::TrackMap> map;
    std::vector<ac::TrackPlace> places;
    bool lanes = false; // traffic lanes: the layout's (docs/TRAFFIC.md "Where the lanes come from")
    std::string lanes_line; // whose they are and how much road
    bool racing_line = false; // they are the track's racing line: no traffic data of its own
};

// Bytes as "114 MB", or "1.2 GB" from a gigabyte.
inline std::string size_of(std::uint64_t bytes) {
    char out[32];
    if (bytes >= 1'000'000'000) std::snprintf(out, sizeof out, "%.1f GB", double(bytes) / 1e9);
    else std::snprintf(out, sizeof out, "%d MB", int((bytes + 500'000) / 1'000'000));
    return out;
}

inline std::string percent(double share) { return std::to_string(int(std::lround(std::clamp(share, 0.0, 1.0) * 100))) + "%"; }

inline std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline const char* screen_name(LauncherView::Screen s) {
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
    case LauncherView::Screen::Lobby: return "lobby";
    case LauncherView::Screen::Join: return "join";
    }
    return "";
}

} // namespace launcher_view

using namespace launcher_view;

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
    // The header's items crowded: how many of its least needed words are left out (launcher.rcss "head-tight-"), since
    // what it holds (head_for) last changed.
    int head_tight = 0;
    std::string head_for;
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
    Rml::String track_name, track_km, track_line, track_picture, track_outline, layout_name, layout_fig; // (the stepper's: "Daishi PA", "1 of 7")
    Rml::String car_id, skin_id, track_id, layout_id, weather_id, start_id, start_name, session_line;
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
    bool traffic_missing = false, traffic_details = false; // on the racing line alone: the warning, and its details over the screen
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
    void go_to_first();          // that screen shown; the sign-in's, its code asked for at once
    std::string catalog_for;     // what `library` was last made of

    // The headset on a PC's cable (set_headset).
    bool hs_on = false, base_here = false;
    bool manager = false; // open-ac-manager: the Headset screen and the folder's alone
    // Settings' tabs: the player's settings (set_player_settings) as last told, and the names of their choices.
    launcher::PlayerSettings player, player_told;
    std::string profile_car;
    void sync_car_profile() {
        if (!actions.load_car_assists || profile_car == session.car || session.car.empty()) return;
        tell_settings(); // commit a just-changed slider to the OLD car first
        profile_car = session.car;
        const auto a = actions.load_car_assists(profile_car);
        launcher::apply_assists(player, a);
        launcher::apply_assists(player_told, a);
        name_settings();
        dirty();
    }
    Rml::String set_tab = "view", s_mirrors = "basic", s_msaa = "off", s_reflections = "sky", s_abs = "factory", s_tc = "factory";
    Rml::String s_feel = "motion"; // the Wheel tab's haptics shown: "motion" or "stick"
    void name_settings() {
        s_mirrors = launcher::name_of(player.mirrors), s_msaa = launcher::name_of(player.msaa), s_reflections = launcher::name_of(player.reflections);
        s_abs = sim::aid_name(player.aids.abs), s_tc = sim::aid_name(player.aids.traction_control);
    }
    // The header's Assists: the Settings' Assists tab over the screen.
    bool assists_open = false;
    // What each car has of ABS and traction control ("ABS", "TC", "ABS · TC", ""), by folder: read once (its electronics.ini).
    std::map<std::string, std::string> aids_of;
    void tell_settings() { // (the sliders write theirs themselves)
        if (player == player_told) return;
        player_told = player, dirty();
        if (actions.save_car_assists && !profile_car.empty())
            actions.save_car_assists(profile_car, launcher::assists_of(player));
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
    // The layouts of a track of several with no place to start at in their models (no pit box, grid spot nor hot lap
    // start: a drive there starts at the track's origin, SRP's main layout), by track, read on a thread as each track
    // is chosen: left out of its layouts (shown_layouts()), unless every one of them is such.
    std::map<std::string, std::set<std::string>> startless;
    std::string startless_for; // the track being read
    std::future<std::set<std::string>> startless_coming;
    void read_startless();     // for the chosen track, once
    std::vector<const launcher::Layout*> shown_layouts(const launcher::Track& t) const {
        std::vector<const launcher::Layout*> out;
        const auto none = startless.find(t.id);
        for (const launcher::Layout& l : t.layouts)
            if (none == startless.end() || !none->second.contains(l.id)) out.push_back(&l);
        if (out.empty())
            for (const launcher::Layout& l : t.layouts) out.push_back(&l);
        return out;
    }

    // Online (launcher_online.cpp; docs/LAUNCHER.md "Online"): the header's choice; the lobby as set_lobby gave it; the
    // session the player had before joining one (a guest's is the host's); the code typed; the host's settings before
    // its lobby is open, and those last sent.
    Rml::String ol_online = "solo", ol_state = "none", ol_code, ol_error, ol_name, ol_count, ol_go, ol_go_sub, ol_seats_fig;
    Rml::String ol_host_name, ol_typed_line, ol_code_line, ol_track, ol_layout;
    bool ol_host = false, ol_locked = false, ol_go_on = false, ol_in = false, ol_open = false, ol_failed = false, ol_code_wrong = false, ol_has_track = true;
    // The host's Wait for ready (the lobby's "ready" setting): Start only once every guest is; a guest's own Ready.
    bool ol_wait = false, ol_ready = false;
    Rml::String ol_wait_fig = "Off";
    int ol_seats = 4;
    std::optional<net::PlayerStatus> ol_status_sent;
    std::vector<CodeSlot> ol_slots;
    std::vector<Rml::String> ol_keys, ol_faces;
    std::vector<LobbyRow> ol_players;
    LauncherView::Lobby lobby;
    std::optional<Session> solo_session;
    std::string ol_typed, ol_name_seen, ol_name_made;
    std::optional<net::LobbySettings> ol_sent;
    bool bind_online(Rml::DataModelConstructor& c);
    bool online_event(const std::string& name, const std::string& arg); // true: taken
    void describe_online();   // after describe(): the bar and the button online, the lobby's screen
    void track_button();      // a guest's main button for the host's track, when it can be got here (Get track, Installing)
    Rml::String ol_track_get; // the host's track from Steam's catalog: state_of()'s ("" none)
    int ol_track_share = -1;  // its download's share, 0..100 (-1: none)
    void take_lobby(const LauncherView::Lobby& l);
    bool type_code(const SDL_Event& e); // the Join screen's keys; true: taken
    bool online_locks(const std::string& event) const; // a guest's: the host's choices aren't ours to change
    void set_online(const std::string& to);

    // open-ac's update (launcher_update.cpp; docs/UPDATES.md "In the launcher"): the header's item, the Update sheet,
    // Settings' rows.
    LauncherView::Update update;
    Rml::String up_item, up_item_label, up_share = "0%", up_version, up_have, up_size, up_foot, up_line, up_line_icon, up_line_tone;
    Rml::String up_first, up_first_do, up_second, up_second_do, up_progress, up_about, up_about_icon, up_about_tone, up_look, up_channel;
    Rml::String up_channel_label;
    bool up_open = false, up_first_on = true, up_on = false, up_want_open = false; // (want_open: the sheet once an update is offered)
    std::vector<Rml::String> up_notes;
    bool bind_update(Rml::DataModelConstructor& c);
    bool update_event(const std::string& name, const std::string& arg); // true: taken
    void describe_update();
    // The Join screen when the host's open-ac is another version (launcher_online.cpp's describe_online).
    Rml::String ol_line_tone;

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
    std::string car_aids(const launcher::Car& c); // aids_of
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

} // namespace openac::ui
