#pragma once
// Steering from a stick or keys: what the player's thumb asks for, turned into the front wheels' angle the way a driver's
// hands would turn them. The method is Advanced Gamepad Assist's (adam10603/AC-Advanced-Gamepad-Assist, MIT, Copyright
// (c) 2023 Adam D.; THIRD-PARTY-NOTICES.md), written anew for our car; docs/PAD_STEERING.md tells it in words.
//
// - The stick's travel past a small dead zone is stretched over the whole range, raised to a power (finer near the
//   middle), then smoothed (`steering_rate`).
// - Slow (the front axle under 2 m/s, for a 2.5 m wheelbase), the stick turns the wheels over the full lock. From 6 m/s
//   (faded in between) it turns them `stick x limit` from straight ahead, plus the car's own self-steer:
//   - The limit, turning in: the front tires' slip angle of peak grip (TyreSpec friction_limit_angle) x `target_slip`
//     past the front axle's way into the turn, so a full stick works the front tires near their peak. When the car
//     oversteers (the front axle's way swings out), the limit shrinks with it, but by at most 40 .. 75% of the target
//     (`limit_reduction`): a stick held into the turn never turns the wheels the other way.
//   - Countersteering (the stick against the rear's slide, from 4.5 degrees of rear slip, above 10 .. 20 m/s): the
//     limit is the rear axle's way plus a little (`countersteer`), so a full countersteer points the wheels just past
//     where the rear is going and no further.
//   - The self-steer: the wheels turn into a slide by themselves, by the rear axle's slip angle shaped by a power
//     (`self_steer`: 10 degrees of rear slip give about 5 of countersteer, 30 about 22, at most `self_steer_max`),
//     less the car's yaw rate (`damping`), and with `predict` also less its yaw acceleration's coming swing of the
//     front axle (as Gran Turismo 4's slip aid). It fades out as the stick leaves its middle.
//   - Backing up, the limit is the full lock.
//
// A steering wheel (a real one, or the hands on a motion wheel) is not filtered: it is the angle itself. When the hands
// let go of it (`release`), the wheels return to straight ahead of the car, easing over `return_time`, and stay there
// until the stick moves past its dead zone.

#include "openac/sim/car_sim.h"

#include <string>
#include <string_view>

namespace openac::sim {

struct PadSteeringOptions {
    double dead_zone = 0.08;  // the stick's travel that reads 0
    double gamma = 1.4;       // the response: travel past the dead zone (0..1) to this power
    // Advanced Gamepad Assist's settings, at its defaults (its "assist strength" 0.5: from_strength).
    double steering_rate = 0.5;   // the stick's smoothing: higher quicker (0.5: a time constant of about 0.15 s)
    double rate_at_speed = 0;     // the rate's change with speed: - slower, + quicker
    double target_slip = 0.95;    // full stick: this share of the front tires' slip angle of peak grip
    double countersteer = 0.2;    // how far a countersteer may go past the rear axle's way
    double limit_reduction = 5;   // 0 .. 10: how far the limit may shrink as the car oversteers (40 .. 75% of the target)
    double self_steer = 0.37;     // the self-steer's response
    double damping = 0.37;        // the self-steer's damping by the yaw rate
    double self_steer_max = 90;   // degrees: the most the self-steer turns the wheels
    double predict = 0;           // s: the yaw acceleration's look-ahead (Gran Turismo 4's slip aid; 0 off)
    double return_time = 0.1;     // s: a wheel let go returns to straight with this time constant

    // Advanced Gamepad Assist's one slider (0 .. 1, 0.5 its defaults): sets the rate at speed, the self-steer, damping
    // and its most, the limit's reduction, the countersteer and the target slip together; the rest kept from `keep`.
    static PadSteeringOptions from_strength(double strength, PadSteeringOptions keep);
    bool operator==(const PadSteeringOptions&) const = default;
};

// The options as name=number,... (--pad-steering) and back; a name not known, or not a number, is false (`o` unchanged).
// `strength=0..1` sets those its one slider sets (from_strength), where it stands among them.
std::string pad_steering_text(const PadSteeringOptions& o);
bool read_pad_steering(std::string_view text, PadSteeringOptions& o);

class PadSteering {
public:
    explicit PadSteering(PadSteeringOptions options = {}) : opt_(options) {}

    // The stick's reading (-1 full left .. 1 full right) after `dt` seconds, for this car as it is now: the steering
    // for its Controls (-1 .. 1 of its full lock). `brake` (0 .. 1) lets the limit shrink a little less.
    double update(double stick, double dt, const CarSim& car, double brake = 0);
    // The wheels straight again (the car put back on its place).
    void reset();
    // The hands let go of a wheel at `steer` (-1 .. 1 of the full lock).
    void release(double steer) { reset(), free_ = steer, hands_off_ = true; }
    // A wheel let go and returning to straight (the stick not yet moved).
    bool hands_off() const { return hands_off_; }

    const PadSteeringOptions& options() const { return opt_; }
    void set_options(const PadSteeringOptions& o) { opt_ = o; }

    // The stick's reading after the dead zone and the response (-1 .. 1).
    double shaped(double stick) const;

    // A value moved toward a target at a rate in its range's units a second, part in proportion to the distance and
    // part steady (`linearity` 0 .. 1: 1 steady, 0 proportional); Advanced Gamepad Assist's SmoothTowards.
    struct Toward {
        double rate, linearity, range, state;
        double step(double to, double dt, double rate_scale = 1);
    };

private:
    PadSteeringOptions opt_;
    Toward stick_{7, 0.13, 2, 0}, size_{7, 0.13, 2, 0}; // the stick's reading and its size, smoothed
    Toward self_{7, 0.13, 2, 0};                         // the self-steer (of the lock)
    Toward limit_{11, 0.01, 32, 32};                     // the limit, degrees
    Toward counter_{12, 1, 1, 0};                        // how far the player countersteers, 0 .. 1
    double yaw_ = 0, yaw_accel_ = 0;                     // rad/s, rad/s^2 (+ left)
    bool have_yaw_ = false;
    double free_ = 0;                                    // a wheel let go: its steering, returning to straight
    bool hands_off_ = false;
};

} // namespace openac::sim
