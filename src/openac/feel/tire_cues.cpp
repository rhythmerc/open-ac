#include "openac/feel/tire_cues.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

float limit_cue(double x, const TireCueSettings& s) {
    if (x <= s.warn_from) return 0;
    if (x < 1) return float(s.warn_level * (x - s.warn_from) / std::max(1e-3, 1.0 - s.warn_from));
    return float(s.warn_level + (1 - s.warn_level) * std::min((x - 1) / std::max(1e-3f, s.past_full), 1.0));
}

TireCues tire_cues(const std::array<TireInput, 4>& tires, double speed, const TireCueSettings& s) {
    TireCues c;
    const float moving = float(std::clamp((speed - s.speed_least) / std::max(1e-3f, s.speed_full - s.speed_least), 0.0, 1.0));
    if (moving <= 0) return c;
    const float lockup = moving * std::clamp(s.lockup, 0.0f, 1.0f) * s.lockup_most;
    const float spin = moving * std::clamp(s.spin, 0.0f, 1.0f) * s.spin_most;
    const float slide = moving * std::clamp(s.slide, 0.0f, 1.0f) * s.slide_most;
    for (size_t i = 0; i < 4; ++i) {
        const TireInput& t = tires[i];
        if (!t.contact) continue;
        const int hand = int(i % 2); // LF, LR: the left hand
        c.lockup[hand] = std::max(c.lockup[hand], lockup * limit_cue(-t.peak_x, s));
        const float sp = spin * limit_cue(t.peak_x, s);
        if (sp > c.spin[hand]) {
            c.spin[hand] = sp;
            c.spin_rate[hand] = float(10 + 20 * std::clamp(t.peak_x - 1, 0.0, 1.5)); // faster as it spins up
        }
        if (i >= 2) c.slide[hand] = std::max(c.slide[hand], slide * limit_cue(std::fabs(t.peak_y), s));
    }
    return c;
}

} // namespace openac::feel
