#include "openac/ui/launcher_view.h"

#include "openac/formats/ac/track.h"
#include "openac/hud/lap_timer.h"
#include "openac/hud/track_map.h"
#include "openac/ui/picture_element.h"
#include "openac/ui/pictures.h"
#include "openac/ui/start_map.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <future>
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
struct Station {
    Rml::String id, label, value, sub;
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

std::string joined(const std::string& a, const std::string& b, const char* between) { return a.empty() ? b : b.empty() ? a : a + between + b; }

const char* screen_name(LauncherView::Screen s) {
    switch (s) {
    case LauncherView::Screen::Car: return "car";
    case LauncherView::Screen::Track: return "track";
    case LauncherView::Screen::Mode: return "mode";
    case LauncherView::Screen::Folder: return "folder";
    case LauncherView::Screen::Starting: return "starting";
    }
    return "";
}

// A layout's line and its places, read on a thread of its own.
struct Ground {
    std::shared_ptr<const hud::TrackMap> map;
    std::vector<ac::TrackPlace> places;
};

Ground read_ground(const std::string& folder, const std::string& layout) {
    Ground g;
    const auto l = ac::track_layout(folder, layout);
    if (!l) return g;
    for (const auto& m : l->models) {
        const auto p = ac::read_track_places(l->root + "/" + m.file);
        g.places.insert(g.places.end(), p.begin(), p.end());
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
    bool headset = false, changed = true, scroll_to_chosen = false;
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
    Rml::String folder, folder_found, progress_line, progress_share = "0%", notice;
    bool folder_usable = false, v_headset = false;
    // What the lists were last made for.
    std::array<Rml::String, 3> cars_for;
    std::array<Rml::String, 2> tracks_for;
    Rml::String folder_for = "\n", content;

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
    void pick_car(const std::string& id);
    void describe();  // the session's texts
    void list_cars();
    void list_tracks();
    void look_at_folder();
    void read_map();
    void set_screen(Screen s) {
        if (s == Screen::Starting && screen != s) back_to = screen;
        screen = s, v_screen = screen_name(s);
        if (s == Screen::Mode) read_map();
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
    c.RegisterArray<std::vector<Card>>(), c.RegisterArray<std::vector<Choice>>(), c.RegisterArray<std::vector<Station>>();
    bool ok = true;
    const std::pair<const char*, Rml::String*> texts[] = {
        {"screen", &v_screen}, {"car_name", &car_name}, {"car_bhp", &car_bhp}, {"car_line", &car_line}, {"car_picture", &car_picture},
        {"skin_name", &skin_name}, {"track_name", &track_name}, {"track_km", &track_km}, {"track_line", &track_line},
        {"track_picture", &track_picture}, {"track_outline", &track_outline}, {"car_id", &car_id}, {"skin_id", &skin_id},
        {"track_id", &track_id}, {"layout_id", &layout_id}, {"weather_id", &weather_id}, {"start_id", &start_id},
        {"session_line", &session_line}, {"car_query", &car_query}, {"track_query", &track_query}, {"kind", &kind}, {"brand", &brand},
        {"country", &country}, {"car_hint", &car_hint}, {"track_hint", &track_hint}, {"clock", &clock}, {"folder", &folder},
        {"folder_found", &folder_found}, {"progress_line", &progress_line}, {"progress_share", &progress_share}, {"notice", &notice}};
    for (const auto& [name, to] : texts) ok &= c.Bind(name, to);
    ok &= c.Bind("cars", &cars) && c.Bind("tracks", &tracks);
    const std::pair<const char*, std::vector<Choice>*> choices[] = {{"skins", &skins}, {"layouts", &layouts}, {"weathers", &weathers},
                                                                    {"starts", &starts}, {"kinds", &kinds}, {"brands", &brands},
                                                                    {"countries", &countries}};
    for (const auto& [name, to] : choices) ok &= c.Bind(name, to);
    ok &= c.Bind("stations", &stations) && c.Bind("time", &time) && c.Bind("car_letters", &car_letters) && c.Bind("track_letters", &track_letters) && c.Bind("folder_usable", &folder_usable) && c.Bind("headset", &v_headset);
    for (const char* name : {"go", "pick_car", "pick_skin", "pick_track", "pick_layout", "pick_weather", "pick_start", "pick_kind", "drive",
                             "cancel", "choose_folder", "use_folder"})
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
    notice.clear();
    if (name == "use_folder") {
        if (folder_usable && actions.use_folder) actions.use_folder(content);
        return;
    }
    if (name == "drive") {
        if (!library.empty() && actions.drive) actions.drive();
        return;
    }
    if (name == "go") {
        for (const Screen s : {Screen::Car, Screen::Track, Screen::Mode, Screen::Folder})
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
    session_line = car_name + " \xC2\xB7 Hot lap \xC2\xB7 " + sky;
    stations = {{"car", "Car", car_name, skin_name}, {"track", "Track", track_name, track_sub}, {"mode", "Mode", "Hot lap", sky}};
    // The places the track has (all of them until they are read).
    starts.clear();
    const Choice all[] = {{"hotlap", "Hot lap start", "A run-up to the line", ""}, {"pits", "Pit box", "An out lap first", ""}, {"grid", "Grid", "Standing, first place", ""}};
    for (const Choice& s : all)
        if (ground.places.empty() || std::any_of(ground.places.begin(), ground.places.end(), [&](const ac::TrackPlace& p) { return p.name == launcher::start_place(s.id); }))
            starts.push_back(s);
    if (screen == Screen::Mode) read_map();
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

void LauncherView::State::look_at_folder() {
    folder_for = folder;
    content = launcher::content_folder(folder);
    int n_cars = 0, n_tracks = 0;
    launcher::count_content(content, n_cars, n_tracks);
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
    s.library = std::move(library), s.session = session, s.ground = {}, s.ground_for.clear();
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
    s.set_screen(s.library.empty() ? Screen::Folder : Screen::Car);
}

const Session& LauncherView::session() const { return s_->session; }

void LauncherView::show(Screen screen) { s_->set_screen(screen); }

void LauncherView::leave_starting() {
    if (s_->screen == Screen::Starting) s_->set_screen(s_->back_to);
}

LauncherView::Screen LauncherView::screen() const { return s_->screen; }

void LauncherView::set_folder(const std::string& path) { s_->folder = path, s_->look_at_folder(); }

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

static Rml::Input::KeyIdentifier key_of(SDL_Keycode k) {
    using namespace Rml::Input;
    if (k >= SDLK_A && k <= SDLK_Z) return KeyIdentifier(KI_A + int(k - SDLK_A));
    switch (k) {
    case SDLK_BACKSPACE: return KI_BACK;
    case SDLK_TAB: return KI_TAB;
    case SDLK_RETURN: return KI_RETURN;
    case SDLK_KP_ENTER: return KI_NUMPADENTER;
    case SDLK_ESCAPE: return KI_ESCAPE;
    case SDLK_SPACE: return KI_SPACE;
    case SDLK_DELETE: return KI_DELETE;
    case SDLK_HOME: return KI_HOME;
    case SDLK_END: return KI_END;
    case SDLK_PAGEUP: return KI_PRIOR;
    case SDLK_PAGEDOWN: return KI_NEXT;
    case SDLK_LEFT: return KI_LEFT;
    case SDLK_RIGHT: return KI_RIGHT;
    case SDLK_UP: return KI_UP;
    case SDLK_DOWN: return KI_DOWN;
    default: return KI_UNKNOWN;
    }
}

void LauncherView::event(const SDL_Event& e, float scale) {
    State& s = *s_;
    Rml::Context* c = s.surface->context();
    const SDL_Keymod m = SDL_GetModState();
    const int mods = (m & SDL_KMOD_CTRL ? Rml::Input::KM_CTRL : 0) | (m & SDL_KMOD_SHIFT ? Rml::Input::KM_SHIFT : 0) |
                     (m & SDL_KMOD_ALT ? Rml::Input::KM_ALT : 0);
    const auto button = [](Uint8 b) { return b == SDL_BUTTON_RIGHT ? 1 : b == SDL_BUTTON_MIDDLE ? 2 : 0; };
    const auto touch = [&] {
        const Rml::Vector2i size = c->GetDimensions();
        return Rml::Touch{Rml::TouchId(e.tfinger.fingerID), {e.tfinger.x * float(size.x), e.tfinger.y * float(size.y)}};
    };
    s.changed = true;
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
        if (!s.touching) c->ProcessMouseMove(int(e.motion.x * scale), int(e.motion.y * scale), mods);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (s.touching) break;
        s.dragging = false;
        c->ProcessMouseMove(int(e.button.x * scale), int(e.button.y * scale), mods);
        c->ProcessMouseButtonDown(button(e.button.button), mods);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (!s.touching) c->ProcessMouseButtonUp(button(e.button.button), mods);
        break;
    case SDL_EVENT_MOUSE_WHEEL: c->ProcessMouseWheel(Rml::Vector2f(e.wheel.x, -e.wheel.y), mods); break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: c->ProcessMouseLeave(); break;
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
    case SDL_EVENT_KEY_DOWN:
        s.dragging = false;
        if (key_of(e.key.key) != Rml::Input::KI_UNKNOWN) c->ProcessKeyDown(key_of(e.key.key), mods);
        if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) c->ProcessTextInput('\n');
        break;
    case SDL_EVENT_KEY_UP:
        if (key_of(e.key.key) != Rml::Input::KI_UNKNOWN) c->ProcessKeyUp(key_of(e.key.key), mods);
        break;
    case SDL_EVENT_TEXT_INPUT: c->ProcessTextInput(Rml::String(e.text.text)); break;
    default: break;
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
    if (s.screen == Screen::Folder && s.folder != s.folder_for) s.look_at_folder();
    if (s.time != s.session.time) s.session.time = s.time, s.describe();
    // As many cards to a row as fit at the least width they read at.
    for (const char* id : {"cars", "tracks"})
        if (Rml::Element* list = s.document->GetElementById(id); list && list->GetClientWidth() > 0) {
            const int columns = std::clamp(int(list->GetClientWidth() / ((s.headset ? 240 : 190) * s.dp)), 1, 8);
            if (columns == s.columns) continue;
            for (int n = 1; n <= 8; ++n) s.document->SetClass("cols-" + std::to_string(n), n == columns);
            s.columns = columns, s.changed = true;
        }
    if (s.scroll_to_chosen && s.columns > 0) {
        c->Update();
        if (Rml::Element* chosen = s.document->QuerySelector("#cars .card.on")) chosen->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        s.scroll_to_chosen = false;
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
