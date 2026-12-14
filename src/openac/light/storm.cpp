#include "openac/light/storm.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

float flash_reach(float distance) {
    const float d = std::max(distance, 1500.0f) / 1500;
    return 1 / (d * d);
}

float Strike::flash(double t) const {
    const double since = t - at;
    if (since < 0 || since > 1.5) return 0;
    float sum = 0;
    for (int k = 0; k < strokes && k < int(stroke_at.size()); ++k) {
        const double s = since - double(stroke_at[size_t(k)]);
        if (s < 0) continue;
        // (a stroke's light: up in a millisecond, its continuing current falling over about 60 ms; the later strokes a
        // little weaker)
        sum += float(std::min(1.0, s / 0.002) * std::exp(-s / 0.06)) * (k == 0 ? 1.0f : 0.75f);
    }
    return std::min(sum, 1.5f) * energy * flash_reach(distance) * (ground ? 1.0f : 0.5f);
}

float Strike::channel(double t, bool branches) const {
    const double since = t - at;
    if (since < 0 || since > channel_ends()) return 0;
    float sum = 0;
    const int n = branches ? 1 : std::clamp(strokes, 1, 4);
    for (int k = 0; k < n; ++k) {
        const double s = since - double(stroke_at[size_t(k)]);
        if (s < 0) continue;
        sum += float(std::min(1.0, s / 0.002) * std::exp(-s / 0.06)) * (k == 0 ? 1.0f : 0.85f);
    }
    const double last = since - double(stroke_at[size_t(n - 1)]);
    if (last > 0) sum = std::max(sum, float(0.12 * std::exp(-last / 0.1)));
    return std::min(sum, 1.0f);
}

void Storm::set_strength(float strength) {
    strength = std::clamp(strength, 0.0f, 1.0f);
    if (strength == strength_) return;
    strength_ = strength;
    next_at_ = -1; // (drawn again at the new rate from now)
}

float Storm::uniform() {
    // xorshift32
    rng_ ^= rng_ << 13, rng_ ^= rng_ >> 17, rng_ ^= rng_ << 5;
    return float(rng_ >> 8) / float(1u << 24);
}

Strike Storm::next(double after) {
    Strike s;
    // The time to it: a Poisson process at the storm's rate.
    const float rate = (kRarest + (kMost - kRarest) * std::pow(strength_, 1.5f)) / 60; // a second
    s.at = after - std::log(std::max(1e-6f, 1 - uniform())) / rate;
    // Where: evenly over the ring from the nearest it comes to kHeardReach (so most are far); or, its core's share,
    // over the ring from the nearest to kCoreReach. One near enough to be seen too soon after the last is farther off.
    const float nearest = kFarthestNear + (kNearestNear - kFarthestNear) * strength_;
    const bool core = uniform() < kCoreShare * strength_ * strength_ && nearest < kCoreReach;
    const auto ring = [&](float from, float to) { return std::sqrt(from * from + uniform() * (to * to - from * from)); };
    s.distance = core ? ring(nearest, kCoreReach) : ring(nearest, kHeardReach);
    if (s.distance < kBoltReach) {
        if (s.at - last_seen_ < kLeastSeenApart) s.distance = ring(kBoltReach, kHeardReach);
        else last_seen_ = s.at;
    }
    s.bearing = 360 * uniform();
    s.ground = uniform() < (core ? kCoreGround : kGroundShare);
    s.energy = 0.6f + uniform();
    // Its strokes: one within the clouds; to the ground 1 to 4, 40 to 60 ms apart (each later one less likely).
    s.strokes = 1;
    if (s.ground)
        while (s.strokes < 4 && uniform() < 0.65f) {
            s.stroke_at[size_t(s.strokes)] = s.stroke_at[size_t(s.strokes - 1)] + 0.04f + 0.02f * uniform();
            ++s.strokes;
        }
    s.variant = std::min(int(uniform() * kThunderVariants), kThunderVariants - 1);
    s.seed = rng_;
    return s;
}

std::vector<Strike> Storm::step(double seconds) {
    std::vector<Strike> out;
    const double to = clock_ + std::max(seconds, 0.0);
    if (strength_ > 0) {
        if (next_at_ < 0) pending_ = next(clock_), next_at_ = pending_.at;
        while (next_at_ < to) {
            out.push_back(pending_);
            pending_ = next(next_at_), next_at_ = pending_.at;
        }
    }
    clock_ = to;
    return out;
}

} // namespace openac::light
