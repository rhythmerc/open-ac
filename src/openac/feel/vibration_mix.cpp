#include "openac/feel/vibration_mix.h"

#include "openac/feel/road.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

namespace {

constexpr double kTau = 6.283185307179586;
constexpr double kLockupHz = 110, kSpinHz = 220, kSlideHz = 400, kRoadHz = 160, kScrapeHz = 250, kThumpHz = 70, kKickHz = 90, kAbsHz = 120, kLimiterHz = 180;
constexpr double kKickFall = 0.025, kAbsKnock = 0.025, kLimiterKnock = 0.018; // s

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

bool VibrationMix::quiet() const {
    return last_.push <= 0 && last_.lockup <= 0 && last_.spin <= 0 && last_.slide <= 0 && last_.surface <= 0 &&
           last_.scrape <= 0 && last_.abs <= 0 && last_.limiter <= 0 && thump_ < 1e-3f && kick_wait_ < 0 && kick_age_ < 0 && bump_ <= 0 && bumps_at_ + 1 >= double(bumps_.size());
}

void VibrationMix::add_bumps(const float* amplitude, int count, double rate) {
    if (count <= 0 || !(rate > 0)) return;
    bumps_rate_ = rate;
    // What has played let go; past kBumpsHeld behind, the oldest dropped (playing kept a frame or so behind).
    const size_t done = size_t(std::max(0.0, std::floor(bumps_at_)));
    bumps_.erase(bumps_.begin(), bumps_.begin() + std::min(done, bumps_.size()));
    bumps_at_ -= double(done);
    bumps_.insert(bumps_.end(), amplitude, amplitude + count);
    const double most = kBumpsHeld * rate;
    if (double(bumps_.size()) - bumps_at_ > most) bumps_at_ = double(bumps_.size()) - most;
}

void VibrationMix::thump(float amplitude, float seconds) {
    if (!(amplitude > thump_) || !(seconds > 0)) return;
    thump_ = amplitude, thump_fall_ = float(std::log(3.0) / seconds);
}

void VibrationMix::kick(float amplitude, double delay) {
    if (!(amplitude > 0) || (kick_wait_ >= 0 && amplitude <= kick_)) return;
    kick_ = amplitude, kick_wait_ = std::max(delay, 0.0), kick_age_ = -1;
}

void VibrationMix::render(const MixTargets& to, double rate, float* out, int count) {
    if (count <= 0 || rate <= 0) return;
    const MixTargets from = last_;
    const double dt = 1 / rate;
    const float noise_k = float(1 - std::exp(-kTau * 30 * dt)); // the noise low-passed at 30 Hz
    const float grit_k = float(1 - std::exp(-kTau * 120 * dt));  // the scrape's at 120 Hz
    const float thump_k = float(std::exp(-double(thump_fall_) * dt));
    for (int i = 0; i < count; ++i) {
        const float u = float(i + 1) / float(count);
        const auto at = [&](float a, float b) { return a + (b - a) * u; };
        const float push = at(from.push, to.push), lockup = at(from.lockup, to.lockup), spin = at(from.spin, to.spin);
        const float slide = at(from.slide, to.slide), surface = at(from.surface, to.surface);
        const float surface_hz = at(from.surface_hz, to.surface_hz), scrape = at(from.scrape, to.scrape), abs = at(from.abs, to.abs);
        const float limiter = at(from.limiter, to.limiter);
        // The bumps: between the two around where playing is; past the last, it fades (15 ms) until more come.
        const size_t b = size_t(bumps_at_);
        if (b + 1 < bumps_.size()) {
            const float f = float(bumps_at_ - double(b));
            bump_ = bumps_[b] + (bumps_[b + 1] - bumps_[b]) * f;
            bumps_at_ += bumps_rate_ * dt;
        } else {
            bump_ *= float(std::exp(-dt / 0.015));
        }
        float x = 0;
        float road = bump_;
        if (surface > 0 && surface_hz <= SurfaceFeel::kPulsesUpTo) road += surface * pulse(surface_phase_);
        if (road > 0) x += road * float(std::sin(kTau * road_phase_));
        if (surface > 0 && surface_hz > SurfaceFeel::kPulsesUpTo) x += surface * float(std::sin(kTau * surface_phase_));
        if (push > 0) x += push * float(std::sin(kTau * push_phase_));
        if (lockup > 0) x += lockup * pulse(judder_phase_) * float(std::sin(kTau * lockup_phase_));
        if (spin > 0) x += spin * (0.4f + 0.6f * pulse(pulse_phase_)) * float(std::sin(kTau * spin_phase_));
        noise_ += noise_k * (next_random() - noise_);
        if (slide > 0) x += slide * std::min(0.4f + 2.5f * std::fabs(noise_), 1.0f) * float(std::sin(kTau * slide_phase_));
        grit_ += grit_k * (next_random() - grit_);
        if (scrape > 0) x += scrape * std::min(0.3f + 3.0f * std::fabs(grit_), 1.0f) * float(std::sin(kTau * scrape_phase_));
        if (thump_ >= 1e-3f) x += thump_ * float(std::sin(kTau * thump_phase_)), thump_ *= thump_k;
        else thump_ = 0;
        // The kick: waiting, then a knock (its tone from its start: the same knock each time).
        if (kick_wait_ >= 0 && (kick_wait_ -= dt) < 0) kick_age_ = 0;
        if (kick_age_ >= 0) {
            const double rise = 1 / kKickHz;
            const double e = kick_age_ < rise ? std::sin(kTau / 4 * kick_age_ / rise) : std::exp(-(kick_age_ - rise) / kKickFall);
            x += kick_ * float(e * std::sin(kTau * kKickHz * kick_age_));
            kick_age_ += dt;
            if (kick_age_ > rise + 6 * kKickFall) kick_age_ = -1;
        }
        // The ABS's knocks: a burst of kAbsKnock at the start of each cycle, rounded (half a sine) and its tone from its start.
        const double knock = abs_phase_ / kAbsPace;
        if (abs > 0 && knock < kAbsKnock) x += abs * float(std::sin(kTau / 2 * knock / kAbsKnock) * std::sin(kTau * kAbsHz * knock));
        abs_phase_ = wrap(abs_phase_ + kAbsPace * dt);
        // The rev limiter's, the first at once.
        const double stutter = limiter_phase_ / kLimiterPace;
        if (limiter > 0 && stutter < kLimiterKnock) x += limiter * float(std::sin(kTau / 2 * stutter / kLimiterKnock) * std::sin(kTau * kLimiterHz * stutter));
        limiter_phase_ = limiter > 0 ? wrap(limiter_phase_ + kLimiterPace * dt) : 0;
        out[i] = soft_limit(x);
        push_phase_ = wrap(push_phase_ + at(from.push_hz, to.push_hz) * dt);
        lockup_phase_ = wrap(lockup_phase_ + kLockupHz * dt);
        spin_phase_ = wrap(spin_phase_ + kSpinHz * dt);
        slide_phase_ = wrap(slide_phase_ + kSlideHz * dt);
        road_phase_ = wrap(road_phase_ + kRoadHz * dt);
        scrape_phase_ = wrap(scrape_phase_ + kScrapeHz * dt);
        thump_phase_ = thump_ > 0 ? wrap(thump_phase_ + kThumpHz * dt) : 0;
        surface_phase_ = wrap(surface_phase_ + std::min(double(surface_hz), 300.0) * dt);
        pulse_phase_ = wrap(pulse_phase_ + at(from.spin_rate, to.spin_rate) * dt);
        judder_phase_ += judder_rate_ * dt;
        if (judder_phase_ >= 1) judder_phase_ -= 1, judder_rate_ = 18 * (1 + 0.25 * next_random()); // uneven
    }
    last_ = to;
}

} // namespace openac::feel
