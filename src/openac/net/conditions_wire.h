#pragma once
// The host's conditions while driving together (docs/MULTIPLAYER.md "Conditions", milestone 4): one record, sent as a game
// message (Session::send_message) when the host changes it, to each player who joins, and every 10 s besides (for what
// builds up: the road's wetness and water). The guests take it as theirs; their Weather and Traffic tabs are read only.

#include "base/bytes.h"

#include <optional>
#include <string>

namespace openac::net::conditions_wire {

// A game message's first byte (beside net/traffic_wire.h's kinds).
constexpr gt3r::u8 kConditions = 16;

struct Conditions {
    bool made = false;           // the Enhanced weather (Drive::has_made_weather): its rain, cover, fog, wind and storm
    float rain = 0, cover = 0;   // Drive::made_rain, made_cover
    float fog_km = 8, wind = 0;  // km to see through; km/h near the ground
    float storm = 0;             // 0..1
    double hours = 10;           // the time of day at `time`
    double time = 0;             // session ms
    float time_speed = 0;        // the clock's pace (0: still)
    float wetness = 0, water = 0; // the road's now (light::RainState)
    std::string density;         // the traffic's ("": none)
};

gt3r::Bytes pack(const Conditions& c);
// `now`: the receiver's session ms (the time is sent as its low 32 bits).
std::optional<Conditions> read(gt3r::ByteSpan body, double now);

// The time of day `c` gives at session time `now` (its clock run on at its pace), 0..24.
double hours_at(const Conditions& c, double now);

} // namespace openac::net::conditions_wire
