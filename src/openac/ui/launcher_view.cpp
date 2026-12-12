#include "openac/ui/launcher_view.h"

#include "openac/formats/ac/track.h"
#include "openac/hud/lap_timer.h"
#include "openac/hud/track_map.h"
#include "openac/formats/traffic_lanes.h"
#include "openac/stream/track_pack.h"
#include "openac/traffic/traffic.h"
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
struct Card {
    Rml::String id, name, meta, picture, outline;
    bool operator==(const Card&) const = default;
};
struct Choice {
    Rml::String id, name, note, picture;
    bool operator==(const Choice&) const = default;
};
struct Place { // on the grid
    Rml::String number, name, livery;
    bool player = false, right = false; // right: the second of its row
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
    if (const auto lanes = read_traffic_lanes(l->traffic_dirs())) {
        double metres = 0;
        for (const TrafficLanes::Lane& lane : lanes->lanes)
            for (size_t i = 1; i < lane.points.size(); ++i) {
                const auto& a = lane.points[i - 1].position;
                const auto& b = lane.points[i].position;
                metres += std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
            }
        g.lanes = !lanes->lanes.empty();
        g.lanes_line = count_of(int(lanes->lanes.size()), "lane", "lanes") + ", " + std::to_string(int(std::lround(metres / 1000))) + " km";
        if (!lanes->author.empty()) g.lanes_line = "Lanes by " + lanes->author + " \xC2\xB7 " + g.lanes_line;
    }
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
    Rml::String mode, lead, fill, grid_count, grid_line, grid_query, choosing_title, chosen_id;
    std::vector<Choice> modes{{"hotlap", "Hot lap", "", ""}, {"race", "Race", "", ""}, {"freeroam", "Free roam", "", ""}};
    // Free roam: the traffic's cars as they will be, and (choosing them) every car.
    Rml::String traffic_fill, traffic_density, traffic_query, lanes_line;
    std::vector<Choice> traffic_fills{{"default", "Default", "", ""}, {"chosen", "Choose cars", "", ""}};
    std::vector<Choice> traffic_densities{{"light", "Light", "", ""}, {"normal", "Normal", "", ""}, {"heavy", "Heavy", "", ""}};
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
    Rml::String folder, folder_name, folder_found, progress_line, progress_share = "0%", notice, library_line;
    bool folder_usable = false, v_headset = false, base_files = true;
    // What the lists were last made for.
    std::array<Rml::String, 3> cars_for;
    std::array<Rml::String, 2> tracks_for;
    Rml::String folder_for = "\n", content;

    // The headset on a PC's cable (set_headset).
    bool hs_on = false, base_here = false;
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
        choosing = -1;
        if (s == Screen::Mode) read_map(), scroll_to_you = true;
        describe();
    }
};

