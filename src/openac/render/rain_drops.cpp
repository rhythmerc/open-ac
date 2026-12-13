#include "openac/render/rain_drops.h"

#include <algorithm>
#include <cmath>

namespace openac::render {

int rain_drop_count(float intensity, float speed) {
    if (intensity <= 0.005f) return 0;
    // 20,000 drops at 0.6 (heavy rain), fewer as it eases; a third as many at 60 m/s.
    const float n = 20000.0f * std::pow(std::min(intensity / 0.6f, 1.2f), 0.7f) / (1.0f + std::max(speed, 0.0f) / 30.0f);
    return int(std::lround(n));
}

float rain_fall_speed(float intensity) {
    // About 3 m/s for a drizzle's drops, 8.5 m/s for a downpour's.
    const float t = std::clamp(intensity / 0.5f, 0.0f, 1.0f);
    return 3.0f + 5.5f * t * t * (3 - 2 * t);
}

int rain_splash_count(float intensity, float speed) {
    if (intensity <= 0.005f) return 0;
    // 6,000 slots at 0.6 (10,000 splashes a second in the square about the eyes), fewer as it eases; a fifth at 50 m/s.
    const float n = 6000.0f * std::pow(std::min(intensity / 0.6f, 1.2f), 0.7f) / (1.0f + std::max(speed, 0.0f) / 12.0f);
    return int(std::lround(n));
}

} // namespace openac::render
