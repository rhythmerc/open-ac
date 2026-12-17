#pragma once
// The launcher's lobby (docs/LAUNCHER.md "Online"): a net::LobbyStage opened by the host or joined by its code, its
// calls on threads of their own so the launcher's frames never wait; what it is now, for the view; once the host
// starts it, handed over to the drive, whose arguments say how to take it.

#include "openac/net/identity.h"
#include "openac/net/lobby_stage.h"
#include "openac/ui/launcher_view.h"

#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace openac::app {

class LauncherLobby {
public:
    // `url`: the lobby service's (empty: OPENAC_LOBBY_URL, else net::kLobbyUrl); `name`: ours, as the others see it;
    // `identity`: the key we are known by (net::identity_file(); empty: a new one each time, for tests).
    LauncherLobby(std::string url, std::string name, std::string identity = net::identity_file());
    ~LauncherLobby();

    void set_name(const std::string& name);
    const std::string& name() const { return name_; }

    void open(const net::LobbySettings& settings); // the host's
    void join(const std::string& code);
    void end();   // closed (the host's) or left, in the background
    void start(); // the host's
    void set_settings(const net::LobbySettings& settings);
    // Ours as the others see it (the view's, LauncherView::Actions::lobby_status).
    void set_status(const net::PlayerStatus& status);
    // A guest's in a lobby whose drive goes on without it (Lobby::State::Playing): into that drive, handed over as at a
    // start.
    void join_drive();

    // Once a frame: true when the lobby changed since the last (lobby() says how it is).
    bool poll();
    ui::LauncherView::Lobby lobby() const;
    // Once it has started: the drive's arguments (the host's --host --lobby-id, a guest's --join, with --players and
    // --name), the lobby handed over to it; empty until then, and after.
    std::vector<std::string> take_drive_args();
    // The drive is over: back in its lobby (the host's taken back, open again with everyone in it; a guest's joined again,
    // its seat kept), unless there was none.
    void drive_ended();
    // Where the lobby a drive took is kept while it drives (`file`: written at the hand-over, gone once out of it), for a
    // launcher that was not there all along (the Quest's, whose 2D activity ends while the headset drives): come_back()
    // goes back to it.
    void keep_return_in(std::string file) { return_file_ = std::move(file); }
    bool come_back();

private:
    std::string url_, name_, identity_;
    std::unique_ptr<net::LobbyStage> stage_;
    std::future<std::unique_ptr<net::LobbyStage>> coming_;
    std::string coming_error_;
    std::shared_ptr<std::string> error_box_;
    ui::LauncherView::Lobby lobby_;
    long seen_ = -1;
    bool changed_ = false, handed_ = false;
    std::vector<std::string> drive_args_;
    net::PlayerStatus status_;
    // The lobby handed to the drive, to come back to.
    struct Return {
        bool host = false;
        std::string id, code;
        net::LobbySettings settings;
    };
    std::optional<Return> return_;
    std::string return_file_;
    void hand_over(const net::LobbyStage::View& v);
    void forget_return();
};

} // namespace openac::app
