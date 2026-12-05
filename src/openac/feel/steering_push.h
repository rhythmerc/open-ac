#pragma once
// The steering's force felt through the controllers (docs/FEEL.md): the car's torque at the steering wheel
// (sim::CarState::steering_torque) as a push with its size, whatever the hands do (the tires make it; the hands only
// answer it), on the hand it pushes against (the other a share).

namespace openac::feel {

struct SteeringPushSettings {
    float strength = 0.35f;  // 0..1
    float most = 0.2f;       // the push at `torque_full` and full strength
    float torque_full = 8;   // N m at the steering wheel for the most push (straight from nothing up to it)
    float hz = 80;
    float other_hand = 0.5f; // the other hand's share
};

struct SteeringPushFeel {
    float amplitude[2] = {}, hz = 0; // left, right
};

// The push for a torque at the steering wheel (N m, + turning it right) while the hands hold the wheel.
SteeringPushFeel steering_push(double torque, bool held, const SteeringPushSettings& s);

} // namespace openac::feel
