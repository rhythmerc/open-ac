#pragma once
// What the launcher starts: the car, the track and the session's settings, kept between runs in session.json in the
// player's folder (openac/base/user_data.h). docs/LAUNCHER.md.

#include "openac/launcher/library.h"

#include <string>

namespace openac::launcher {

struct Session {
    std::string folder; // where the game is installed; "" until it is known
    std::string car, skin, track, layout; // folders' names
    std::string mode = "hotlap";
    std::string weather = "3_clear";
    int time = 10 * 60;        // of day, minutes: 8:00 to 18:00, in quarters of an hour
    std::string start = "hotlap"; // where the car starts: "hotlap" (a run-up to the line), "pits" or "grid"

    static constexpr int kEarliest = 8 * 60, kLatest = 18 * 60, kStep = 15;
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
