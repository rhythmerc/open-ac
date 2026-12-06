#include "openac/feel/vibration_mix.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

namespace {

constexpr double kTau = 6.283185307179586;
constexpr double kLockupHz = 110, kSpinHz = 220, kSlideHz = 400;

double wrap(double p) { return p - std::floor(p); }

// A pulse from a phase (0..1): a rounded square, on for about the first half.
float pulse(double phase) { return float(std::clamp(3 * std::sin(kTau * phase), 0.0, 1.0)); }

float soft_limit(float x) {
    const float a = std::fabs(x);
    if (a <= 0.7f) return x;
    return std::copysign(0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f), x);
}

} // namespace

float VibrationMix::next_random() {
    seed_ ^= seed_ << 13, seed_ ^= seed_ >> 17, seed_ ^= seed_ << 5;
    return float(seed_ & 0xffffff) / float(0x800000) - 1;
}

bool VibrationMix::quiet() const { return last_.push <= 0 && last_.lockup <= 0 && last_.spin <= 0 && last_.slide <= 0; }

void VibrationMix::render(const MixTargets& to, double rate, float* out, int count) {
    if (count <= 0 || rate <= 0) return;
    const MixTargets from = last_;
    const double dt = 1 / rate;
    const float noise_k = float(1 - std::exp(-kTau * 30 * dt)); // the noise low-passed at 30 Hz
    for (int i = 0; i < count; ++i) {
        const float u = float(i + 1) / float(count);
        const auto at = [&](float a, float b) { return a + (b - a) * u; };
        const float push = at(from.push, to.push), lockup = at(from.lockup, to.lockup), spin = at(from.spin, to.spin);
        const float slide = at(from.slide, to.slide);
        float x = 0;
        if (push > 0) x += push * float(std::sin(kTau * push_phase_));
        if (lockup > 0) x += lockup * pulse(judder_phase_) * float(std::sin(kTau * lockup_phase_));
        if (spin > 0) x += spin * (0.4f + 0.6f * pulse(pulse_phase_)) * float(std::sin(kTau * spin_phase_));
        noise_ += noise_k * (next_random() - noise_);
        if (slide > 0) x += slide * std::min(0.4f + 2.5f * std::fabs(noise_), 1.0f) * float(std::sin(kTau * slide_phase_));
        out[i] = soft_limit(x);
        push_phase_ = wrap(push_phase_ + at(from.push_hz, to.push_hz) * dt);
        lockup_phase_ = wrap(lockup_phase_ + kLockupHz * dt);
        spin_phase_ = wrap(spin_phase_ + kSpinHz * dt);
        slide_phase_ = wrap(slide_phase_ + kSlideHz * dt);
        pulse_phase_ = wrap(pulse_phase_ + at(from.spin_rate, to.spin_rate) * dt);
        judder_phase_ += judder_rate_ * dt;
        if (judder_phase_ >= 1) judder_phase_ -= 1, judder_rate_ = 18 * (1 + 0.25 * next_random()); // uneven
    }
    last_ = to;
}

} // namespace openac::feel
