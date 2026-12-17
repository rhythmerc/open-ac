// The launcher's online part (docs/LAUNCHER.md "Online"): Host and Join beside Solo in the header; the Lobby screen
// (its code, its players, its settings) and the Join screen (a code typed); the lobby's card in the bar; a guest's Track
// and Mode the host's, locked. The lobby itself is the app's (net::LobbyStage): this shows it and asks for changes.

#include "openac/launcher/online.h"
#include "openac/update/release.h"
#include "openac/ui/launcher_state.h"

namespace openac::ui {

namespace {

// At most `n` bytes, never half a character.
std::string cut(std::string s, size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n);
}

// A lobby code's characters (the service's: no 0/O, no 1/I), as the keypad has them.
constexpr const char* kCodeLetters = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

bool code_letter(char c) { return c != '\0' && std::strchr(kCodeLetters, c) != nullptr; }

// "K7M2QD" as "K7M-Q2D".
std::string shown_code(const std::string& code) { return code.size() == 6 ? code.substr(0, 3) + "-" + code.substr(3) : code; }

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string initial_of(const std::string& name) { return name.empty() ? "?" : upper(name.substr(0, 1)); }

const LauncherView::Lobby::Player* you_in(const LauncherView::Lobby& l) {
    for (const auto& p : l.players)
        if (p.you) return &p;
    return nullptr;
}

} // namespace

bool LauncherView::State::bind_online(Rml::DataModelConstructor& c) {
    if (auto h = c.RegisterStruct<CodeSlot>()) h.RegisterMember("letter", &CodeSlot::letter), h.RegisterMember("current", &CodeSlot::current);
    if (auto h = c.RegisterStruct<LobbyRow>())
        h.RegisterMember("initial", &LobbyRow::initial), h.RegisterMember("name", &LobbyRow::name), h.RegisterMember("line", &LobbyRow::line),
            h.RegisterMember("host", &LobbyRow::host), h.RegisterMember("you", &LobbyRow::you), h.RegisterMember("open", &LobbyRow::open);
    c.RegisterArray<std::vector<CodeSlot>>(), c.RegisterArray<std::vector<LobbyRow>>();
    for (const char* k = kCodeLetters; *k; ++k) ol_keys.push_back(std::string(1, *k));
    bool ok = true;
    for (const auto& [name, to] : {std::pair{"ol_online", &ol_online}, std::pair{"ol_state", &ol_state}, std::pair{"ol_code", &ol_code},
                                   std::pair{"ol_error", &ol_error}, std::pair{"ol_name", &ol_name}, std::pair{"ol_count", &ol_count},
                                   std::pair{"ol_go", &ol_go}, std::pair{"ol_go_sub", &ol_go_sub}, std::pair{"ol_seats_fig", &ol_seats_fig},
                                   std::pair{"ol_host_name", &ol_host_name}, std::pair{"ol_typed_line", &ol_typed_line},
                                   std::pair{"ol_code_line", &ol_code_line}, std::pair{"ol_track", &ol_track}, std::pair{"ol_layout", &ol_layout}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"ol_host", &ol_host}, std::pair{"ol_locked", &ol_locked}, std::pair{"ol_go_on", &ol_go_on},
                                   std::pair{"ol_in", &ol_in}, std::pair{"ol_open", &ol_open}, std::pair{"ol_failed", &ol_failed}, std::pair{"ol_code_wrong", &ol_code_wrong},
                                   std::pair{"ol_has_track", &ol_has_track}})
        ok &= c.Bind(name, to);
    ok &= c.Bind("ol_slots", &ol_slots) && c.Bind("ol_keys", &ol_keys) && c.Bind("ol_faces", &ol_faces) && c.Bind("ol_players", &ol_players);
    return ok;
}

void LauncherView::State::set_online(const std::string& to) {
    if (to == ol_online || ol_in) return; // (in a lobby: left first, with Leave or Close)
    ol_online = to;
    if (to == "host") {
        if (session.mode == "hotlap") session.mode = "freeroam"; // (online: free roam or a race)
        set_screen(Screen::Lobby);
    } else if (to == "join") {
        ol_typed.clear(), ol_failed = false, ol_error.clear();
        set_screen(Screen::Join);
    } else {
        set_screen(session_screen);
    }
}

