#include "openac/feel/drivetrain.h"

#include <algorithm>

namespace openac::feel {

ShiftKick ShiftWatch::update(int gear, double throttle, double clutch_out, bool on, const ShiftKickSettings& s) {
    const int was = last_;
    last_ = gear;
    if (!on || was == kNone || gear == was || gear < 1 || was < 1) return {};
    const float t = float(std::clamp(throttle, 0.0, 1.0));
    ShiftKick k;
    k.amplitude = std::clamp(s.strength, 0.0f, 1.0f) * s.most * (s.coasting + (1 - s.coasting) * t);
    k.delay = std::max(clutch_out, 0.0);
    return k;
}

float AbsPulse::update(double share, double dt, bool on, const AbsPulseSettings& s) {
    const float now = on ? std::clamp(float(share) / AbsPulseSettings::kFull, 0.0f, 1.0f) : 0.0f;
    level_ = now >= level_ ? now : std::max(now, level_ - float(dt / AbsPulseSettings::kFall));
    return std::clamp(s.strength, 0.0f, 1.0f) * s.most * level_;
}

} // namespace openac::feel
