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

float RevLimit::update(double rpm, double top, double throttle, double dt, bool on, const RevLimitSettings& s) {
    if (!on || top <= 0) return reset(), 0.0f;
    if (rpm >= top - RevLimitSettings::kUnder && throttle > RevLimitSettings::kThrottle) since_ = 0;
    else since_ += dt;
    const double left = 1 - (since_ - RevLimitSettings::kHold) / RevLimitSettings::kFall;
    return std::clamp(s.strength, 0.0f, 1.0f) * s.most * float(std::clamp(left, 0.0, 1.0));
}

} // namespace openac::feel
