#include "openac/feel/steering_push.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

SteeringPushFeel SteeringPush::update(float turn, double torque, bool held, double dt, const SteeringPushSettings& s) {
    SteeringPushFeel f;
    if (!held) {
        was_held_ = false, speed_ = 0;
        return f;
    }
    if (was_held_ && dt > 0) {
        constexpr double kSmooth = 0.05; // s
        speed_ += (float((turn - last_) / dt) - speed_) * float(std::min(1.0, dt / kSmooth));
    }
    was_held_ = true, last_ = turn;
    // Turning against the torque (right, +, against a torque turning it left, -, or the other way): the push with how
    // fast; else, holding or turning with it, the hold's share.
    const float moving = speed_ * torque < 0 ? std::sqrt(std::clamp(
        (std::fabs(speed_) - s.speed_least) / std::max(s.speed_full - s.speed_least, 1e-3f), 0.0f, 1.0f)) : 0.0f;
    const float level = std::max(moving, std::clamp(s.hold, 0.0f, 1.0f));
    const float size = std::clamp(float(std::fabs(torque)) / std::max(s.torque_full, 1e-3f), 0.0f, 1.0f);
    const float a = std::clamp(s.most * size * level * std::clamp(s.strength, 0.0f, 1.0f), 0.0f, 1.0f);
    const int side = torque < 0 ? 1 : 0; // the hand the torque pushes against: a torque to the left, the right hand
    f.amplitude[side] = a, f.amplitude[1 - side] = a * std::clamp(s.other_hand, 0.0f, 1.0f);
    f.hz = a > 0 ? s.hz : 0;
    return f;
}

} // namespace openac::feel
