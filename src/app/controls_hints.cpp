#include "controls_hints.h"

#include <algorithm>

namespace openac::app {

namespace {

// `v` moved towards `to`: a whole fade a kFadeIn up, a kFadeOut down.
void ease(float& v, float to, double dt) {
    v = v < to ? std::min(to, v + float(dt / ControlsHints::kFadeIn)) : std::max(to, v - float(dt / ControlsHints::kFadeOut));
}

} // namespace

void ControlsHints::update(const Input& in, double dt) {
    // The steering hint: done once both grips hold the wheel.
    if (!steer_done_ && in.wheel_held) steer_done_ = true;
    if (steer_done_) since_steer_ += dt;
    // The gears' and the pedals' count only once steering is done, the wheel held: what was pressed before is not
    // their lesson.
    if (steer_done_ && in.wheel_held) {
        if (in.shifted) shift_done_ = true;
        if (in.brake > kPressed) pedal_done_[0] = true;
        if (in.throttle > kPressed) pedal_done_[1] = true;
    }
    if (shift_done_) since_shift_ += dt;
    const bool shift_due = steer_done_ && since_steer_ >= kWait && !shift_done_ && in.wheel_held;
    const bool pedals_due = steer_done_ && since_steer_ >= kWait && shift_done_ && since_shift_ >= kWait && in.wheel_held;
    for (int h = 0; h < 2; ++h) {
        const bool steer = !steer_done_ && in.grip[h] < kGripped;
        ease(shown_.steer[h], steer ? 1.0f : 0.0f, dt);
        ease(shown_.pedal[h], pedals_due && !pedal_done_[h] ? 1.0f : 0.0f, dt);
    }
    ease(shown_.steer_line, !steer_done_ ? 1.0f : 0.0f, dt);
    ease(shown_.shift, shift_due ? 1.0f : 0.0f, dt);
}

bool ControlsHints::showing() const {
    return shown_.steer_line > 0 || shown_.steer[0] > 0 || shown_.steer[1] > 0 || shown_.shift > 0 || shown_.pedal[0] > 0 || shown_.pedal[1] > 0;
}

} // namespace openac::app
