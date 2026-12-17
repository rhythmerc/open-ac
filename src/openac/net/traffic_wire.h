#pragma once
// The traffic's messages between players driving together (docs/MULTIPLAYER.md "Traffic"), sent as the session's game
// messages (Session::send_message): each car by its owner, twice a second and at once on news; a car given to a nearer
// player; cars taken away; a touch on another's car; a car hit loose, then sent as a player's car is (a wreck); the
// host's lanes and density.

#include "openac/net/car_state.h"
#include "openac/traffic/traffic.h"

#include "base/bytes.h"

#include <optional>
#include <string>
#include <vector>

namespace openac::net::traffic_wire {

enum Kind : gt3r::u8 {
    kCars = 1,      // unreliable: the session time they were taken, then cars (to each player near)
    kGive = 2,      // reliable: a car given to a player (its number), with its driver
    kGone = 3,      // reliable: cars taken away
    kBump = 4,      // reliable: another's car touched: its speed along its way now, stopped or not
    kLoose = 5,     // reliable: another's car hit loose: the sender's wreck from here on
    kWreck = 6,     // unreliable: a wreck's state, as a player's car (net/car_state.h)
    kWreckGone = 7, // reliable: a wreck cleared
    kSetup = 8,     // reliable, the host's: its lanes' signature and its traffic's density
};

// Cars, as many messages as they take (each at most the session's message size), each from `time` (session ms).
std::vector<gt3r::Bytes> cars(const std::vector<traffic::Told>& told, double time);
struct Cars {
    double time = 0; // session ms, to within 2^32 ms of the receiver's (`now`)
    std::vector<traffic::Told> told;
};
std::optional<Cars> read_cars(gt3r::ByteSpan body, double now);

gt3r::Bytes give(int to, const traffic::Told& t, double time);
struct Give {
    int to = 0;
    double time = 0;
    traffic::Told told;
};
std::optional<Give> read_give(gt3r::ByteSpan body, double now);

gt3r::Bytes ids(const std::vector<gt3r::u32>& ids); // kGone (at most 270 a message: the caller's to split)
std::vector<gt3r::u32> read_ids(gt3r::ByteSpan body);
gt3r::Bytes id(Kind kind, gt3r::u32 id); // kLoose, kWreckGone
std::optional<gt3r::u32> read_id(gt3r::ByteSpan body);

gt3r::Bytes bump(gt3r::u32 id, float speed, bool stop);
struct Bump {
    gt3r::u32 id = 0;
    float speed = 0;
    bool stop = false;
};
std::optional<Bump> read_bump(gt3r::ByteSpan body);

gt3r::Bytes wreck(gt3r::u32 id, const CarSnapshot& s);
std::optional<std::pair<gt3r::u32, CarSnapshot>> read_wreck(gt3r::ByteSpan body);

gt3r::Bytes setup(gt3r::u32 signature, const std::string& density);
struct Setup {
    gt3r::u32 signature = 0;
    std::string density;
};
std::optional<Setup> read_setup(gt3r::ByteSpan body);

} // namespace openac::net::traffic_wire