bool LauncherView::State::bind() {
    Rml::DataModelConstructor c = surface->context()->CreateDataModel("launcher");
    if (!c) return false;
    if (auto h = c.RegisterStruct<Card>())
        h.RegisterMember("id", &Card::id), h.RegisterMember("name", &Card::name), h.RegisterMember("meta", &Card::meta),
            h.RegisterMember("picture", &Card::picture), h.RegisterMember("outline", &Card::outline);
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
    c.RegisterArray<std::vector<Card>>(), c.RegisterArray<std::vector<Choice>>(), c.RegisterArray<std::vector<Station>>();
    c.RegisterArray<std::vector<HsCard>>();
    bool ok = true;
    const std::pair<const char*, Rml::String*> texts[] = {
        {"screen", &v_screen}, {"car_name", &car_name}, {"car_bhp", &car_bhp}, {"car_line", &car_line}, {"car_picture", &car_picture},
        {"skin_name", &skin_name}, {"track_name", &track_name}, {"track_km", &track_km}, {"track_line", &track_line},
        {"track_picture", &track_picture}, {"track_outline", &track_outline}, {"car_id", &car_id}, {"skin_id", &skin_id},
        {"track_id", &track_id}, {"layout_id", &layout_id}, {"weather_id", &weather_id}, {"start_id", &start_id},
        {"session_line", &session_line}, {"car_query", &car_query}, {"track_query", &track_query}, {"kind", &kind}, {"brand", &brand},
        {"country", &country}, {"car_hint", &car_hint}, {"track_hint", &track_hint}, {"clock", &clock}, {"folder", &folder}, {"folder_name", &folder_name},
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
        {"mode", &mode}, {"lead", &lead}, {"fill", &fill}, {"grid_count", &grid_count}, {"grid_line", &grid_line}, {"grid_query", &grid_query},
        {"choosing_title", &choosing_title}, {"chosen_id", &chosen_id}, {"traffic_fill", &traffic_fill}, {"traffic_density", &traffic_density}, {"lanes_line", &lanes_line},
        {"traffic_query", &traffic_query}};
    for (const auto& [name, to] : texts) ok &= c.Bind(name, to);
    ok &= c.Bind("cars", &cars) && c.Bind("tracks", &tracks) && c.Bind("hs_items", &hs_items);
    for (const auto& [name, to] : {std::pair{"hs_on", &hs_on}, std::pair{"hs_sending", &hs_sending}, std::pair{"hs_counting", &hs_counting},
                                   std::pair{"hs_can_send", &hs_can_send}, std::pair{"hs_too_much", &hs_too_much}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"hs_n_all", &hs_n_all}, std::pair{"hs_n_on", &hs_n_on}, std::pair{"hs_n_pc", &hs_n_pc},
                                   std::pair{"hs_n_risk", &hs_n_risk}, std::pair{"hs_pc_cars", &hs_pc_cars}, std::pair{"hs_pc_tracks", &hs_pc_tracks}})
        ok &= c.Bind(name, to);
    const std::pair<const char*, std::vector<Choice>*> choices[] = {{"skins", &skins}, {"layouts", &layouts}, {"weathers", &weathers},
                                                                    {"starts", &starts}, {"kinds", &kinds}, {"brands", &brands},
                                                                    {"countries", &countries}, {"modes", &modes}, {"fills", &fills},
                                                                    {"grid_cars", &grid_cars}};
    for (const auto& [name, to] : choices) ok &= c.Bind(name, to);
    ok &= c.Bind("steppers", &steppers) && c.Bind("places", &places) && c.Bind("choosing", &choosing);
    ok &= c.Bind("traffic_densities", &traffic_densities) && c.Bind("traffic_fills", &traffic_fills) && c.Bind("traffic_cards", &traffic_cards) && c.Bind("traffic_list", &traffic_list);
    ok &= c.Bind("traffic_choosing", &traffic_choosing) && c.Bind("traffic_lanes", &traffic_lanes);
    ok &= c.Bind("stations", &stations) && c.Bind("time", &time) && c.Bind("car_letters", &car_letters) && c.Bind("track_letters", &track_letters) && c.Bind("folder_usable", &folder_usable) && c.Bind("headset", &v_headset) && c.Bind("base_files", &base_files);
    for (const char* name : {"go", "pick_car", "pick_skin", "pick_track", "pick_layout", "pick_weather", "pick_start", "pick_kind", "drive",
                             "cancel", "choose_folder", "use_folder", "look_again", "hs_pick", "hs_tab", "hs_which", "hs_send", "send_base",
                             "try_again", "back", "pick_mode", "pick_fill", "less", "more", "press_place", "pick_opponent", "to_grid",
                             "pick_traffic_fill", "pick_density", "press_traffic", "toggle_traffic", "to_traffic"})
        ok &= c.BindEventCallback(name, [this, name = std::string(name)](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
            if (!dragging) event(name, args);
        });
    model = c.GetModelHandle();
    return ok;
}

