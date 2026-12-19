#pragma once
// A driver's way among other cars: where across the road to be over the next stretch, and how fast, with each of them left its
// room; and whom to follow or pass, and on which side. docs/RACE.md "Room for each other".

#include "openac/sim/pace.h"
#include "openac/sim/racing_line.h"

#include <array>
#include <limits>
#include <vector>

namespace openac::sim {

// Another car as a driver sees it.
struct Other {
    double along = 0, off = 0;    // m: where it is along the line, and left of it
    double aim = 0;               // m left of the line: where it is going to be in a second
    double speed = 0, slows = 0;  // m/s along the line; m/s² it loses (0: none, or it gains)
    double length = 4.5, half = 0.9; // m: its own, and half its width
    const Pace* pace = nullptr;   // how fast it would go on (null: as it goes now)
    double share = 1;             // of that
    size_t who = 0;               // its number: the same from one look to the next
    bool person = false;          // the player, or a car not racing (off the road, back onto it): given more room, for what
                                  // they do is not known
    bool minded = false;          // the plan's: it is followed, not passed
};

class Planner {
public:
    static constexpr int kPoints = 48;
    Planner(const RacingLine& line, const CarLimits& limits, const Pace& pace) : line_(line), limits_(limits), pace_(pace) {}

    struct Self {
        double along = 0, off = 0, slope = 0; // slope: m further left for each meter along
        double speed = 0, length = 4.5, half = 0.9;
        double drawn = 0; // m left of the line: where it goes with nobody in the way
        double sets_up = 7, turns_in = 40, drifts = 0; // back to the line before a bend: Nature's
        double seeks = 0;                              // m more clear road ahead, for another lane on a straight: Nature's (0 never)
        double defends = 0;                            // s: a car so close behind is covered at the next bend: Nature's (0 never)
    };
    // A plan from here, `care` a share of the speed for each point of the line. Sets `minded` in `others`. None (active() false)
    // when nobody is near and the car is on the line.
    void make(const Self& me, std::vector<Other>& others, const std::vector<double>& care);
    void clear() { active_ = false, side_ = 0, whom_ = kNobody, seek_ = std::numeric_limits<double>::quiet_NaN(), cover_ = 0; }
    bool active() const { return active_; }

    // The plan at a place along the line.
    struct At {
        double off = 0, slope = 0, bend = 0; // m left of the line; its change for each meter; the way's own bend, 1/m, + left
        double speed = 0, push = 0;          // m/s; m/s²
    };
    At at(double along) const;
    int side() const { return side_; } // passing: 1 on the left, -1 on the right, 0 not
    int covers() const { return cover_; } // defending: the inside it holds, 1 the left, -1 the right, 0 not
    int defended() const { return defended_; } // how often it has, so far
    double slower() const; // covering: the least share of the line's pace its plan takes it at, to the apex (else 1)

private:
    static constexpr size_t kNobody = size_t(-1);
    struct Way {
        std::array<double, kPoints> off{}, bend{}, speed{}, time{};
        double gets = 0;      // m along within the time looked ahead
        bool holds = true;    // room everywhere, and its speed can be reached
        bool passes = false;  // a way past another
        std::vector<char> minds;
    };
    void speeds(const Self& me, Way& w) const;
    void smooth(const Self& me, Way& w, const std::array<double, kPoints>& lo, const std::array<double, kPoints>& hi) const;
    void try_way(const Self& me, const std::vector<Other>& others, int side, bool early, Way& w);
    int defend(const Self& me, const std::vector<Other>& others); // the inside to cover, or 0; cover_to_ set
    double place(size_t other, double t, double& off, const Other& o) const; // where it is then, m ahead of the plan's start

    const RacingLine& line_;
    const CarLimits& limits_;
    const Pace& pace_;
    bool active_ = false;
    int side_ = 0;
    size_t whom_ = kNobody;
    double from_ = 0, step_ = 4;
    std::array<LinePoint, kPoints> road_{};
    std::array<double, kPoints> care_{};
    Way way_, tried_;
    static constexpr int kTimes = 33;
    static constexpr double kTime = 0.2; // s
    std::vector<std::array<double, kTimes>> places_; // each other car's, m ahead of the plan's start
    double held_ = 0;                                // m left of the line: the lane it holds on a straight
    double seek_ = std::numeric_limits<double>::quiet_NaN(); // and the one it is going to, for the clear road ahead (none: NaN)
    mutable std::vector<double> bends_;              // smooth()'s: how much each point of the line ahead is a bend (0..1)
    int cover_ = 0;                                  // defend()'s side, held until the line passes `cover_to_` (the bend's apex)
    double cover_to_ = 0, cover_off_ = 0; // and the most in it goes from where it was, m left of the line
    int defended_ = 0;
};

} // namespace openac::sim