bool LauncherView::State::online_locks(const std::string& e) const {
    if (!ol_locked) return false;
    static const char* const kHosts[] = {"pick_track", "pick_layout", "pick_weather", "pick_start", "pick_mode", "pick_fill", "less", "more",
                                         "press_place", "pick_opponent", "pick_traffic_fill", "pick_density", "press_traffic",
                                         "toggle_traffic", "pick_look", "pick_pace"};
    for (const char* h : kHosts)
        if (e == h) return true;
    return false;
}

bool LauncherView::State::online_event(const std::string& name, const std::string& arg) {
    if (name == "go" && (arg == "solo" || arg == "host" || arg == "join")) {
        set_online(arg);
        return true;
    }
    if (name == "go" && arg == "lobby") {
        set_screen(Screen::Lobby);
        return true;
    }
    if (name.rfind("ol_", 0) != 0) return false;
    using S = LauncherView::Lobby::State;
    if (name == "ol_key") {
        if (ol_typed.size() < 6 && lobby.state != S::Joining) ol_typed += arg, ol_failed = false;
    } else if (name == "ol_delete") {
        if (!ol_typed.empty() && lobby.state != S::Joining) ol_typed.pop_back(), ol_failed = false;
    } else if (name == "ol_paste") {
        if (char* text = SDL_GetClipboardText()) {
            std::string got;
            for (const char* c = text; *c && got.size() < 6; ++c)
                if (const char u = char(std::toupper(static_cast<unsigned char>(*c))); code_letter(u)) got += u;
            SDL_free(text);
            if (!got.empty() && lobby.state != S::Joining) ol_typed = got, ol_failed = false;
        }
    } else if (name == "ol_copy") {
        SDL_SetClipboardText(shown_code(lobby.code).c_str());
    } else if (name == "ol_seats") {
        const int taken = std::max(int(lobby.players.size()), 2);
        ol_seats = std::clamp(ol_seats + (arg == "-" ? -1 : 1), taken, 8);
    } else if (name == "ol_end") {
        if (actions.end_lobby) actions.end_lobby();
    } else if (name == "ol_go") {
        if (!ol_go_on) return true;
        if (ol_online == "join" && !ol_in && ol_go == "Update") { // the lobby is on a newer open-ac: ours updated first
            if (update.state != LauncherView::Update::State::None) up_open = true;
            else if (actions.update_look) actions.update_look(), up_want_open = true;
        } else if (ol_online == "join" && !ol_in) {
            if (actions.join_lobby) actions.join_lobby(ol_typed);
        } else if (ol_host && lobby.state == S::None) {
            ol_sent = launcher::lobby_settings_of(session, ol_seats, ol_name);
            if (actions.open_lobby) actions.open_lobby(*ol_sent);
            set_screen(Screen::Lobby);
        } else if (ol_host && lobby.state == S::Open) {
            if (actions.start_lobby) actions.start_lobby();
        }
    } else {
        return false;
    }
    describe();
    return true;
}

void LauncherView::State::take_lobby(const LauncherView::Lobby& l) {
    using S = LauncherView::Lobby::State;
    const bool was_in = ol_in;
    lobby = l;
    ol_in = l.state == S::Open || l.state == S::Joined || l.state == S::Starting;
    if (l.state == S::Opening || ol_in) ol_online = l.host ? "host" : "join";
    // A guest's session is the host's (its car its own); the player's own back once out of the lobby.
    if (!l.host && ol_in) {
        if (!solo_session) solo_session = session;
        Session s = session;
        launcher::take_lobby_settings(s, l.settings);
        session = s;
        if (!was_in) set_screen(Screen::Lobby);
    } else if (!ol_in && solo_session) {
        const std::string car = session.car, skin = session.skin;
        session = *solo_session, solo_session.reset();
        session.car = car, session.skin = skin; // (the car picked in the lobby kept)
    }
    if (!l.host && l.state == S::Failed) { // (not joined, or the lobby gone): the code again
        ol_failed = !ol_typed.empty(), ol_error = l.error;
        if (screen == Screen::Lobby || screen == Screen::Track || screen == Screen::Mode) set_screen(Screen::Join);
    }
    if (l.host && was_in && !ol_in) ol_sent.reset();
    describe();
}

