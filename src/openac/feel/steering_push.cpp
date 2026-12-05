#include "openac/feel/steering_push.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

SteeringPushFeel steering_push(double torque, bool held, const SteeringPushSettings& s) {
    SteeringPushFeel f;
    if (!held) return f;
    const float size = std::clamp(float(std::fabs(torque)) / std::max(s.torque_full, 1e-3f), 0.0f, 1.0f);
    const float a = std::clamp(s.most * size * std::clamp(s.strength, 0.0f, 1.0f), 0.0f, 1.0f);
    const int side = torque < 0 ? 1 : 0; // the hand the torque pushes against: a torque to the left, the right hand
    f.amplitude[side] = a, f.amplitude[1 - side] = a * std::clamp(s.other_hand, 0.0f, 1.0f);
    f.hz = a > 0 ? s.hz : 0;
    return f;
}

} // namespace openac::feel
