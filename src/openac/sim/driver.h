#pragma once
// A driver: the inputs that take a car round a line at its pace. It reads the car's own state (as a person feels it: speed,
// slides, spinning and locked wheels) and nothing of the future but the line. docs/RACE.md "The driver".

#include "openac/sim/car_sim.h"
#include "openac/sim/pace.h"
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
    const Controls& controls() const { return c_; } // the last it gave
    // The car ahead on its way: `gap` m from its front to that one's back (infinite: none), going `speed` m/s along the line.
    // From now until told again.
    void behind(double gap, double speed) { gap_ = gap, gap_speed_ = speed; }
    // After the car was put somewhere else.
    void placed(const CarSim& car);

    double along() const { return along_; }   // where the car is along the line, m
    double off_line() const { return off_; }  // how far left of it, m
    enum class Doing { Racing, Returning, Reversing };
    Doing doing() const { return doing_; }
    bool stuck() const { return stuck_ > 20; } // has not got on for 20 s: to be put back on the road

    // The share of the pace it takes at a place: less where it went wrong before.
    double care(double along) const { return line_.value(care_, along); }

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
    double front_load_ = 0;            // N, smoothed
    std::vector<double> care_;         // at each point of the line
    double minded_ = 0;                // m still to go before it minds another mistake
    double gap_ = std::numeric_limits<double>::infinity(), gap_speed_ = 0; // the car ahead
    Doing doing_ = Doing::Racing;
    double slow_ = 0, reverse_ = 0, stuck_ = 0, far_ = 0; // s not moving, s of reversing left, s without getting on, the furthest it got (m)
    double driven_ = 0; // m since it was placed
    double since_shift_ = 1;
    int shifted_ = 0; // the last shift, up or down
};

} // namespace openac::sim
