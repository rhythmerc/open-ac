#pragma once
// What the launcher starts: the car, the track and the session's settings, kept between runs in session.json in the
// player's folder (openac/base/user_data.h). docs/LAUNCHER.md.

#include "openac/launcher/library.h"

#include <string>
#include <vector>

namespace openac::launcher {

struct Session {
    std::string folder; // where the game is installed; "" until it is known
    std::string car, skin, track, layout; // folders' names
    std::string mode = "hotlap"; // or "race", "freeroam"
    std::string weather = "3_clear";
    int time = 10 * 60;        // of day, minutes: 0:00 to 23:45, in quarters of an hour
    std::string start = "hotlap"; // where the car starts: "hotlap" (a run-up to the line), "pits" or "grid"

    // A race, as asked for: a track with fewer places takes fewer (launcher/grid.h).
    int laps = 5;
    int opponents = 11;
    int place = 12;             // the player's on the grid, 1 the first
    int strength = 95;          // %: the other drivers' (docs/RACE.md "Strength")
    std::string fill = "class"; // the opponents: "car" (the player's), "class" (cars of its class) or "chosen"
    std::vector<std::string> chosen; // "chosen": each opponent's car, from the front

    // Free roam (docs/TRAFFIC.md): how many traffic cars at once (0: none), and as which cars: "default" (a few of the
    // install's everyday ones, traffic::default_cars) or "chosen" (`traffic_cars`, by their ids).
    int traffic = 40;
    std::string traffic_fill = "default";
    std::string traffic_density = "normal"; // light, normal, heavy (traffic::density_spacing)
    std::vector<std::string> traffic_cars;

    static constexpr int kMostLaps = 100;
    static constexpr int kMostTraffic = 60, kTrafficStep = 10;
    static constexpr int kWeakest = 70, kStrongest = 100;
    static constexpr int kEarliest = 0, kLatest = 23 * 60 + 45, kStep = 15;
};

// The place's node in the track's models (docs/formats/assetto_corsa.md "Tracks") for a session's start.
std::string start_place(const std::string& start);

// "10:00"
std::string clock(int minutes);

// What the library does not have replaced: the first car, Magione or the first track, its first layout, the car's first
// skin, the clear weather or the first; the time within the day.
void settle(Session& s, const Library& library);

// The file's session (the defaults for what it does not say); false when it cannot be written.
Session read_session(const std::string& path);
bool write_session(const std::string& path, const Session& s);

} // namespace openac::launcher
