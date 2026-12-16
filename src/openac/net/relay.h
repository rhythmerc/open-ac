#pragma once
// The lobby service's relay, for players whose networks can't reach each other directly (docs/MULTIPLAYER.md "The
// relay"; the service's relay.go), made to look like ordinary addresses: each seat of the lobby the relay reaches stands
// at a loopback port of its own, and the session's net::Node links to that as to any address. A datagram the node sends
// there goes to the relay with our ticket and that seat's number; one the relay passes on from that seat comes to the
// node from that port. The relay never sees inside: the node's datagrams carry their own MAC.

#include "net/socket.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace openac::net {

class Relay {
public:
    // To the relay at `relay` with our seat's `ticket` (32 hex digits), for the node listening on `node_port`.
    static std::unique_ptr<Relay> start(const gt3r::net::Address& relay, const std::string& ticket, gt3r::u16 node_port,
                                        std::string* error = nullptr);
    ~Relay();

    // The loopback address standing for `seat` (0 the host), made the first time it is asked for or heard from.
    gt3r::net::Address seat(int seat);
    // Whether `a` is one of those (`seat` set to whose).
    bool relayed(const gt3r::net::Address& a, int* seat = nullptr) const;
    // Whether the service said our lobby changed (a player joined, asked to, or left) since the last call: the host
    // heartbeats at once rather than at its next beat. The host's only.
    bool take_changed() { return changed_.exchange(false); }
    // Datagrams passed each way so far.
    gt3r::u64 sent() const { return sent_; }
    gt3r::u64 received() const { return received_; }

    static constexpr double kKeepMs = 4000; // our place kept at the relay this often

private:
    Relay() = default;
    struct Seat {
        std::unique_ptr<gt3r::net::UdpSocket> socket;
        gt3r::net::Address address; // its loopback address
    };
    Seat& seat_locked(int seat);
    void loop();
    gt3r::net::UdpSocket socket_; // to the relay
    gt3r::net::Address relay_, node_;
    gt3r::u8 ticket_[16] = {};
    mutable std::mutex mu_;
    std::map<int, Seat> seats_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<gt3r::u64> sent_{0}, received_{0};
    std::atomic<bool> changed_{false};
};

} // namespace openac::net
