#include "openac/feel/wheel_lock.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

WheelLockFeel WheelLockCue::update(float turn, float lock, bool held, const WheelLockSettings& s) {
    WheelLockFeel f;
    if (!held || lock <= 0) {
        armed_ = true;
        return f;
    }
    const float strength = std::clamp(s.strength, 0.0f, 1.0f);
    const float to_lock = lock - std::fabs(turn); // degrees left before the lock (negative: past it)
    if (to_lock <= 0) {
        if (armed_) {
            f.click = true, f.click_amplitude = s.click_amplitude * strength, f.click_sharpness = s.click_sharpness;
            armed_ = false;
        }
        const float past = std::clamp(-to_lock / std::max(s.past_full, 1e-3f), 0.0f, 1.0f);
        f.amplitude = (s.past_amplitude + (1 - s.past_amplitude) * past) * strength, f.hz = s.past_hz;
    } else {
        if (to_lock >= std::max(s.rearm, 0.0f)) armed_ = true;
        if (to_lock < s.warning && s.warning > 0) {
            const float k = 1 - to_lock / s.warning; // 0 at the warning's start, 1 at the lock
            f.amplitude = s.warning_amplitude * k * k * strength, f.hz = s.warning_hz;
        }
    }
    f.amplitude = std::clamp(f.amplitude, 0.0f, 1.0f);
    return f;
}

} // namespace openac::feel
