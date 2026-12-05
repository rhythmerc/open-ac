#pragma once
// The steering's force felt through the controllers (docs/FEEL.md): the car's torque at the steering wheel
// (sim::CarState::steering_torque) as a push while the hands turn against it, with its size and how fast they turn,
// and nothing while they turn with it or hold still; on the hand on the side they turn to (the other a little).

namespace openac::feel {

struct SteeringPushSettings {
    float strength = 1;      // 0..1
    float most = 0.2f;       // the push at `torque_full` (under the lock's)
    float torque_full = 8;   // N m at the steering wheel for the most push (straight from nothing up to it)
    float hz = 80;
    float speed_least = 10, speed_full = 90; // degrees a second: felt from, full at (as the square root between)
    float other_hand = 0.5f;  // the other hand's share: both hands meet the resistance
};

struct SteeringPushFeel {
    float amplitude[2] = {}, hz = 0; // left, right
};

class SteeringPush {
public:
    // Each frame, `dt` seconds after the last: the hands' turn (degrees, right +), the torque at the steering wheel
    // (N m, + turning it right) and whether the hands hold the wheel.
    SteeringPushFeel update(float turn, double torque, bool held, double dt, const SteeringPushSettings& s);

private:
    bool was_held_ = false;
    float last_ = 0, speed_ = 0; // the last turn; how fast it turns, degrees a second, right + (smoothed)
};

} // namespace openac::feel
