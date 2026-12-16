#pragma once
// A multiplayer session's players and their messages over the engine's net::Node (docs/MULTIPLAYER.md): every guest
// linked to the host, the host passing each car's state on to the others.
//
// Joining, before the drive: a guest links to the host and says who it is (Join: name, car, skin, track, layout); the
// host takes guests until it has its players, then tells each the roster (Roster: its own number, every player, the
// host 0). A guest on another track or layout is refused. During the drive each machine sends its car's state
// (State, unreliable: the player's number, then net/car_state.h's snapshot) to the host, which passes it on to the
// other guests. A player who leaves is told to the others (Left).
//
// open-ac's datagrams begin "OACN"; its protocol is kProtocol.

#include "openac/net/car_state.h"

#include "net/node.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace openac::net {

constexpr gt3r::u32 kMagic = 0x4E43414F; // "OACN"
constexpr gt3r::u16 kProtocol = 1;
constexpr gt3r::u16 kDefaultPort = 47630;

struct Player {
    int id = 0;        // 0 the host, guests 1.. in the order they joined
    std::string name;
    std::string car;   // its folder's name (content/cars/<car>)
    std::string skin;  // its skin's (empty: the first)
};

struct SessionOptions {
    bool host = false;
    gt3r::u16 port = kDefaultPort; // the host's
    std::string address;           // the guest's: the host's ("host" or "host:port")
    int players = 2;               // the host's: how many in all, itself included, before the drive starts
    double wait_s = 600;           // how long to wait for them (the host) or for the host (a guest)
    std::string secret = "open-ac";
    Player me;                     // (its id is given)
    std::string track, layout;     // folders' names: every player's must be the same
    // Tests: the node's (a simulated clock, a worse network).
    gt3r::net::NodeConfig node;
};

class Session {
public:
    // Opens the node and waits until the session has its players (the host) or the roster (a guest), printing as it
    // goes; null with `error` said when it can't. `cancelled`, polled while it waits: gives up when it says so.
    static std::unique_ptr<Session> start(const SessionOptions& options, std::string* error,
                                          const std::function<bool()>& cancelled = {});
    ~Session();

    bool host() const { return host_; }
    const Player& me() const { return me_; }
    const std::vector<Player>& others() const { return others_; } // the other players, by id
    double session_ms() { return node_.session_ms(); }

    // Our car's state, to the host (a guest) or to every guest (the host).
    void send_state(const CarSnapshot& s);
    // What came since the last call: each state with its player's id, each player who left. Once the host is lost, a
    // guest's session is over (over()).
    void poll(const std::function<void(int id, const CarSnapshot&)>& state, const std::function<void(int id)>& left);
    bool over() const { return over_; }
    std::string over_reason() const { return over_reason_; }
    // The link to the host (a guest's) or to the guest (the host's) of a player: round trip and loss, for a log.
    std::optional<gt3r::net::LinkInfo> link(int id) const;

    // Ends the session (Bye to everyone).
    void close();

private:
    Session() = default;
    gt3r::net::Node node_;
    bool host_ = false;
    Player me_;
    std::vector<Player> others_;
    gt3r::net::LinkId host_link_ = 0;            // a guest's
    std::vector<std::pair<gt3r::net::LinkId, int>> guests_; // the host's: each guest's link and id
    bool over_ = false;
    std::string over_reason_;
};

} // namespace openac::net
