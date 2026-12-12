#pragma once
// The HUD API's values for one frame (docs/HUD.md "The HUD API"): what a HUD package's modules can read, as plain
// data. Built once a displayed frame from the lap timer and the car; ui::HudModel binds it as the data model `hud`.
// Values are in SI units (seconds, meters, m/s, 0..1 for pedals); the formatting helpers below (the model's
// transforms) turn them into text in the player's units.
//
// HUD API 1.0: hot laps and time trials; 1.1 adds races (`race`). A minor version only adds fields and transforms; a major version may rename
// or remove them.

#include "openac/hud/lap_timer.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace openac::hud {

struct TrackMap; // track_map.h

constexpr int kApiMajor = 1, kApiMinor = 1;

struct SessionValues {
    std::string kind = "hotlap"; // hotlap, practice, race, freeroam
    std::string track, layout, car;
    double time_left = -1; // s; negative: no limit
    bool operator==(const SessionValues&) const = default;
};

struct LapValues {
    int number = 0;              // 0 on the out lap, then 1, 2, ...
    double time = 0;             // the lap under way, s
    bool valid = true;           // the lap counts
    std::string invalid_reason;  // "", "wheels_off", "missed_split"
    bool out_lap = true;
    double distance = 0;         // how far round the lap, 0..1 (0 on the out lap and without an AI line)
    bool operator==(const LapValues&) const = default;
};

struct SectorValues {
    double time = 0;              // s: done, its time; the current one, its time so far; pending, 0
    double delta = 0;             // done, against the best lap's same sector (+ slower); else 0
    std::string state = "pending"; // pending, current, done (no best lap to compare), faster, slower
    bool operator==(const SectorValues&) const = default;
};

struct TimingValues {
    double best = 0, last = 0; // s; 0: none yet
    bool last_valid = true;
    std::vector<SectorValues> sectors; // the lap under way's, one per sector of the layout
    bool new_best = false;             // for 4 s after a new best lap
    double best_gain = 0;              // the best against the best before it, s (negative); 0 for the first
    bool operator==(const TimingValues&) const = default;
};

struct DeltaValues {
    bool known = false; // a best lap and an AI line, past the out lap
    double seconds = 0; // against the best lap at the same distance round it, + slower
    double trend = 0;   // its rate, s/s: + losing time now
    bool operator==(const DeltaValues&) const = default;
};

struct CarValues {
    double speed = 0;      // m/s, forward
    int gear = 0;          // -1 reverse, 0 neutral, 1..n
    double rpm = 0, shift_rpm = 0, limit_rpm = 0;
    double shift_lights = 0; // 0 below 85% of shift_rpm, 1 at it
    bool limiter = false;    // at the limiter
    bool operator==(const CarValues&) const = default;
};

struct InputValues {
    double throttle = 0, brake = 0, clutch = 0; // 0..1, pressed
    double steer = 0;                           // -1 full left .. 1 full right
    bool lock = false, spin = false;            // a wheel past its grip's peak braking, or driving
    bool operator==(const InputValues&) const = default;
};

struct TrackValues {
    double position = 0; // round the layout from the start line, 0..1 (on the out lap too)
    int sectors = 0;     // the layout's (its timing lines)
    bool mapped = false; // there is a map: the layout has an AI line and a start line
    std::shared_ptr<const TrackMap> map; // what <hud-map> draws (not bound: the element reads it)
    std::vector<double> others;          // the other cars round the layout, 0..1 (not bound: <hud-map> draws them)
    int leader = -1;                     // which of them leads the race (-1: none, or the player)
    // An area's map (TrackMap::area): where the car is and which way it heads (x and z, m; a unit), and the cars near
    // it (traffic). Not bound: <hud-map> draws them.
    std::array<float, 2> here{}, heading{0, 1};
    std::vector<std::array<float, 2>> nearby;
    bool operator==(const TrackValues&) const = default;
};

// A car in the race's standings (race.standings[]).
struct StandingValues {
    int position = 0;
    std::string car;          // its name (ui_car.json's)
    double interval = 0;      // s after the car ahead (0 for the leader, or when laps down)
    int laps_down = 0;        // laps behind the car ahead
    int lap = 0;              // its lap under way (the last, once finished)
    bool me = false;          // the player's
    bool near = false;        // the leader, and the two either side of the player
    bool gap_before = false;  // among the near ones, cars left out above it
    bool finished = false;
    bool operator==(const StandingValues&) const = default;
};

struct RaceValues {
    bool active = false;        // a race (session.kind race)
    std::string phase = "grid"; // grid, lights, racing, finished (the player has)
    int lights = 0;             // lit, 0..5
    int position = 0, cars = 0; // the player's place, of how many
    int lap = 0, laps = 0;      // the player's lap under way, of the race's
    bool final_lap = false;
    int change = 0;             // places gained (+) or lost (-) in the last few seconds
    bool finished = false;      // the player has
    bool finish_shown = false;  // for 8 s after the player finished
    double winner_gap = 0;      // s after the winner (0: the winner, or laps down)
    int winner_laps = 0;        // laps behind the winner
    int alongside = 0;          // a car beside the player: -1 on its left, 1 on its right, 0 none
    std::vector<StandingValues> standings;
    bool operator==(const RaceValues&) const = default;
};

struct UnitValues {
    std::string speed = "kmh"; // kmh, mph
    std::string decimal = ".";
    bool operator==(const UnitValues&) const = default;
};

struct FrameValues {
    bool known = false;  // measured: the app fills these over a window of frames (the headset's, every 5 s)
    double rate = 0;     // frames a second
    double update = 0;   // ms a frame: the drive's update (physics, sound, the scene)
    double record = 0;   // ms a frame: recording the GPU's work for the eyes
    double panel = 0;    // ms a frame: drawing the HUD's panel (the HUD and the debug HUD)
    bool operator==(const FrameValues&) const = default;
};

struct Snapshot {
    SessionValues session;
    LapValues lap;
    TimingValues timing;
    DeltaValues delta;
    CarValues car;
    InputValues inputs;
    TrackValues track;
    UnitValues units;
    FrameValues frame;
    RaceValues race;
};

// HUD API 1.0's names, as documents bind them: each namespace's fields (ui::HudModel binds the same), a sector's fields
// (timing.sectors[]), and the transforms.
const std::map<std::string, std::set<std::string>>& api_fields();
const std::set<std::string>& sector_fields();
const std::set<std::string>& standing_fields();
const std::set<std::string>& transform_names();

// The lap, timing, delta and track values from the timer's state; `now` the timer's clock (LapTimer::now).
void fill_timing(Snapshot& s, const LapState& lap, double now);

// The model's transforms (docs/HUD.md), each as text for the player's units.
std::string laptime_text(double seconds, const std::string& decimal = ".");         // laptime: "1:12.348"; 0 "–:––.–––"
std::string signed_text(double value, int digits, const std::string& decimal = "."); // signed(3): "+0.214", "−0.214"
std::string speed_text(double mps, const std::string& unit);                         // speed: "142" (km/h or mph)
std::string gear_text(int gear);                                                     // gear: "R", "N", "3"
double delta_fraction(double seconds, double range);                                 // delta_fraction(r): -1..1
std::string percent_text(double fraction);                                           // percent: "42%"
std::string integer_text(double value, const std::string& decimal = ".");            // integer: "6,240" ("6.240" with ",")

} // namespace openac::hud
