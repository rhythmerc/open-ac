#include "openac/feel/impacts.h"

#include <algorithm>
#include <cmath>

namespace openac::feel {

namespace {

// 0 at `least`, 1 at `full`, as the square root between; below `least` negative (not felt).
float reach(float v, float least, float full) {
    if (!(v >= least)) return -1;
    return std::sqrt(std::clamp((v - least) / std::max(full - least, 1e-3f), 0.0f, 1.0f));
}

} // namespace

void hand_shares(float side, float across, float out[2]) {
    const float s = std::clamp(side, -1.0f, 1.0f), loss = std::clamp(across, 0.0f, 1.0f) * std::fabs(s);
    out[0] = s >= 0 ? 1 : 1 - loss; // left
    out[1] = s <= 0 ? 1 : 1 - loss; // right
}

HitFeel hit_feel(float speed, float side, const ImpactSettings& s) {
    HitFeel f;
    const float x = reach(speed, s.hit_least, s.hit_full);
    const float strength = std::clamp(s.hits, 0.0f, 1.0f);
    if (x < 0 || strength <= 0) return f;
    // The click at full scale at the settings' middle (0.5) for the hardest: the runtime overdrives its clicks, so
    // even a small one is clearly felt.
    const float click = std::min(1.0f, 2 * strength * (s.click_least + (1 - s.click_least) * x));
    float share[2];
    hand_shares(side, s.across, share);
    for (int h = 0; h < 2; ++h) f.click[h] = click * share[h];
    if (x >= s.thump_from) {
        const float t = (x - s.thump_from) / std::max(1 - s.thump_from, 1e-3f);
        const float thump = strength * s.thump_most * x;
        for (int h = 0; h < 2; ++h) f.thump[h] = thump * share[h];
        f.thump_seconds = s.thump_short + (s.thump_long - s.thump_short) * t;
    }
    return f;
}

ScrapeFeel scrape_feel(bool touching, float speed, float side, const ImpactSettings& s) {
    ScrapeFeel f;
    const float x = touching ? reach(speed, s.scrape_least, s.scrape_full) : -1;
    if (x < 0) return f;
    // Felt from the least slide on (a faint grind), not from nothing.
    const float a = std::clamp(s.scrapes, 0.0f, 1.0f) * s.scrape_most * (0.15f + 0.85f * x);
    float share[2];
    hand_shares(side, s.across, share);
    for (int h = 0; h < 2; ++h) f.amplitude[h] = a * share[h];
    return f;
}

} // namespace openac::feel
