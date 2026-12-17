#pragma once
// What a player says of itself in its lobby (the lobby service's status), for the others' lobby screens.

#include "openac/base/json.h"

#include <string>

namespace openac::net {

// What a player says of itself in its lobby (the service's status: a member's POST, the host's heartbeat), for the others'
// lobby screens: where it is, whether it is ready, its car.
struct PlayerStatus {
    bool said = false;            // false: nothing said yet (the rest as below)
    std::string where = "lobby";  // "lobby" (its launcher's) or "driving"
    bool ready = false;           // a guest's Ready (the host's lobby waits for it, launcher/online.h)
    std::string car, car_name;    // its car's folder name (the others' look it up) and its name, to show
    bool track = true;            // it has the lobby's track
    int got = -1;                 // what it is installing for the lobby, in percent (-1: nothing)
    json::Value to_json() const;
    static PlayerStatus of(const json::Value& v);
    bool operator==(const PlayerStatus&) const = default;
};

} // namespace openac::net