void LauncherView::State::event(const std::string& name, const Rml::VariantList& args) {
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
    if (name == "back") {
        set_screen(library.empty() ? Screen::Folder : session_screen);
        return;
    }
    notice.clear();
    if (name == "use_folder") {
        if (folder_usable && actions.use_folder) actions.use_folder(content);
        return;
    }
    if (name == "drive") {
        if (!base_files) set_screen(Screen::GameFiles); // "Finish on your PC"
        else if (!library.empty() && actions.drive) actions.drive();
        return;
    }
    if (name == "go") {
        for (const Screen s : {Screen::Car, Screen::Track, Screen::Mode, Screen::Folder, Screen::GameFiles, Screen::Headset})
            if (arg == screen_name(s)) set_screen(s);
        return;
    }
    if (name == "pick_car") pick_car(arg);
    else if (name == "pick_skin") session.skin = arg;
    else if (name == "pick_track" && arg != session.track) {
        session.track = arg;
        if (const launcher::Track* t = track()) session.layout = t->layouts.front().id;
    } else if (name == "pick_layout") session.layout = arg;
    else if (name == "pick_weather") session.weather = arg;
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
    const std::string sky = joined(weather, clock, ", ");
    if (session.mode == "race" || session.mode == "freeroam") read_map(); // (how many places there are; the lanes)
    line_up();
    const std::string race = count_of(session.laps, "lap", "laps") + ", " + count_of(int(grid.size()), "car", "cars");
    const bool roam = session.mode == "freeroam";
    const std::string traffic = session.traffic > 0 && traffic_lanes ? std::to_string(session.traffic) + " traffic" : "No traffic";
    const std::string mode_name = roam ? "Free roam" : grid.empty() ? "Hot lap" : "Race";
    session_line = car_name + " \xC2\xB7 " + (roam ? "Free roam, " + traffic : grid.empty() ? "Hot lap" : "Race, " + race) + " \xC2\xB7 " + sky;
    stations = {{"car", "Car", car_name, skin_name}, {"track", "Track", track_name, track_sub},
                {"mode", "Mode", mode_name, roam ? traffic + ", " + sky : grid.empty() ? sky : race}};
    // The places the track has (all of them until they are read).
    starts.clear();
    const Choice all[] = {{"hotlap", "Hot lap start", "A run-up to the line", ""}, {"pits", "Pit box", "An out lap first", ""}, {"grid", "Grid", "Standing, first place", ""}};
    for (const Choice& s : all)
        if (ground.places.empty() || std::any_of(ground.places.begin(), ground.places.end(), [&](const ac::TrackPlace& p) { return p.name == launcher::start_place(s.id); }))
            starts.push_back(s);
    if (screen == Screen::Mode) read_map();
    dirty();
}

