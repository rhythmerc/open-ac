#include "openac/feel/wheel_lock.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

WheelLockFeel WheelLockCue::update(float turn, float lock, bool held, double dt, const WheelLockSettings& s) {
    WheelLockFeel f;
    if (!held || lock <= 0) {
        armed_ = true, was_held_ = false, speed_ = 0;
        return f;
    }
    // How fast the hands turn away from the middle (towards the lock), smoothed over about 50 ms.
    const float out = std::fabs(turn);
    if (was_held_ && dt > 0) {
        constexpr double kSmooth = 0.05;
        const float raw = float((out - last_) / dt);
        speed_ += (raw - speed_) * float(std::min(1.0, dt / kSmooth));
    }
    was_held_ = true, last_ = out;
    const float moving = std::clamp((speed_ - s.speed_least) / std::max(s.speed_full - s.speed_least, 1e-3f), 0.0f, 1.0f);

    const float strength = std::clamp(s.strength, 0.0f, 1.0f);
    const float to_lock = lock - out; // degrees left before the lock (negative: past it)
    float a = 0;
    if (to_lock <= 0) {
        if (armed_) {
            f.click = true, f.click_amplitude = s.click_amplitude * strength, f.click_sharpness = s.click_sharpness;
            armed_ = false;
        }
        const float past = std::clamp(-to_lock / std::max(s.past_full, 1e-3f), 0.0f, 1.0f);
        a = s.past_amplitude + (1 - s.past_amplitude) * past;
    } else {
        if (to_lock >= std::max(s.rearm, 0.0f)) armed_ = true;
        if (to_lock < s.warning && s.warning > 0) {
            const float k = 1 - to_lock / s.warning; // 0 at the warning's start, 1 at the lock
            a = s.warning_amplitude * k * k;
        }
    }
    a = std::clamp(a * moving * strength, 0.0f, 1.0f);
    const int side = turn >= 0 ? 1 : 0; // the hand on the side the wheel turns to
    f.amplitude[side] = a, f.amplitude[1 - side] = a * std::clamp(s.other_hand, 0.0f, 1.0f);
    f.hz = a > 0 ? s.hz : 0;
    return f;
}

} // namespace openac::feel
