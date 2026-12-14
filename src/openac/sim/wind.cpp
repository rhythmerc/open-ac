#include "openac/sim/wind.h"

namespace openac::sim {

double gust(double seconds) {
    // (amplitudes summing to 1; periods that never line up again within a session)
    constexpr double kTau = 6.283185307179586;
    const double t = seconds;
    const double wave = 0.5 * std::sin(kTau * t / 37 + 0.7) + 0.3 * std::sin(kTau * t / 14.3 + 2.1) + 0.2 * std::sin(kTau * t / 6.1 + 4.4);
    return 1 + kGusts * wave;
}

V3 Wind::at(double seconds) const {
    if (speed <= 0) return {};
    const double a = heading * 3.14159265358979 / 180;
    const double s = speed * (gusts ? gust(seconds) : 1.0);
    return {std::sin(a) * s, 0, std::cos(a) * s};
}

} // namespace openac::sim
