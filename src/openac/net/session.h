#pragma once
// A multiplayer session's players and their messages over the engine's net::Node (docs/MULTIPLAYER.md): every guest
// linked to the host, the host passing each car's state on to the others.
//
// Getting together, before the drive: through the lobby service (net/lobby.h), the host opens a lobby and gets a code,
// which it gives its friends; a guest joins by the code and gets the host's addresses (its public one, from the
// service's STUN, and its LAN ones). The host hears of each guest in its heartbeat and opens its NAT towards them
// (punch), and the guest links to it. The link's secret is the code, so only the lobby's members can link. Without
// the service (`lobby_url` empty): the host takes guests on its port, a guest gives its address.
//
// Then: a guest says who it is (Join: name, car, skin, track, layout, its key); the host takes guests until it has its
// players, then tells each the roster (Roster: its own number, every player, the host 0). A guest on another track or
// layout is refused. During the drive each machine sends its car's state (State, unreliable: the player's number, then
// net/car_state.h's snapshot) to the host, which passes it on to the other guests. A player who leaves is told to the
// others (Left). The host keeps its lobby alive meanwhile (the service refuses joins while it plays).
//
// open-ac's datagrams begin "OACN"; its protocol is kProtocol.

#include "openac/net/car_state.h"
#include "openac/net/player_status.h"

#include "net/node.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace openac::net {

class LobbyClient;
class Relay;

constexpr gt3r::u32 kMagic = 0x4E43414F; // "OACN"
constexpr gt3r::u16 kProtocol = 2; // (2: the game's messages, the traffic's)
constexpr gt3r::u16 kDefaultPort = 47630;

struct Player {
    int id = 0;        // 0 the host, guests 1.. in the order they joined
    std::string name;
    std::string car;   // its folder's name (content/cars/<car>)
    std::string skin;  // its skin's (empty: the first)
};

struct SessionOptions {
    bool host = false;
    gt3r::u16 port = kDefaultPort; // the host's (0: any)
    std::string address;           // a guest's without a lobby: the host's ("host" or "host:port")
    std::string lobby_url;         // through the lobby service at this URL (net::kLobbyUrl); empty: none
    std::string code;              // a guest's through the lobby service: the lobby's code; a host's taking a lobby over too
    std::string lobby_id;          // a host's: the lobby the launcher opened and started (LobbyStage), taken over, its
                                   // members expected; with `code`. Empty: a lobby of its own
    std::string identity_file;     // the install's key (net::identity_file()); empty: a new one each time
    // Started from a launcher's lobby (docs/LAUNCHER.md "Online"): closing goes back to it, not out of it: the host's
    // lobby open in the launchers again with everyone in it, a guest's seat kept (its launcher joins it again).
    bool back_to_lobby = false;
    PlayerStatus status;           // the host's, as the lobby's players see it (on its heartbeats: "driving")
    std::function<void(const std::string&)> on_code; // the host's: its lobby's code, as soon as there is one
    double relay_after_s = 3;      // a guest's: the lobby's relay tried too once the host is this long unanswered
    bool relay_only = false;       // a guest's: through the relay only (to try it)
    int players = 2;               // the host's: how many in all, itself included (open: at most at once; else before the drive starts)
    bool open = false;             // the host's: driving at once, players joining and leaving while it drives (free roam;
                                   // docs/MULTIPLAYER.md "Joining a drive under way"); else it waits for them all first
    double wait_s = 600;           // how long to wait for them (the host) or for the host (a guest)
    double start_after_s = 0;      // the host's, not open: past this long, driving with those who came (0: all, or fail)
    std::string secret = "open-ac"; // without a lobby (through one: the code)
    Player me;                     // (its id is given)
    std::string track, layout;     // folders' names: every player's must be the same
    // Tests: the node's (a simulated clock, a worse network).
    gt3r::net::NodeConfig node;
};

