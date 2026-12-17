#pragma once
// The launcher's lobby (docs/MULTIPLAYER.md "Lobbies and getting connected"): a lobby opened, or joined by its code, in
// the launcher before any drive, its players shown as they come; the host starts it, and each player's drive takes it
// over (net::SessionOptions::lobby_id for the host, a guest joining its seat again): the lobby lives on the service, so
// it outlives the launcher's process (the Quest's 2D activity, the PC's launcher), and the links between the players are
// made by their drives as ever.
//
// Its calls to the service run on a thread of its own, at once when the service says the lobby changed (through our
// place at its relay: a join, a leave, the start) and every 10 s besides (a guest's every 3 s: the service doesn't tell
// it of the host's settings): the launcher's frames never wait for them.

#include "openac/net/identity.h"
#include "openac/net/lobby.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace openac::net {

class Relay;

struct LobbyStageOptions {
    std::string lobby_url = kLobbyUrl;
    std::string identity_file; // the install's key (identity_file()); empty: a new one
    std::string name;          // ours, as the others see it
    bool host = false;
    LobbySettings settings;    // the host's: the lobby's
    std::string code;          // a guest's: the lobby's (joined again when back from a drive: the same seat)
    std::string lobby_id;      // the host's back from its drive: the lobby taken back (its state "open" again), not opened
    PlayerStatus status;       // ours, as the others see it (set_status)
};

class LobbyStage {
public:
    // Signs in and opens the lobby (the host) or joins it (a guest); null, `error` said, when it can't. Blocks for the
    // calls: from a job, not a frame.
    static std::unique_ptr<LobbyStage> open(const LobbyStageOptions& options, std::string* error);
    // Closes the lobby (the host) or leaves it (a guest), unless it was handed over.
    ~LobbyStage();

    struct View {
        std::string id, code, state;       // state: "open" (in the launchers), "playing" (started)
        LobbySettings settings;
        std::vector<LobbyMember> members;  // everyone else (a guest's: the host first)
        int seat = 0;                      // ours (0: the host)
        std::string gone;                  // the lobby is no more (closed by the host, ...): why
        bool started = false;              // seen going from "open" to "playing" (the host started it) since we're in it
        long version = 0;                  // up by one each time any of it changes
    };
    View view() const;
    bool host() const { return host_; }

    // The host's: the lobby started ("playing"), its members told; done in the background, view().state says when.
    void start();
    // The host's: the lobby's settings changed (its name, seats, track, mode, the game's fields); sent in the background,
    // the latest only. Seats fewer than those in it are refused: view().settings keeps what the service has.
    void set_settings(const LobbySettings& settings);
    // Ours, as the others see it: sent at once (a guest's with its call, which keeps it in the lobby; the host's on its
    // heartbeat).
    void set_status(const PlayerStatus& status);
    // Stops the calls and our place at the relay without closing or leaving: the drive takes the lobby over (a guest's
    // status "driving" said first).
    void hand_over();

private:
    LobbyStage() = default;
    void loop();
    bool host_ = false;
    std::unique_ptr<LobbyClient> client_;
    std::unique_ptr<Relay> relay_;
    mutable std::mutex mu_;
    std::condition_variable wake_;
    View view_;
    bool start_ = false, stop_ = false, handed_ = false;
    std::optional<LobbySettings> to_send_, retry_; // the host's settings not yet sent; not sent for want of the service
    PlayerStatus status_;
    bool status_new_ = false;
    // The host's back from its drive: everyone in it kept until then (their launchers come back to it), by the roster.
    std::chrono::steady_clock::time_point keep_all_until_{};
    std::thread thread_;
};

} // namespace openac::net
