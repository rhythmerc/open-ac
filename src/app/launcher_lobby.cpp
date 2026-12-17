#include "launcher_lobby.h"

#include "openac_version.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace openac::app {

namespace {

using Lobby = ui::LauncherView::Lobby;

// Closed or left on a thread of its own (the service may take a while to answer): the launcher goes on meanwhile.
void let_go(std::unique_ptr<net::LobbyStage> stage) {
    if (stage) std::thread([s = std::move(stage)]() mutable { s.reset(); }).detach();
}

} // namespace

LauncherLobby::LauncherLobby(std::string url, std::string name, std::string identity)
    : url_(std::move(url)), name_(std::move(name)), identity_(std::move(identity)) {
    if (url_.empty())
        if (const char* u = std::getenv("OPENAC_LOBBY_URL")) url_ = u;
    lobby_.players = {{name_, "", false, true}};
}

LauncherLobby::~LauncherLobby() {
    if (coming_.valid()) coming_.wait(), stage_ = coming_.get();
    stage_.reset(); // (closed or left, unless handed to a drive)
}

void LauncherLobby::set_name(const std::string& name) {
    name_ = name;
    for (Lobby::Player& p : lobby_.players)
        if (p.you) p.name = name; // (in a lobby already: the others see the old one until the next)
}

void LauncherLobby::open(const net::LobbySettings& settings) {
    if (stage_ || coming_.valid()) return;
    net::LobbyStageOptions o;
    o.lobby_url = url_.empty() ? net::kLobbyUrl : url_, o.identity_file = identity_, o.name = name_;
    o.host = true, o.settings = settings;
    error_box_ = std::make_shared<std::string>();
    coming_ = std::async(std::launch::async, [o, box = error_box_] { return net::LobbyStage::open(o, box.get()); });
    lobby_ = {}, lobby_.state = Lobby::State::Opening, lobby_.host = true, lobby_.settings = settings;
    lobby_.players = {{name_, "", true, true}};
    changed_ = true, handed_ = false;
}

void LauncherLobby::join(const std::string& code) {
    if (stage_ || coming_.valid()) return;
    net::LobbyStageOptions o;
    o.lobby_url = url_.empty() ? net::kLobbyUrl : url_, o.identity_file = identity_, o.name = name_;
    o.code = code;
    error_box_ = std::make_shared<std::string>();
    coming_ = std::async(std::launch::async, [o, box = error_box_] { return net::LobbyStage::open(o, box.get()); });
    lobby_ = {}, lobby_.state = Lobby::State::Joining, lobby_.code = code;
    lobby_.players = {{name_, "", false, true}};
    changed_ = true, handed_ = false;
}

void LauncherLobby::end() {
    if (coming_.valid()) // (still opening: let go of it once it is)
        std::thread([f = std::move(coming_)]() mutable { f.get().reset(); }).detach();
    let_go(std::move(stage_));
    lobby_ = {}, lobby_.players = {{name_, "", false, true}};
    seen_ = -1, changed_ = true, handed_ = false, drive_args_.clear();
}

void LauncherLobby::start() {
    if (stage_ && stage_->host() && lobby_.state == Lobby::State::Open) stage_->start(), lobby_.state = Lobby::State::Starting, changed_ = true;
}

void LauncherLobby::set_settings(const net::LobbySettings& settings) {
    if (stage_ && stage_->host()) stage_->set_settings(settings);
}

bool LauncherLobby::poll() {
    if (coming_.valid() && coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const bool host = lobby_.host;
        stage_ = coming_.get();
        if (!stage_) {
            const std::string code = lobby_.code;
            lobby_ = {}, lobby_.state = Lobby::State::Failed, lobby_.host = host, lobby_.code = code;
            lobby_.error = error_box_ && !error_box_->empty() ? *error_box_ : "Can't reach the lobby service";
            // (what the connection said is for the log, not the line under the code)
            if (lobby_.error.rfind("Can't reach", 0) == 0) std::fprintf(stderr, "%s\n", lobby_.error.c_str()), lobby_.error = "Can't reach the lobby service";
            lobby_.players = {{name_, "", host, true}};
            changed_ = true;
        }
        seen_ = -1;
    }
    if (stage_ && !handed_) {
        const net::LobbyStage::View v = stage_->view();
        if (v.version != seen_) {
            seen_ = v.version;
            const bool host = stage_->host();
            if (!v.gone.empty()) {
                let_go(std::move(stage_));
                lobby_ = {}, lobby_.state = Lobby::State::Failed, lobby_.host = host, lobby_.error = v.gone;
                lobby_.players = {{name_, "", host, true}};
                return changed_ = false, true;
            }
            // A guest of a host on another open-ac leaves at once (docs/UPDATES.md "Lobbies"): their drives would not
            // understand each other. A host too old to say its version is another one.
            if (!host && v.settings.extra["ver"].as_string() != OPENAC_VERSION) {
                const std::string theirs = v.settings.extra["ver"].as_string();
                let_go(std::move(stage_));
                lobby_ = {}, lobby_.state = Lobby::State::Failed, lobby_.code = v.code, lobby_.other_version = true, lobby_.host_version = theirs;
                lobby_.error = theirs.empty() ? "Lobby on an older open-ac" : "Lobby on open-ac " + theirs;
                lobby_.players = {{name_, "", false, true}};
                std::fprintf(stderr, "lobby %s: the host has open-ac %s, we %s\n", v.code.c_str(), theirs.empty() ? "(older)" : theirs.c_str(), OPENAC_VERSION);
                return changed_ = false, true;
            }
            lobby_.host = host, lobby_.code = v.code, lobby_.settings = v.settings, lobby_.error.clear();
            if (lobby_.state != Lobby::State::Starting) lobby_.state = host ? Lobby::State::Open : Lobby::State::Joined;
            // Everyone by seat, the host first; we among them.
            std::vector<std::pair<int, Lobby::Player>> by_seat{{v.seat, {name_, "", host, true}}};
            for (const net::LobbyMember& m : v.members) by_seat.push_back({m.seat, {m.name, m.tag, m.seat == 0, false}});
            std::stable_sort(by_seat.begin(), by_seat.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            lobby_.players.clear();
            for (auto& [seat, p] : by_seat) lobby_.players.push_back(std::move(p));
            changed_ = true;
            // Started: handed over to the drive (the host's takes the lobby over, a guest's joins its seat again).
            if (v.state == "playing") {
                stage_->hand_over(), handed_ = true;
                lobby_.state = Lobby::State::Starting;
                drive_args_.clear();
                if (host) {
                    drive_args_ = {"--host", "--lobby-id", v.id, v.code, "--players", std::to_string(v.settings.seats)};
                } else {
                    drive_args_ = {"--join", v.code};
                }
                drive_args_.insert(drive_args_.end(), {"--name", name_});
                if (!url_.empty()) drive_args_.insert(drive_args_.end(), {"--lobby-url", url_});
            }
        }
    }
    const bool was = changed_;
    changed_ = false;
    return was;
}

Lobby LauncherLobby::lobby() const { return lobby_; }

std::vector<std::string> LauncherLobby::take_drive_args() {
    std::vector<std::string> out;
    out.swap(drive_args_);
    return out;
}

void LauncherLobby::drive_ended() {
    stage_.reset(); // (handed over: nothing to close)
    lobby_ = {}, lobby_.players = {{name_, "", false, true}};
    seen_ = -1, changed_ = true, handed_ = false, drive_args_.clear();
}

} // namespace openac::app