class Session {
public:
    // Opens the node and waits until the session has its players (the host; an open one's: none, it returns once its lobby
    // is) or the roster (a guest), printing as it goes; null with `error` said when it can't. `cancelled`, polled while it
    // waits: gives up when it says so.
    static std::unique_ptr<Session> start(const SessionOptions& options, std::string* error,
                                          const std::function<bool()>& cancelled = {});
    ~Session();

    bool host() const { return host_; }
    const Player& me() const { return me_; }
    const std::vector<Player>& others() const { return others_; } // the other players, by id
    double session_ms() { return node_.session_ms(); }
    const std::string& code() const { return code_; } // the lobby's ("" without one)

    // Our car's state, to the host (a guest) or to every guest (the host).
    void send_state(const CarSnapshot& s);
    // The game's other messages (the traffic's: net/traffic_wire.h), at most kMaxGameMessage bytes: to every other
    // player, through the host, which passes a guest's on to the others. `reliable`: surely and in order.
    static constexpr size_t kMaxGameMessage = gt3r::net::kMaxMessage - 2;
    bool send_message(gt3r::ByteSpan body, bool reliable);
    // What came since the last call: each state with its player's id, each player who left, each who joined (an open
    // session's: in others() from then on), each game message with whose it is. Once the host is lost, a guest's
    // session is over (over()).
    void poll(const std::function<void(int id, const CarSnapshot&)>& state, const std::function<void(int id)>& left,
              const std::function<void(const Player&)>& joined = {},
              const std::function<void(int id, gt3r::ByteSpan body)>& message = {});
    bool over() const { return over_; }
    std::string over_reason() const { return over_reason_; }
    // The link to the host (a guest's) or to the guest (the host's) of a player: round trip and loss, for a log.
    std::optional<gt3r::net::LinkInfo> link(int id) const;

    // Ends the session: Bye to everyone, the lobby closed (the host's) or left (a guest's); with back_to_lobby, kept.
    void close();

private:
    Session() = default;
    struct Guest {
        gt3r::net::LinkId link = 0;
        int id = 0;
        std::string key; // the install's, through a lobby
    };
    void keep_lobby(); // the thread: the host's heartbeat during the drive
    void set_roster();
    // The host's: the lobby's heartbeat, our NAT opened towards each member new since the last (they are linking to us).
    // False when the lobby is gone, `why` set.
    bool beat(bool playing, std::string* why = nullptr);
    // The host's: a guest's join message on `link`; its player, the guest added, when it is let in (refused, said why,
    // and the link closed a moment later, when not). An open session's joiner has the roster at once, the others are
    // told of it.
    std::optional<Player> let_in(gt3r::net::LinkId link, gt3r::ByteSpan message);
    void close_refused(); // the links refused a second ago
    SessionOptions options_;
    int next_id_ = 1;
    std::vector<std::pair<gt3r::net::LinkId, std::chrono::steady_clock::time_point>> refusing_;
    std::set<std::string> punched_; // members' keys and addresses punched towards
    // A host's taking a lobby over: the members it was started with, kept in the roster until they link (or a while).
    std::map<std::string, std::chrono::steady_clock::time_point> expected_; // under roster_mu_
    gt3r::net::Node node_;
    bool host_ = false;
    Player me_;
    std::vector<Player> others_;
    gt3r::net::LinkId host_link_ = 0; // a guest's
    std::vector<Guest> guests_;       // the host's
    bool over_ = false;
    std::string over_reason_;
    // The lobby.
    std::unique_ptr<LobbyClient> lobby_;
    std::string lobby_id_, code_;
    std::unique_ptr<Relay> relay_; // the lobby service's relay (relay.h)
    void start_relay(const std::string& ticket);
    std::thread lobby_thread_;
    std::atomic<bool> lobby_stop_{false};
    std::mutex roster_mu_;
    std::vector<std::string> roster_; // the keys of the guests linked
};

// Our addresses for a lobby: the public one as the STUN server at `stun_host`:`stun_port` sees the node's socket
// (waited for up to `wait_ms`), and the LAN ones with the node's port; at most 4.
std::vector<std::string> lobby_candidates(gt3r::net::Node& node, const std::string& stun_host, int stun_port, double wait_ms = 1500);

} // namespace openac::net
