#include "openac/light/cabin.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

namespace gr = gt3r::render;

float open_road(const render::RainDrops& cover, const gr::Vec3& at, const gr::Vec3& ahead) {
    if (cover.cell <= 0) return 1;
    constexpr float kRoof = 2.2f; // metres over the car's origin: higher is a roof, not a wall or a car beside it
    constexpr int kSide = render::RainDrops::kCover;
    const float flat = std::hypot(ahead.x, ahead.z), x = flat > 1e-6f ? ahead.x / flat : 0, z = flat > 1e-6f ? ahead.z / flat : 1;
    int known = 0, open = 0;
    // (From behind the car to ahead of it, farther ahead: what the windscreen sees.)
    for (const float along : {-4.0f, 0.0f, 4.0f, 8.0f, 12.0f}) {
        const int cx = int(std::floor((at.x + x * along - cover.cover_x) / cover.cell)), cz = int(std::floor((at.z + z * along - cover.cover_z) / cover.cell));
        if (cx < 0 || cz < 0 || cx >= kSide || cz >= kSide) continue;
        ++known, open += cover.heights[cz * kSide + cx] < at.y + kRoof;
    }
    return known ? float(open) / float(known) : 1.0f;
}

gr::Vec3 cabin_bounce(const render::Lighting& light, float open) {
    // The share of the sun's light on the ground that reaches what is inside: a road throws back 0.1 to 0.2 of it, and the
    // windows are a third of what a dash or a seat faces; a little more from the sunlit parts of the cabin. Set by eye.
    constexpr float kShare = 0.05f;
    if (!light.linear || light.sun.y <= 0) return {0, 0, 0};
    return light.sun_color * (light.sun_strength * kShare * std::clamp(open, 0.0f, 1.0f));
}

gr::Vec3 ground_light(const render::Lighting& light, float share) {
    if (!light.linear || light.sun.y <= 0) return {0, 0, 0};
    // (The sun on level ground, and on walls facing any way: a third of it over those it can reach.)
    const gr::Vec3 sun = gr::normalize(light.sun);
    const float on = 0.75f * sun.y + 0.25f * std::sqrt(std::max(1 - sun.y * sun.y, 0.0f));
    return (light.sun_color * (light.sun_strength * on) + light.ambient) * share;
}

float cabin_ambient(float night) { return 1 - 0.45f * std::clamp(night, 0.0f, 1.0f); }

} // namespace openac::light
