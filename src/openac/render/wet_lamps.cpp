#include "openac/render/wet_lamps.h"

#include <algorithm>
#include <cmath>

namespace openac::render {

namespace {

float smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

} // namespace

float wet_lamps_exponent(float water) { return 60 + 120 * std::clamp(water, 0.0f, 1.0f); }

float wet_lamp_glare(const Light& l, const gr::Vec3& towards) {
    if (l.spot <= 0 || l.spot >= 360) return 1;
    const float half = l.spot * 0.5f * 3.14159265f / 180;
    const float outer = std::cos(half), inner = std::cos(half * std::clamp(l.sharpness, 0.0f, 0.999f));
    const float along = gr::dot(towards, l.direction);
    float in = smoothstep(outer, inner, along);
    if (l.cutoff_soft > 0) in *= 1 - smoothstep(l.cutoff, l.cutoff + l.cutoff_soft, towards.y - l.direction.y);
    return std::max(in, kWetLampGlare * smoothstep(-0.1f, 0.3f, along));
}

std::vector<WetLamp> pick_wet_lamps(const std::vector<Light>& lights, const gr::Vec3& eyes, float road) {
    struct Seen {
        float weight;
        size_t index;
    };
    std::vector<Seen> seen;
    for (size_t i = 0; i < lights.size(); ++i) {
        const Light& l = lights[i];
        if (l.kept) continue;
        const gr::Vec3 at = l.position + l.line * 0.5f;
        if (at.y <= road + 0.05f) continue; // (at or under the road: it lights none of it from above)
        const float bright = std::min(std::max(l.color.x, std::max(l.color.y, l.color.z)), kWetLampMost);
        if (bright <= 0) continue;
        const gr::Vec3 to = eyes - at;
        const float d2 = std::max(gr::dot(to, to), 1e-4f), reach = kWetLampReach * l.range;
        const float glare = wet_lamp_glare(l, to * (1 / std::sqrt(d2)));
        const float weight = bright * std::min(1.0f, reach * reach / d2) * glare;
        if (weight > 1e-4f) seen.push_back({weight, i});
    }
    const size_t n = std::min(seen.size(), size_t(kWetLamps));
    std::partial_sort(seen.begin(), seen.begin() + ptrdiff_t(n), seen.end(), [](const Seen& a, const Seen& b) { return a.weight > b.weight; });
    std::vector<WetLamp> out(n);
    for (size_t k = 0; k < n; ++k) {
        const Light& l = lights[seen[k].index];
        const gr::Vec3 at = l.position + l.line * 0.5f - eyes;
        const bool spot = l.spot > 0 && l.spot < 360;
        const float half = spot ? l.spot * 0.5f * 3.14159265f / 180 : 0.0f;
        const float reach = kWetLampReach * l.range;
        WetLamp& w = out[k];
        w.at[0] = at.x, w.at[1] = at.y, w.at[2] = at.z, w.at[3] = reach * reach;
        const float most = std::max(l.color.x, std::max(l.color.y, l.color.z)), held = most > kWetLampMost ? kWetLampMost / most : 1.0f;
        w.color[0] = l.color.x * held, w.color[1] = l.color.y * held, w.color[2] = l.color.z * held, w.color[3] = spot ? 1.0f : 0.0f;
        w.dir[0] = l.direction.x, w.dir[1] = l.direction.y, w.dir[2] = l.direction.z, w.dir[3] = spot ? std::cos(half) : 2.0f;
        w.cone[0] = spot ? std::cos(half * std::clamp(l.sharpness, 0.0f, 0.999f)) : 2.0f;
        w.cone[1] = l.cutoff, w.cone[2] = l.cutoff_soft, w.cone[3] = 0;
    }
    return out;
}

void wet_lamps_uv(const gr::Vec3& r, float& u, float& v) {
    const float y = std::max(r.y, 0.0f), sum = std::max(std::fabs(r.x) + y + std::fabs(r.z), 1e-6f);
    const float px = r.x / sum, pz = r.z / sum;
    u = (px + pz) * 0.5f + 0.5f, v = (px - pz) * 0.5f + 0.5f;
}

gr::Vec3 wet_lamps_direction(float u, float v) {
    const float a = 2 * u - 1, b = 2 * v - 1;
    const float px = (a + b) * 0.5f, pz = (a - b) * 0.5f;
    return gr::normalize(gr::Vec3{px, std::max(1 - std::fabs(px) - std::fabs(pz), 0.0f), pz});
}

} // namespace openac::render
