#pragma once
// Steering from a stick or keys: what the player's thumb asks for, turned into the front wheels' angle the way a driver's
// hands would turn them, so the car (and the steering wheel in it) moves smoothly whatever the stick does.
//
// - The stick's travel past a small dead zone is stretched over the whole range (no step where it starts), then raised
//   to a power: finer near the middle.
// - It moves at most `rate` of its range a second (center to full in 1 / rate seconds), then eases in.
// - Slow (below `low_speed`, and backing up) the stick's range is the car's full lock. Faster (from `high_speed`) it is
//   relative to the way the front axle is going: full stick `target_slip` of the front tires' slip angle of peak grip
//   (TyreSpec friction_limit_angle) either side of it. The stick's middle points the front wheels straight ahead of
//   the car while the rear tires grip, along the front axle's way when they slide (so in a slide the wheels turn into
//   it by themselves), and part way between as the stick leaves its middle or the rear starts to slide: a centered
//   stick does not chase the car's own turning, which swings the wheels past straight and back. Between the two
//   speeds, a blend. Never past the full lock.
//
// A steering wheel (a real one, or the hands on a motion wheel) is not filtered: it is the angle itself. When the hands
// let go of it (`release`), the wheels return to straight ahead of the car, easing over `return_time`, and stay there
// until the stick moves past its dead zone: with the stick centered they do not follow the front axle's way.

#include "openac/sim/car_sim.h"

namespace openac::sim {

struct PadSteeringOptions {
    double dead_zone = 0.08;  // the stick's travel that reads 0
    double gamma = 1.4;       // the response: travel past the dead zone (0..1) to this power
    double rate = 5;          // the most the stick's reading moves a second, in its range (-1..1 is 2)
    double ease = 0.04;       // s: then followed with this time constant
    double target_slip = 0.95; // full stick at speed: this share of the front tires' peak slip angle
    double low_speed = 3, high_speed = 10; // m/s forward: the full lock below, relative to the front axle above
    // How far the stick's middle follows the front axle's way: as far as the stick is off its middle, or as far as the
    // rear tires slide: none below `slide_from` of their slip angle of peak grip, all from `slide_full`.
    double slide_from = 0.8, slide_full = 1.2;
    double return_time = 0.1; // s: a wheel let go returns to straight with this time constant
};

class PadSteering {
public:
    explicit PadSteering(PadSteeringOptions options = {}) : opt_(options) {}

    // The stick's reading (-1 full left .. 1 full right) after `dt` seconds, for this car as it is now: the steering
    // for its Controls (-1 .. 1 of its full lock).
    double update(double stick, double dt, const CarSim& car);
    // The wheels straight again (the car put back on its place).
    void reset() { limited_ = eased_ = free_ = 0, hands_off_ = false; }
    // The hands let go of a wheel at `steer` (-1 .. 1 of the full lock).
    void release(double steer) { limited_ = eased_ = 0, free_ = steer, hands_off_ = true; }
    // A wheel let go and returning to straight (the stick not yet moved).
    bool hands_off() const { return hands_off_; }

    // The stick's reading after the dead zone and the response (-1 .. 1).
    double shaped(double stick) const;

private:
    PadSteeringOptions opt_;
    double limited_ = 0, eased_ = 0; // the shaped reading: rate-limited, then eased
    double free_ = 0;                // a wheel let go: its steering, returning to straight
    bool hands_off_ = false;
};

} // namespace openac::sim
