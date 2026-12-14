#include "openac/light/drops.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

float rain_rate(float intensity) { return 40 * intensity * intensity; }

double fall_speed(double d) { return std::max(0.0, 9.65 - 10.3 * std::exp(-0.6 * d)); }

double mp_lambda(double rate) { return 4.1 * std::pow(std::max(rate, 0.05), -0.21); }

double drops_landing(double rate, double least) {
    const double lambda = mp_lambda(rate);
    double sum = 0;
    constexpr double step = 0.01;
    for (double d = least + step / 2; d < kLargestDrop; d += step) sum += 8000 * std::exp(-lambda * d) * fall_speed(d) * step;
    return sum;
}

RainLanding rain_landing(float intensity) {
    RainLanding g;
    if (intensity <= 0) return g;
    // Drops of 1.5 mm and more (at 10 mm/h about 450 a square metre a second, at 3.6 about 140), landing at 5.5 m/s and
    // more; the smaller ones splash little (ours: left out). A splash's crater, crown and drops last some 40 ms
    // (simulations of raindrops on a pool), its drops thrown up falling back over a tenth of a second or so: lit for a
    // tenth (ours). Its rings spread at about the slowest speed of waves on water (0.23 m/s at wavelengths of 1.7 cm,
    // where gravity and surface tension weigh alike; Le Méhauté), some 7 cm from where it struck in 0.4 s as they fade.
    g.at_once = float(drops_landing(rain_rate(intensity), 1.5) * g.life);
    // A splash throws back as much of the lamps' light as 2 cm^2 of white facing them (a crown about 2 cm across and
    // its drops, water returning a few percent of the light at each face it meets; set by eye).
    g.light = 2e-4f;
    return g;
}

} // namespace openac::light
