#pragma once
// A driver: the inputs that take a car round a line at its pace. It reads the car's own state (as a person feels it: speed,
// slides, spinning and locked wheels) and nothing of the future but the line. docs/RACE.md "The driver".

#include "openac/sim/car_sim.h"
#include "openac/sim/nature.h"
#include "openac/sim/pace.h"
#include "openac/sim/passing.h"
#include "openac/sim/racing_line.h"

#include <limits>

namespace openac::sim {

class Driver {
public:
    // All three outlive it. `limits` and `pace` are of the same car.
    Driver(const RacingLine& line, const CarLimits& limits, const Pace& pace);

    // The inputs for the car's next step (CarSim::kStep); decided anew every kEvery steps.
    static constexpr int kEvery = 4;
    const Controls& step(const CarSim& car);
    // The same while it is held on the grid: on the brake, the clutch down. `revs` (the lights are coming on): the engine
    // at the revs it starts with (Nature's `revs`).
    const Controls& wait(const CarSim& car, bool revs);
    const Controls& controls() const { return c_; } // the last it gave
    // The cars around it, as they are now: until told again it takes them to go on as they do.
    void see(const std::vector<Other>& others);
    double aim() const; // m left of the line: where it is going to be in a second
    bool follows() const { return follows_; } // held up by one ahead
    int passing() const { return doing_ == Doing::Racing ? planner_.side() : 0; } // 1 on the left, -1 on the right
    int defended() const { return planner_.defended(); } // how often it has covered a bend's inside
    double covering() const { return doing_ == Doing::Racing ? planner_.slower() : 1; } // Planner::slower
    // Another car touches it: what goes wrong in the next seconds is not its own mistake.
    void touched() { touched_ = 3; }
    // After the car was put somewhere else: on the grid (`start`), or back on the road.
    void placed(const CarSim& car, bool start = true);

    double along() const { return along_; }   // where the car is along the line, m
    double off_line() const { return off_; }  // how far left of it, m
    enum class Doing { Racing, Returning, Reversing };
    Doing doing() const { return doing_; }
    bool stuck() const { return stuck_ > 20; } // has not got on for 20 s: to be put back on the road

    // The share of the pace it takes at a place: less where it went wrong before.
    double care(double along) const { return line_.value(care_, along); }
    // Who it is: from the next placed() on.
    void set_nature(const Nature& n) { nature_ = n; }
    const Whims& whims() const { return whims_; }

private:
    void decide(const CarSim& car);
    void remember(double v, double share); // what went wrong here: a share less speed on the way to it from now on
    int gear(const CarSim& car, double v, double busy) const; // the one it wants; busy: the share of the grip the turn takes

    const RacingLine& line_;
    const CarLimits& limits_;
    const Pace& pace_;
    Controls c_;
    int count_ = 0;
    double along_ = -1, off_ = 0;
    double steer_ = 0;                 // rad, the front wheels', + left
    double gas_most_ = 1, brake_most_ = 1; // what wheelspin and locking leave
    double gas_was_ = 0, brake_was_ = 0;   // the last given (in the wet each changes only so fast)
    double front_load_ = 0;            // N, smoothed
    std::vector<double> care_;         // at each point of the line
    double minded_ = 0;                // m still to go before it minds another mistake
    double touched_ = 0;               // s left of what a touch excuses
    Nature nature_;
    Whims whims_;
    double waited_ = 0;                // s beside the road, for those coming
    Planner planner_;
    std::vector<Other> others_;
    double planned_ = 1, gone_ = 0;    // s since its plan was made, and since it was told of the others
    bool follows_ = false;
    double speed_ = 0;                 // m/s, forward
    double half_ = 0.9, long_ = 4.5;   // m: half the car's width, its length
    Doing doing_ = Doing::Racing;
    double slow_ = 0, reverse_ = 0, stuck_ = 0, far_ = 0; // s not moving, s of reversing left, s without getting on, the furthest it got (m)
    double blocked_ = 0; // s stopped behind one that stands
    double driven_ = 0; // m since it was placed
    bool starting_ = true; // from the start until the first bend: it looks for clear road round those ahead (Nature's `seeks`)
    double since_shift_ = 1;
    int shifted_ = 0; // the last shift, up or down
};

} // namespace openac::sim