void LauncherView::State::line_up() {
    mode = session.mode, fill = session.fill;
    lead = mode == "race" ? "A full grid, a set number of laps." : mode == "freeroam" ? "Open roads, no clock, with traffic." : "Alone on the track, against the clock.";
    grid.clear(), places.clear(), steppers.clear(), traffic_cards.clear();
    if (mode == "freeroam") {
        traffic_fill = session.traffic_fill, traffic_density = session.traffic_density;
        const bool known = ground_for == session.track + "/" + session.layout && !ground_coming.valid();
        traffic_lanes = !known || ground.lanes, lanes_line = known ? ground.lanes_line : ""; // (until it is known: lanes)
        steppers = {{"traffic", "Cars at once", session.traffic > 0 ? std::to_string(session.traffic) : "Off", session.traffic <= 0,
                     session.traffic >= Session::kMostTraffic}};
        for (const std::string& id : traffic_kinds())
            if (const launcher::Car* c = library.car(id))
                traffic_cards.push_back({c->id, c->name, joined(c->kind, c->bhp > 0 ? std::to_string(c->bhp) + " bhp" : "", " \xC2\xB7 "), c->picture, true});
        return;
    }
    if (mode != "race") return;
    const Session s = fitted();
    const int most = grid_places();
    grid = launcher::race_grid(s, library, [&](const std::string& car) -> std::vector<std::string> {
        const auto [it, fresh] = skins_of.try_emplace(car);
        if (fresh) it->second = launcher::skin_ids(library.car_folder(car));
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
    if (what == "traffic") {
        session.traffic = std::clamp(session.traffic + by * Session::kTrafficStep, 0, Session::kMostTraffic);
        return;
    }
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
    for (const launcher::Car& c : library.cars)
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
    cars_for = {car_query, kind, brand};
    cars.clear();
    for (const launcher::Car& c : library.cars) {
        if (kind != "all" && c.kind != kind) continue;
        if (brand != "all" && c.brand != brand) continue;
        if (!matches(c.name + " " + c.brand, car_query)) continue;
        cars.push_back({c.id, c.name, joined(c.kind, c.bhp > 0 ? std::to_string(c.bhp) + " bhp" : "", " \xC2\xB7 "), c.picture, ""});
    }
    dirty();
}

void LauncherView::State::list_tracks() {
    tracks_for = {track_query, country};
    tracks.clear();
    for (const launcher::Track& t : library.tracks) {
        if (country != "all" && t.country != country) continue;
        std::string words = t.name + " " + t.country + " " + t.id;
        for (const launcher::Layout& l : t.layouts) words += " " + l.name;
        if (!matches(words, track_query)) continue;
        const launcher::Layout& l = t.layouts.front();
        tracks.push_back({t.id, t.name, t.layouts.size() > 1 ? count_of(int(t.layouts.size()), "layout", "layouts") : l.length > 0 ? kilometres(l.length) + " km" : "",
                          l.picture, l.outline});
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

LauncherView::LauncherView() : s_(std::make_unique<State>()) {}

LauncherView::~LauncherView() {
    if (s_->ground_coming.valid()) s_->ground_coming.wait();
}

std::unique_ptr<LauncherView> LauncherView::create(SDL_Renderer* renderer, int width, int height, float dp, bool headset, Actions actions) {
    if (!start()) return nullptr;
    PictureElement::register_element(), StartMapElement::register_element();
    std::unique_ptr<LauncherView> v(new LauncherView);
    State& s = *v->s_;
    s.actions = std::move(actions), s.headset = s.v_headset = headset;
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
    s.library = std::move(library), s.session = session, s.ground = {}, s.ground_for.clear(), s.skins_of.clear();
    launcher::settle(s.session, s.library);
    s.weathers.clear(), s.skins.clear(), s.kinds.clear(), s.brands.clear(), s.countries.clear();
    for (const launcher::Weather& w : s.library.weathers) s.weathers.push_back({w.id, w.name, "", ""});
    std::set<std::string> kinds, brands, countries;
    for (const launcher::Car& c : s.library.cars) kinds.insert(c.kind), brands.insert(c.brand);
    for (const launcher::Track& t : s.library.tracks) countries.insert(t.country);
    kinds.erase(""), brands.erase(""), countries.erase("");
    s.kinds.push_back({"all", "All", "", ""}), s.brands.push_back({"all", "All brands", "", ""}), s.countries.push_back({"all", "All countries", "", ""});
    for (const char* k : {"Street", "Race"}) // (mods' other classes: under All)
        if (kinds.size() > 1 && kinds.count(k)) s.kinds.push_back({k, k, "", ""});
    for (const std::string& b : brands) s.brands.push_back({b, b, "", ""});
    for (const std::string& c : countries) s.countries.push_back({c, c, "", ""});
    s.kind = s.brand = s.country = "all", s.car_query.clear(), s.track_query.clear();
    s.car_hint = "Search " + count_of(int(s.library.cars.size()), "car", "cars");
    s.track_hint = "Search " + count_of(int(s.library.tracks.size()), "track", "tracks");
    if (!s.session.car.empty()) s.pick_car(s.session.car);
    s.list_cars(), s.list_tracks();
    s.scroll_to_chosen = true;
    s.library_line = "Your " + count_of(int(s.library.cars.size()), "car", "cars") + " and " +
                     count_of(int(s.library.tracks.size()), "track", "tracks") +
                     " are here. To drive them, open-ac also needs Assetto Corsa's base files.";
    s.set_screen(!s.library.empty()                       ? (s.base_files ? Screen::Car : Screen::GameFiles)
                 : s.headset && !s.session.folder.empty() ? Screen::Empty
                                                          : Screen::Folder);
}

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
    s.base_files = there, s.dirty();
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
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (s.touching) break;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) s.dragging = false;
        window_input(*c, e, scale);
        break;
    case SDL_EVENT_FINGER_DOWN:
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
    if (s.cars_for != std::array<Rml::String, 3>{s.car_query, s.kind, s.brand}) s.list_cars();
    if (s.tracks_for != std::array<Rml::String, 2>{s.track_query, s.country}) s.list_tracks();
    if (s.hs_on && s.hs_items_for != std::array<Rml::String, 3>{s.hs_tab, s.hs_which, s.hs_query}) s.list_headset();
    if (s.choosing >= 0 && s.grid_cars_for != s.grid_query) s.list_grid_cars();
    if (s.traffic_choosing && s.traffic_list_for != s.traffic_query) s.list_traffic_cars();
    if (s.screen == Screen::Folder && s.folder != s.folder_for) s.look_at_folder();
    if (s.time != s.session.time) s.session.time = s.time, s.describe();
    // As many cards to a row as fit at the least width they read at.
    for (const char* id : {"cars", "tracks", "hs-items"})
        if (Rml::Element* list = s.document->GetElementById(id); list && list->GetClientWidth() > 0) {
            const float least = std::string(id) == "hs-items" ? 260 : s.headset ? 240 : 190;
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

} // namespace openac::ui
