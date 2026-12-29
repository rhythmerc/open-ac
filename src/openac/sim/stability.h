#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <functional>
#include <cstddef>

namespace openac::sim {
// Vehicle coordinates: + left, + yaw left. Wheel order LF, RF, LR, RR.
// Experimental independent ESC: yaw reference from steering and wheelbase,
// limited by available lateral acceleration; side-slip feedback opposes spin.
inline std::array<double,4> stability_brakes(int percent, double speed, double lateral,
        double yaw, double steer, double wheelbase, double lateral_grip,
        double front_slip, double rear_slip, bool grounded, double handbrake) {
    std::array<double,4> out{};
    if (percent <= 0 || speed < 6.0 || !grounded || handbrake > 0.05) return out;
    const double strength = std::clamp(percent / 100.0, 0.0, 1.0);
    const double yaw_cap = std::clamp(lateral_grip, 0.4, 2.0) * 9.81 / speed;
    const double target = std::clamp(speed * std::tan(steer) / std::max(1.0, wheelbase), -yaw_cap, yaw_cap);
    const double beta = std::atan2(lateral, speed);
    const double error = target - yaw;
    // In a left spin, velocity points right of the nose (negative beta).
    const double beta_excess = std::copysign(std::max(0.0, std::abs(beta)-0.055), beta);
    const double correction = error + 2.0 * beta_excess;
    const double deadband = 0.10 + 0.10 * (1.0-strength);
    const double excess = std::max(0.0, std::abs(correction)-deadband);
    if (excess == 0) return out;
    const bool oversteer = (yaw * correction < 0 &&
        (std::abs(yaw) > std::abs(target) + deadband || std::abs(beta) > 0.08))
        || (std::abs(beta) > 0.10 && beta * correction > 0);
    const bool understeer = !oversteer && target*correction > 0 &&
        std::abs(front_slip) > std::abs(rear_slip) + 0.025 && std::abs(steer) > 0.025;
    if (!oversteer && !understeer) return out;
    // Opposite yaw: outer front; insufficient yaw: inner rear.
    const size_t wheel = (oversteer ? 0 : 2) + (correction > 0 ? 0 : 1);
    out[wheel] = strength * std::clamp(excess * (oversteer ? 0.65 : 0.35), 0.0, oversteer ? 0.42 : 0.22);
    return out;
}

// Explicit levels run from weakest (1) to strongest (7), irrespective of LUT ordering.
// Default (0) preserves the exact factory limit, including vehicles without a curve.
inline double tc_threshold(double base, const std::vector<float>& levels, int level) {
    if (level <= 0) return base;
    std::vector<double> sorted;
    for (float v : levels) if (std::isfinite(v) && v > 0 && v <= 1) sorted.push_back(v);
    std::sort(sorted.begin(), sorted.end(), std::greater<double>());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    const double t = (std::clamp(level, 1, 7)-1)/6.0;
    if (sorted.size() >= 2) {
        const double p = t * (sorted.size()-1);
        const size_t i = static_cast<size_t>(p);
        return sorted[i] + (sorted[std::min(i+1, sorted.size()-1)]-sorted[i])*(p-i);
    }
    return std::clamp(base*(1.6-1.1*t), 0.025, 0.95);
}
}
