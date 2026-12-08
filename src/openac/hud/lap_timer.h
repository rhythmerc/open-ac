#pragma once
// Lap timing over a track's timing lines: the lap's time, its sectors, whether it counts, the best and last laps, and
// the time gained or lost against the best lap where the car is now. Driven from the physics' steps; knows nothing of
// how it is shown. docs/HUD.md "Timing".
//
// A layout's timing lines are its AC_TIME_n_L / _R pairs: line 0 the start and finish, lines 1.. the splits in the
// order a lap meets them, so a layout of n lines has n sectors. A line counts when the car's center crosses it going
// the way that has its left end on the left.

#include "openac/formats/ac/track.h"

#include <array>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace openac::hud {

// A timing line across the track, level (x, z): from its left end to its right, crossed going `forward`.
struct Gate {
    std::array<double, 2> left{}, right{}, forward{0, 1};
};

// The timing lines among a layout's places (AC_TIME_n_L and AC_TIME_n_R; n from 0, in order, up to the first n
// without both ends). Empty when it has no line 0.
std::vector<Gate> timing_gates(const std::vector<ac::TrackPlace>& places);

// The car's place along a layout's AI line, kept from step to step.
class LineProgress {
public:
    explicit LineProgress(const ac::AiLine& line) : line_(&line) {}
    // The distance along the line nearest (x, z), m: searched near the last answer, or the whole line when the car is
    // far from there (more than 30 m off the line) or on the first call.
    double update(double x, double z);
    double find(double x, double z); // the same, over the whole line
    double length() const { return line_->length(); }

private:
    double project(size_t from, size_t count, double x, double z, double& best_d2) const; // over `count` segments from `from`
    const ac::AiLine* line_;
    double along_ = -1;
};

struct Lap {
    double time = 0;
    std::vector<double> sectors; // each sector's time, s
    bool valid = true;
};

// A lap with its trace: its time at every kTraceStep metres round the layout's AI line, from the start line.
constexpr double kTraceStep = 2.0;
struct TracedLap {
    Lap lap;
    double length = 0;         // the AI line's, m (0 without one: no trace)
    std::vector<double> trace; // s
};

// How far one lap was behind another (s, + slower) at places round the lap (0 at the start, 1 back there), at most
// `most` of them; empty when they cannot be compared (no trace, or another line).
struct LapGap {
    double at = 0, seconds = 0;
};
std::vector<LapGap> lap_gap(const TracedLap& lap, const TracedLap& to, size_t most = 400);

enum class Invalid {
    None,
    WheelsOff,   // more wheels than allowed on surfaces that are not valid track
    MissedSplit, // the lap crossed the finish without crossing every split
};

struct LapState {
    // 0 before the car first crosses the start (the out lap), then the lap under way: 1, 2, ...
    int lap = 0;
    double time = 0; // the lap under way, s (0 on the out lap)
    bool valid = true;
    Invalid invalid = Invalid::None;
    int wheels_off = 0;          // the most wheels off the track at once this lap
    std::vector<double> sectors; // the lap under way's sectors done so far, s
    int sector_count = 0;        // the layout's
    std::optional<Lap> best, last; // the best of all: this session's, or one from before it (LapTimer::set_best)
    std::vector<Lap> laps;         // this session's, in order, the ones that don't count too
    std::optional<Lap> session_best; // the best of those
    double best_at = -std::numeric_limits<double>::infinity(); // the time a new best was set
    std::optional<double> best_before;                         // the best's time before that one, s
    // Against the best lap at the same place on the lap (s, + slower); none without a best lap, an AI line or on the
    // out lap.
    std::optional<double> delta;
    // The delta's rate, s/s (+ losing time now): its change each step, smoothed over half a second; 0 without one.
    double delta_trend = 0;
    // How far round the lap the car is: 0 at the start, 1 back there; none without an AI line.
    std::optional<double> progress;
    bool out_lap() const { return lap == 0; }
};

class LapTimer {
public:
    struct Options {
        int wheels_off_allowed = 2; // the lap stops counting with more wheels than this off the track at once
    };
    // `line` (the layout's AI line) places the car round the lap for the delta and the progress; may be null.
    LapTimer(std::vector<Gate> gates, const ac::AiLine* line, Options options);
    LapTimer(std::vector<Gate> gates, const ac::AiLine* line) : LapTimer(std::move(gates), line, Options{}) {}

    // One physics step: the time at its end (s), where the car's center is (x, z), and how many of its wheels are on
    // surfaces that are not valid track (wheels in the air count as where they last touched).
    void step(double time, double x, double z, int wheels_off);
    // The car put back on its place: the out lap again (the best and last laps and the session's kept).
    void restart();
    // The best lap driven here before (read_best_lap), before the first step. Its trace gives the delta when it is of
    // this line; its sectors are compared when there are as many.
    void set_best(TracedLap best);
    // A new session: restart(), its laps and the last one forgotten; what is best now is what it is driven against.
    void new_session();

    const TracedLap* best() const { return best_ ? &*best_ : nullptr; }
    const TracedLap* session_best() const { return session_best_ ? &*session_best_ : nullptr; }
    const TracedLap* best_before_session() const { return before_ ? &*before_ : nullptr; }
    // Where each split is round the lap, 0..1 (without an AI line, none).
    std::vector<double> splits() const;

    const LapState& state() const { return state_; }
    const std::vector<Gate>& gates() const { return gates_; }
    // The start line's place along the AI line, m (0 without one).
    double start_along() const { return start_along_; }
    double now() const { return last_time_; } // the last step's time, s
    bool has_lines() const { return !gates_.empty(); }

private:
    void start_lap(double at);
    void finish_lap(double at);
    void trace(double x, double z); // the place round the lap, the lap's trace and the delta
    double lap_distance(double along) const;

    std::vector<Gate> gates_;
    std::optional<LineProgress> progress_;
    Options options_;
    LapState state_;
    bool placed_ = false;
    double last_time_ = 0, last_x_ = 0, last_z_ = 0;
    std::optional<double> trend_from_; // the delta at the last step
    double lap_start_ = 0;
    int next_gate_ = 0;
    double start_along_ = 0; // the start line's distance along the AI line
    double lap_far_ = 0;     // the furthest the lap under way has gone round, m
    std::vector<double> trace_; // the lap under way's
    std::optional<TracedLap> best_, session_best_, before_;
};

// "1:41.902"; "41.902" under a minute.
std::string lap_time_text(double seconds);

} // namespace openac::hud
