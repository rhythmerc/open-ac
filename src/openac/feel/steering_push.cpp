#include "openac/feel/steering_push.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

float front_grip_used(const FrontTire& left, const FrontTire& right) {
    double sum = 0, weight = 0;
    for (const FrontTire* t : {&left, &right}) {
        if (!t->contact) continue;
        const double w = std::max(t->load, 1.0);
        sum += w * std::hypot(t->peak_x, t->peak_y), weight += w;
    }
    return weight > 0 ? float(sum / weight) : 0.0f;
}

float push_lightness(float grip_used, const SteeringPushSettings& s) {
    const float span = std::max(s.light_full - s.light_from, 1e-3f);
    const float past = std::clamp((grip_used - s.light_from) / span, 0.0f, 1.0f);
    return 1 - std::clamp(s.light, 0.0f, 1.0f) * past;
}

float CarTorqueLevel::update(double torque, float grip_used, double speed, double dt) {
    smooth_ += (std::fabs(torque) - smooth_) * std::clamp(dt / kSmooth, 0.0, 1.0);
    if (speed >= kLeastSpeed && grip_used < 1) level_ = std::max(level_, smooth_);
    return float(level_);
}

SteeringPushFeel steering_push(double torque, bool held, const SteeringPushSettings& s, float full_at, float lightness) {
    SteeringPushFeel f;
    if (!held) return f;
    const float full = std::max({s.torque_full, full_at, 1e-3f});
    const float size = std::clamp(float(std::fabs(torque)) / full, 0.0f, 1.0f);
    const float a = std::clamp(s.most * size * std::clamp(s.strength, 0.0f, 1.0f) * std::clamp(lightness, 0.0f, 1.0f), 0.0f, 1.0f);
    const int side = torque < 0 ? 1 : 0; // the hand the torque pushes against: a torque to the left, the right hand
    f.amplitude[side] = a, f.amplitude[1 - side] = a * std::clamp(s.other_hand, 0.0f, 1.0f);
    f.hz = a > 0 ? s.hz : 0;
    return f;
}

} // namespace openac::feel
