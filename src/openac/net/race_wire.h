#pragma once
// A race's messages between players driving together (docs/MULTIPLAYER.md "Races", milestone 6), sent as the session's
// game messages (Session::send_message). The host runs the AI cars (sim::Field): it names each (kRaceAi) and sends
// their states as players' cars are sent (kRaceCars); once every player's car is on the grid it says when the lights
// begin, on the session clock, and their hold (kRaceStart). Each machine counts every car's laps from where it sees it,
// and each car's owner says when it finished (kRaceFinish: a player its own, the host its AI cars'), which every
// referee takes as the truth.

#include "openac/net/car_state.h"
#include "base/bytes.h"

#include <optional>
#include <string>
#include <vector>

namespace openac::net::race_wire {

// A game message's first byte (beside net/traffic_wire.h's and net/conditions_wire.h's).
enum Kind : gt3r::u8 {
    kRaceAi = 17,     // reliable, the host's: an AI car's number, car folder's name, skin and name
    kRaceStart = 18,  // reliable, the host's: the laps, the lights' seed, their session time, how many AI cars
    kRaceCars = 19,   // unreliable, the host's: AI cars' states
    kRaceFinish = 20, // reliable, a car's owner's: it finished
};

struct Ai {
    int index = 0;
    std::string car, skin, name;
};
gt3r::Bytes ai(const Ai& a);
std::optional<Ai> read_ai(gt3r::ByteSpan body);

struct Start {
    int laps = 0;
    gt3r::u32 seed = 0; // the fifth light's hold (race::Race::restart)
    double time = 0;    // session ms: the race's clock at 0 (its lights race::Options::before after)
    int ai = 0;         // AI cars, numbered 0..ai-1 (each named by a kRaceAi before)
};
gt3r::Bytes start(const Start& s);
std::optional<Start> read_start(gt3r::ByteSpan body, double now); // `now`: the receiver's session ms

// AI cars' states, as many messages as they take.
std::vector<gt3r::Bytes> cars(const std::vector<std::pair<int, CarSnapshot>>& cars);
std::vector<std::pair<int, CarSnapshot>> read_cars(gt3r::ByteSpan body);

struct Finish {
    bool ai = false;  // an AI car (`who` its number), else a player (`who` its id)
    int who = 0;
    double time = 0;  // s from the start
    int line = 0;     // the lap whose end it crossed
    double best = 0;  // its best lap, s (0: none)
};
gt3r::Bytes finish(const Finish& f);
std::optional<Finish> read_finish(gt3r::ByteSpan body);

} // namespace openac::net::race_wire