bool LauncherView::State::type_code(const SDL_Event& e) {
    if (screen != Screen::Join || ol_in || e.type != SDL_EVENT_KEY_DOWN) return false;
    const SDL_Keycode k = e.key.key;
    if ((e.key.mod & SDL_KMOD_CTRL) && k == SDLK_V) return online_event("ol_paste", ""), true;
    if (k == SDLK_BACKSPACE) return online_event("ol_delete", ""), true;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) return online_event("ol_go", ""), true;
    const char c = k >= SDLK_A && k <= SDLK_Z ? char('A' + (k - SDLK_A)) : k >= SDLK_0 && k <= SDLK_9 ? char('0' + (k - SDLK_0)) : '\0';
    if (code_letter(c)) return online_event("ol_key", std::string(1, c)), true;
    return false;
}

void LauncherView::State::describe_online() {
    using S = LauncherView::Lobby::State;
    ol_host = ol_online == "host";
    ol_locked = ol_online == "join" && ol_in;
    ol_state = lobby.state == S::None       ? "none"
               : lobby.state == S::Opening  ? "opening"
               : lobby.state == S::Open     ? "open"
               : lobby.state == S::Joining  ? "joining"
               : lobby.state == S::Joined   ? "joined"
               : lobby.state == S::Starting ? "starting"
                                            : "failed";
    ol_open = ol_in || lobby.state == S::Opening;
    ol_code = shown_code(lobby.code);
    // The code's slots: the host's before the lobby is open (empty), the Join screen's as typed.
    ol_slots.clear();
    const std::string letters = ol_online == "join" && !ol_in ? ol_typed : ol_in ? lobby.code : std::string();
    for (size_t i = 0; i < 6; ++i)
        ol_slots.push_back({i < letters.size() ? std::string(1, letters[i]) : std::string(),
                            ol_online == "join" && !ol_in && i == letters.size() && lobby.state != S::Joining});
    ol_typed_line = lobby.state == S::Joining ? "Joining" : ol_failed ? ol_error : "";
    ol_line_tone = ol_failed ? "danger" : "";
    // A lobby on another open-ac (docs/UPDATES.md "Lobbies"): a newer one is joined once ours is updated; an older one
    // not at all.
    const bool other = ol_failed && lobby.state == S::Failed && lobby.other_version;
    const update::Version theirs = update::Version::parse(lobby.host_version), ours = update::Version::parse(OPENAC_VERSION);
    ol_code_wrong = ol_failed && !other; // (the code was right: the version is the other's)
    const bool newer = other && theirs.valid && ours.valid && theirs > ours && update.on; // (updated here: the Quest's app, the Manager)
    if (other) {
        ol_typed_line = newer ? "Lobby on open-ac " + lobby.host_version
                        : lobby.host_version.empty() || (theirs.valid && ours.valid && theirs < ours) ? "Lobby on an older open-ac"
                                                     : "Lobby on open-ac " + lobby.host_version + " \xC2\xB7 you have " OPENAC_VERSION;
        ol_line_tone = newer ? "caution" : "danger";
    }
    if (ol_online == "solo") {
        modes = {{"hotlap", "Hot lap", "Alone, on the clock", ""}, {"race", "Race", "AI grid, laps", ""}, {"freeroam", "Free roam", "Open roads, traffic", ""}};
        return;
    }
    modes = {{"freeroam", "Free roam", "Open roads, traffic", ""}, {"race", "Race", "AI grid, laps", ""}};

    // The players: everyone in the lobby, then its open seats; before it is open, the host alone.
    const LauncherView::Lobby::Player* you = you_in(lobby);
    const std::string your_name = you ? you->name : "You";
    // (the made-up name follows ours until the host writes another; at most 20 characters, the service's)
    if (ol_host && (ol_name.empty() || ol_name == ol_name_made)) ol_name = ol_name_made = cut(your_name + "'s lobby", 20);
    if (!ol_host && ol_in) ol_name = lobby.settings.name;
    const int seats = ol_host ? ol_seats : lobby.settings.seats;
    ol_seats_fig = std::to_string(seats);
    ol_players.clear(), ol_faces.clear();
    std::vector<LauncherView::Lobby::Player> in = lobby.players;
    if (in.empty()) in.push_back({your_name, "", ol_host, true});
    for (const auto& p : in) {
        LobbyRow r{initial_of(p.name), p.name, "", p.host, p.you, false};
        if (p.you) r.line = car_name;
        ol_players.push_back(r), ol_faces.push_back(initial_of(p.name));
        if (p.host) ol_host_name = p.name;
    }
    for (int i = int(in.size()); i < seats; ++i) ol_players.push_back({"", "Open seat", "", false, false, true});
    ol_count = std::to_string(in.size()) + " of " + std::to_string(seats);
    ol_code_line = ol_host ? "Private \xC2\xB7 " + std::to_string(seats) + " seats" : lobby.settings.name;
    ol_track = lobby.settings.track, ol_layout = "";
    if (const launcher::Layout* l = layout()) ol_layout = l->name;

    // The bar: the lobby's card beside the session's; a guest's Track and Mode locked; before joining, the car alone.
    if (ol_online == "join" && !ol_in) {
        stations.resize(1);
    } else {
        if (ol_locked) stations[1].locked = stations[2].locked = true;
        const std::string sub = ol_host ? "Private \xC2\xB7 " + std::to_string(seats) + " seats" : lobby.settings.name;
        stations.push_back({"lobby", "Lobby", ol_in ? ol_count : lobby.state == S::Opening ? "Opening" : "Not open", sub, false});
    }
    // A guest without the host's track can't drive it (Steam's and mods' arrive with the next steps).
    ol_has_track = !ol_locked || (track() && track()->here);

    // The button: Open lobby, then Start once someone has joined; Join once six characters are in; a guest waits for the
    // host.
    ol_go_on = false, ol_go_sub.clear();
    if (ol_online == "join" && !ol_in) {
        ol_go = lobby.state == S::Joining ? "Joining" : "Join";
        ol_go_on = ol_typed.size() == 6 && lobby.state != S::Joining && !other;
        if (newer) {
            ol_go = "Update", ol_go_on = true;
            ol_go_sub = "to " + lobby.host_version + (update.state != LauncherView::Update::State::None && update.size ? " \xC2\xB7 " + std::to_string((update.size + (1 << 19)) >> 20) + " MB" : "");
        }
    } else if (ol_host) {
        if (lobby.state == S::None || lobby.state == S::Failed) ol_go = "Open lobby", ol_go_on = drive_mode == "drive";
        else if (lobby.state == S::Opening) ol_go = "Opening";
        else if (lobby.state == S::Starting) ol_go = "Starting";
        else {
            ol_go = "Start", ol_go_on = in.size() >= 2 && drive_mode == "drive";
            if (in.size() < 2) ol_go_sub = "Waiting for players";
        }
    } else {
        ol_go = lobby.state == S::Starting ? "Starting" : "Waiting";
        ol_go_sub = lobby.state == S::Starting ? "" : "for " + ol_host_name;
        if (!ol_has_track) ol_go_sub = "You don't have this track";
    }

    // The host's settings to the service as they change (the session's, the lobby's name, its seats).
    if (ol_host && lobby.state == S::Open) {
        const net::LobbySettings now = launcher::lobby_settings_of(session, ol_seats, ol_name);
        const auto same = [](const net::LobbySettings& a, const net::LobbySettings& b) {
            return a.seats == b.seats && a.mode == b.mode && a.track == b.track && a.layout == b.layout && a.name == b.name &&
                   a.extra.write() == b.extra.write();
        };
        if (!ol_sent) ol_sent = lobby.settings;
        if (!same(now, *ol_sent)) {
            ol_sent = now;
            if (actions.lobby_settings) actions.lobby_settings(now);
        }
    }
    ol_name_seen = ol_name;
}

void LauncherView::set_lobby(const Lobby& lobby) { s_->take_lobby(lobby); }

std::string LauncherView::online() const { return s_->ol_online; }

void LauncherView::go_online(const std::string& to) { s_->set_online(to); }

} // namespace openac::ui
