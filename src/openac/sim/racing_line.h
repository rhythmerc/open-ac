#pragma once
// A layout's AI line as a driver uses it: points evenly spaced round the lap, each with the road there (its bend, slope,
// bank, crest, grip and width). docs/RACE.md "The driver".

#include "openac/formats/ac/track.h"
#include "openac/sim/track_collision.h"

#include <optional>
#include <vector>

namespace openac::sim {

struct LinePoint {
    V3 position;              // on the ground
    V3 forward{0, 0, 1};      // level, unit: the way the line goes
    double bend = 0;          // 1/m, + to the left, seen from above
    double slope = 0;         // the rise for each meter forward
    double bank = 0;          // rad: the road's left side up
    double crest = 0;         // 1/m: + over a crest, - through a dip
    double grip = 1;          // the surface's friction
    double kerb = 0;          // 1 on a kerb (a surface keyed KERB: slipperier wet, sim/wet_grip.h), between them 0..1
    double left = 0, right = 0; // m: the road either side
    V3 to_left() const { return {forward.z, 0, -forward.x}; }
};

class RacingLine {
public:
    // None with fewer than three points or 20 m. `ground` gives the heights, bank and grip (null: the line's own heights,
    // level, a grip of 1).
    static std::optional<RacingLine> make(const ac::AiLine& line, const Ground* ground);

    bool loop() const { return loop_; } // it comes back to its start (else a road from one end to the other)
    double length() const { return length_; }
    double step() const { return step_; }
    size_t size() const { return points_.size(); }
    const LinePoint& point(size_t i) const { return points_[i]; }
    double wrap(double along) const;    // into the lap (a road: held to its ends)
    LinePoint at(double along) const;   // between two points
    // Between two of a value kept for each point.
    double value(const std::vector<double>& of, double along) const;

    // The distance along the line nearest a place: over the whole line, or within `reach` of `from`.
    double find(const V3& at) const;
    double near(const V3& at, double from, double reach = 30) const;
    // How far left of the line a place is, m.
    double left_of(const V3& at, double along) const;
    // Where the road was found wider than the AI file's edges (`ground` given to make()): m of the line, and the most.
    double widened() const { return widened_; }
    double widest() const { return widest_; }
    // And where a rail or a wall stands within them, the edge brought in to it: m of the line.
    double narrowed() const { return narrowed_; }

private:
    double project(const V3& at, long first, long count) const;
    void widen(const Ground& ground);
    size_t index(long i) const;
    std::vector<LinePoint> points_;
    double step_ = 2, length_ = 0;
    bool loop_ = true;
    double widened_ = 0, widest_ = 0, narrowed_ = 0;
};

} // namespace openac::sim
