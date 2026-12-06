#include "openac/feel/road.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

float Bumps::step(double v, bool contact, double rate) {
    if (!(rate > 0)) return size_;
    // A second-order high-pass at 10 Hz (Butterworth, the bilinear transform).
    const double k = std::tan(3.141592653589793 * 10 / rate), q = 0.7071067811865476;
    const double norm = 1 / (1 + k / q + k * k);
    const double b0 = norm, b1 = -2 * norm, b2 = norm, a1 = 2 * (k * k - 1) * norm, a2 = (1 - k / q + k * k) * norm;
    const double x = contact ? v : 0.0;
    const double y = b0 * x + b1 * x1_ + b2 * x2_ - a1 * y1_ - a2 * y2_;
    x2_ = x1_, x1_ = x, y2_ = y1_, y1_ = y;
    // Its size: rising at once (3 ms), falling over 15 ms.
    const double a = std::fabs(y), tau = a > envelope_ ? 0.003 : 0.015;
    envelope_ += (a - envelope_) * (1 - std::exp(-1 / (rate * tau)));
    size_ = float(envelope_);
    return size_;
}

float bumps_amplitude(float size, const RoadSettings& s) {
    if (size <= 0) return 0;
    const float k = std::max(s.bumps_knee, 1e-3f);
    return std::clamp(s.bumps, 0.0f, 1.0f) * s.bumps_most * size * size / (size * size + k * k);
}

SurfaceFeel surface_feel(float gain, float length, double speed, const RoadSettings& s) {
    SurfaceFeel f;
    if (gain <= 0 || length <= 0) return f;
    const double moving = std::clamp((speed - s.speed_least) / std::max(1e-3f, s.speed_full - s.speed_least), 0.0, 1.0);
    f.amplitude = float(moving) * std::clamp(s.surfaces, 0.0f, 1.0f) * s.surfaces_most * std::sqrt(std::min(gain, 1.0f));
    f.hz = float(std::max(speed, 0.0) / length);
    if (f.amplitude <= 0) f.hz = 0;
    return f;
}

} // namespace openac::feel
