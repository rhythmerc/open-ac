#pragma once
// The steering's force felt through the controllers (docs/FEEL.md): the car's torque at the steering wheel
// (sim::CarState::steering_torque) as a push with its size, whatever the hands do (the tires make it; the hands only
// answer it), on the hand it pushes against (the other a share).
//
// Its size is a share of the car's own torque at its speed (feel/torque_levels.h: the most it makes with the front tires
// within their grip, measured before the drive; at least `torque_full`), so a car that steers heavier is not held at the
// top through every corner.
// And it goes light as the front tires pass their grip (push_lightness), more than the torque itself falls: on the
// Mazda MX-5 ND the torque is level from half the grip to past it, and falls a tenth after.

namespace openac::feel {

struct SteeringPushSettings {
    float strength = 0.35f;  // 0..1
    float most = 0.2f;       // the push at `torque_full` and full strength
    float torque_full = 8;   // N m at the steering wheel for the most push (straight from nothing up to it); with the
                             // car's own level, the least it is
    float hz = 80;
    float other_hand = 0.5f; // the other hand's share
    bool car_level = true;   // full at the car's own level (feel/torque_levels.h), else at `torque_full`
    // Going light: the push times 1 - `light` × how far the front tires are from `light_from` of their grip to
    // `light_full` (their combined slips over the peak's, 1 at the peak). 0: as the torque alone.
    float light = 0.5f;
    float light_from = 0.8f, light_full = 1.2f;
};

struct SteeringPushFeel {
    float amplitude[2] = {}, hz = 0; // left, right
};

// A front tire, for how far the front tires are past their grip.
struct FrontTire {
    bool contact = false;
    double load = 0;               // N
    double peak_x = 0, peak_y = 0; // its slips over the peak's (sim::WheelState)
};

// The front tires' combined slip over the peak's, the more loaded weighing more (0: neither touching).
float front_grip_used(const FrontTire& left, const FrontTire& right);

// What is left of the push as the front tires pass their grip: 1 up to `light_from`, 1 - `light` from `light_full`.
float push_lightness(float grip_used, const SteeringPushSettings& s);

// A torque level as it is measured (feel/torque_levels.h): the most |torque| made, smoothed over kSmooth, while moving
// with the front tires within their grip (spikes and slides left out).
class CarTorqueLevel {
public:
    static constexpr double kSmooth = 0.2;      // s
    static constexpr double kLeastSpeed = 5;    // m/s
    // Each frame: the torque (N m), the front tires' grip used, the car's speed (m/s), the frame's time (s). The level.
    float update(double torque, float grip_used, double speed, double dt);
    float level() const { return float(level_); }
    void reset() { smooth_ = level_ = 0; }

private:
    double smooth_ = 0, level_ = 0;
};

// The push for a torque at the steering wheel (N m, + turning it right) while the hands hold the wheel: full at
// `full_at` N m (at least s.torque_full; 0: s.torque_full), times `lightness` (push_lightness).
SteeringPushFeel steering_push(double torque, bool held, const SteeringPushSettings& s, float full_at = 0, float lightness = 1);

} // namespace openac::feel
