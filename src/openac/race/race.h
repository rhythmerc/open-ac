#pragma once
// A race's referee: the start's lights, each car's distance and laps, the places, the gaps between cars, the finish.
// It knows nothing of physics: it is told each frame how far round the lap each car is. docs/RACE.md "The race".
//
// Distances are along the layout's AI line from the start line. A car's race distance grows as it goes round (its
// grid place, behind the line, is below 0); lap n is from (n - 1) laps' length to n. The race is won by the first
// to cover all its laps; after that each car finishes as it next crosses the line.

#include <cstdint>
#include <string>
#include <vector>

namespace openac::race {

struct Options {
    int laps = 5;
    size_t cars = 1;
    double length = 1000;      // m: the lap's
    double before = 2;         // s from the restart to the first light
};

enum class Phase { Grid, Lights, Racing };

// A car's line in the results.
struct Placing {
    std::string car;
    int position = 0, grid = 0;
    bool finished = false, me = false;
    bool estimated = false; // finished by Race::finish_rest: its time from its pace, not run
    double time = 0;   // s: the winner's race; another's after the winner (0 when laps down or still racing)
    int laps_down = 0; // laps behind the winner
    double best = 0;   // its best lap (0: none)
    bool operator==(const Placing&) const = default;
};
struct Result {
    int laps = 0;
    std::vector<Placing> placings; // in order
    bool operator==(const Result&) const = default;
};

struct Car {
    double distance = 0;     // m covered from the start line (below 0 on the grid; once finished, to its line)
    int lap = 1;             // the lap under way, 1..laps (the last one once finished)
    int position = 1;        // 1: in the lead
    int grid = 0;            // its place as the lights went out (0 before)
    bool finished = false;
    bool estimated = false;  // finished by finish_rest
    double finish = 0;       // s from the start, once finished
    double best = 0, last = 0; // s: its best and last full laps (0: none yet)
};

class Race {
public:
    explicit Race(const Options& options);
    // Back to the grid; the lights' hold after the fifth is drawn from `seed`.
    void restart(uint32_t seed);
    // `dt` seconds on, each car now at `along` metres round the lap from the start line (0..length; below 0: not seen,
    // counted from where it is first seen). A car that jumped (put back on the road) keeps its distance.
    void step(double dt, const std::vector<double>& along);

    Phase phase() const { return phase_; }
    int lights() const { return lit_; }           // lit, 0..5 (0 again when they go out)
    bool started() const { return phase_ == Phase::Racing; }
    double time() const { return now_ - go_; }    // s since the start (below 0 before it)
    int laps() const { return opt_.laps; }
    const Car& car(size_t i) const { return cars_[i]; }
    size_t size() const { return cars_.size(); }
    const std::vector<size_t>& order() const { return order_; } // the cars by position
    bool won() const { return winner_ >= 0; }
    bool winner_is(size_t i) const { return winner_ == int(i); }

    // Once the race is won, each car still racing finished as if it went on at its pace (over the last lap's length
    // of road) to the line it next crosses: the results when the player leaves before the others are in. A car that has
    // not moved stays unfinished.
    void finish_rest();

    // Car i finished as its owner says (driving together: each machine is its own car's authority, docs/MULTIPLAYER.md
    // "Races"): `finish` s from the start, at the end of lap `line`, its best lap `best`. What was counted here for it is
    // put right, and the winner with it.
    void told_finish(size_t i, double finish, int line, double best);

    // The results as they stand, the cars named by `names` (each car's) and `me` the player's.
    Result result(const std::vector<std::string>& names, size_t me) const;

    // How far `behind` is after `ahead` (s; one ahead of the other in the order): the time since `ahead` was where
    // `behind` is now, or between their finishes. `laps` is set to how many laps down it is (then the time is 0).
    double gap(size_t behind, size_t ahead, int& laps) const;

private:
    struct Track {
        std::vector<double> at; // s when it covered each kMark metres from the start line
        double last_along = -1;
    };
    double at(size_t i, double distance) const; // s when car i covered `distance`; -1 if it has not
    void reorder();

    Options opt_;
    std::vector<Car> cars_;
    std::vector<Track> tracks_;
    std::vector<size_t> order_;
    Phase phase_ = Phase::Grid;
    int lit_ = 0, winner_ = -1;
    double now_ = 0, go_ = 1e9, hold_ = 1;
};

} // namespace openac::race
