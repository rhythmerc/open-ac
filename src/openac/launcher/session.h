#pragma once
// What the launcher starts: the car, the track and the session's settings, kept between runs in session.json in the
// player's folder (openac/base/user_data.h). docs/LAUNCHER.md.

#include "openac/launcher/library.h"

#include <string>
#include <map>
#include <vector>

namespace openac::launcher {

struct Session {
    std::string folder; // where the game is installed; "" until it is known
    std::string car, skin, track, layout; // folders' names
    std::map<std::string, std::string> skins_by_car, layouts_by_track;
    std::string car_query, track_query, car_kind = "all", car_brand = "all", track_country = "all";
    bool operator==(const Session&) const = default;
    std::string mode = "hotlap"; // or "race", "freeroam"
    // The weather (docs/LIGHTING.md "The Enhanced weather"): "enhanced", made from the three below, or "vanilla", one
    // of the game's by name (`weather`).
    std::string weather_look = "enhanced";
    std::string weather = "3_clear";
    float rain = 0;       // 0 none .. 0.7 a downpour (light::RainState::intensity)
    float clouds = 0.35f; // the sky's cover, 0..1: overcast while it rains, back to this when it stops
    float fog_km = 8;     // how far one sees: 12 .. 0.5 km (light::kClearestFog, kThickestFog)
    float storm = 0;      // the thunderstorm while it rains, 0 none .. 1 (light/storm.h)
    float wind = 14.4f;   // the wind near the ground, km/h: 0 .. kMostWind (light::kMadeWind, kMostWind)
    int time = 10 * 60;        // of day, minutes: 0:00 to 23:45, in quarters of an hour
    int time_speed = 0;        // the clock's pace: the day's seconds a second, one of kTimeSpeeds (0: still)
    std::string start = "hotlap"; // where the car starts: "hotlap" (a run-up to the line), "pits" or "grid"
    std::string transmission = "auto"; // an older session's ("auto", "manual"), read once: now PlayerSettings::manual
    // Settings' Big tracks (the headset's, docs/STREAMING.md "Packing on the headset"): a track that arrives and wants
    // its pack is packed without asking.

    // A race, as asked for: a track with fewer places takes fewer (launcher/grid.h).
    int laps = 5;
    int opponents = 11;
    int place = 12;             // the player's on the grid, 1 the first
    int strength = 95;          // %: the other drivers' (docs/RACE.md "Strength")
    std::string fill = "class"; // the opponents: "car" (the player's), "class" (cars of its class) or "chosen"
    std::vector<std::string> chosen; // "chosen": each opponent's car, from the front

    // Free roam (docs/TRAFFIC.md): how dense the traffic is ("off": none), and as which cars: "default" (a few of the
    // install's everyday ones, traffic::default_cars) or "chosen" (`traffic_cars`, by their ids).
    std::string traffic_fill = "default";
    std::string traffic_density = "normal"; // off, light, normal, heavy (traffic::density_spacing)
    std::vector<std::string> traffic_cars;

    static constexpr int kMostLaps = 100;
    static constexpr int kWeakest = 70, kStrongest = 100;
    static constexpr int kEarliest = 0, kLatest = 23 * 60 + 45, kStep = 15;
    static constexpr int kTimeSpeeds[] = {0, 1, 10, 60, 600};
    static constexpr float kMostRain = 0.7f, kMostWind = 60;
};

// The weather's line in the session's bar: the game's weather's name (Vanilla); "Rain 71%" (of a downpour; "Storm, rain
// 71%" with a storm) or
// "Clouds 35%", with the fog's visibility where it is a fog (under 3 km); then the time, and the clock's pace when it
// goes ("Rain 71%, 22:30, 60×").
std::string weather_line(const Session& s, const std::string& weather_name);
// A visibility as the screen shows it, km: whole from 10, one decimal under ("12", "8", "2.7", "0.9").
std::string kilometres_shown(float km);
// The fog's ruler, 0 (12 km, the clearest) to 100 (0.5 km), even in the visibility's logarithm: where a visibility
// is on it, and the visibility at a place on it, near the game's weathers' (Clear 8, Light Fog 2.7, Heavy Fog 0.9 km:
// within 2 of theirs) theirs, else rounded as kilometres_shown shows it.
float fog_ruler(float km);
float fog_on_ruler(int at);
// The clock's pace as the screen shows it: "Still", "1×", "60×".
std::string pace_shown(int time_speed);

// The place's node in the track's models (docs/formats/assetto_corsa.md "Tracks") for a session's start.
std::string start_place(const std::string& start);

// "10:00"
std::string clock(int minutes);

// What the library does not have replaced: the first car, Magione or the first track, its first layout, the car's first
// skin, the clear weather or the first; the time within the day.
void settle(Session& s, const Library& library);
// The cars the session's traffic is drawn as, by id: its chosen ones that `installed` has on the disk (a car of Steam's
// catalog not downloaded is none), else traffic::default_cars of those there: the everyday few, else the player's own
// Street cars (by name), else the car driven. The launcher shows these and always hands them to the drive.
std::vector<std::string> traffic_cars_of(const Session& s, const Library& installed);

// The file's session (the defaults for what it does not say); false when it cannot be written.
Session read_session(const std::string& path);
bool write_session(const std::string& path, const Session& s);

} // namespace openac::launcher
