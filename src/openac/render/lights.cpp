#include "openac/render/lights.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openac::render {

namespace {

float smoothstep(float a, float b, float x) {
    if (b == a) return x < a ? 0.0f : 1.0f;
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// The spot's cone as the shader takes it: the cosines of its edge and of where it is full (2: no cone).
std::pair<float, float> cone(const Light& l) {
    if (l.spot <= 0 || l.spot >= 360) return {2.0f, 2.0f};
    const float half = l.spot * 0.5f * 3.14159265f / 180;
    return {std::cos(half), std::cos(half * std::clamp(l.sharpness, 0.0f, 0.999f))};
}

gr::Vec3 nearest_on(const Light& l, const gr::Vec3& p) {
    const float len2 = gr::dot(l.line, l.line);
    if (len2 <= 0) return l.position;
    const float t = std::clamp(gr::dot(p - l.position, l.line) / len2, 0.0f, 1.0f);
    return l.position + l.line * t;
}

} // namespace

gr::Vec3 light_at(const Light& l, const gr::Vec3& p, const gr::Vec3& n) {
    const gr::Vec3 to = nearest_on(l, p) - p;
    const float d = gr::length(to);
    if (d >= l.range) return {};
    const gr::Vec3 dir = d > 1e-4f ? to * (1 / d) : gr::Vec3{0, 1, 0};
    float k = 1 - smoothstep(l.range * l.gradient, l.range, d);
    if (const auto [outer, inner] = cone(l); outer < 1.5f) k *= smoothstep(outer, inner, -gr::dot(dir, l.direction));
    if (l.cutoff_soft > 0) k *= 1 - smoothstep(l.cutoff, l.cutoff + l.cutoff_soft, -dir.y - l.direction.y);
    k *= 1 + (std::max(gr::dot(n, dir), 0.0f) - 1) * l.concentration;
    return l.color * k;
}

LightGrid build_light_grid(const std::vector<Light>& lights, const gr::Vec3& eyes) {
    constexpr int N = LightGrid::kSide;
    constexpr float T = LightGrid::kTile;
    LightGrid g;
    g.origin_x = std::floor(eyes.x / T) * T - N / 2 * T, g.origin_z = std::floor(eyes.z / T) * T - N / 2 * T;
    // Each tile's lights with their weight at its middle.
    std::vector<std::vector<std::pair<float, uint32_t>>> in(size_t(N) * N);
    // Lights fade out towards the grid's edge (from 3/4 of its half side), so none is cut off there.
    const float half = N / 2 * T;
    for (const Light& in_world : lights) {
        Light l = in_world;
        {
            const gr::Vec3 mid = l.position + l.line * 0.5f;
            const float away = std::max(std::fabs(mid.x - eyes.x), std::fabs(mid.z - eyes.z));
            l.color = l.color * (1 - smoothstep(0.75f * half, 0.95f * half, away));
        }
        const float bright = std::max({l.color.x, l.color.y, l.color.z});
        if (bright <= 0 || l.range <= 0) continue;
        const gr::Vec3 a = l.position, b = l.position + l.line;
        const float lo_x = std::min(a.x, b.x) - l.range, hi_x = std::max(a.x, b.x) + l.range;
        const float lo_z = std::min(a.z, b.z) - l.range, hi_z = std::max(a.z, b.z) + l.range;
        const int x0 = std::max(int(std::floor((lo_x - g.origin_x) / T)), 0), x1 = std::min(int(std::floor((hi_x - g.origin_x) / T)), N - 1);
        const int z0 = std::max(int(std::floor((lo_z - g.origin_z) / T)), 0), z1 = std::min(int(std::floor((hi_z - g.origin_z) / T)), N - 1);
        if (x0 > x1 || z0 > z1) continue;
        const uint32_t index = uint32_t(g.count++);
        const auto [outer, inner] = cone(l);
        const float v[LightGrid::kVec4s * 4] = {
            l.position.x, l.position.y, l.position.z, l.range,
            l.color.x, l.color.y, l.color.z, l.specular,
            l.direction.x, l.direction.y, l.direction.z, outer,
            l.line.x, l.line.y, l.line.z, std::clamp(l.gradient, 0.0f, 0.999f),
            inner, std::clamp(l.concentration, 0.0f, 1.0f), l.cutoff, std::max(l.cutoff_soft, 0.0f)};
        g.data.insert(g.data.end(), std::begin(v), std::end(v));
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) {
                // The tile's nearest point to the light's nearest point: none of it within the range, left out.
                const gr::Vec3 mid{g.origin_x + (x + 0.5f) * T, (a.y + b.y) * 0.5f, g.origin_z + (z + 0.5f) * T};
                const gr::Vec3 near = nearest_on(l, mid);
                const float dx = std::max(std::fabs(near.x - mid.x) - T / 2, 0.0f), dz = std::max(std::fabs(near.z - mid.z) - T / 2, 0.0f);
                const float d = std::sqrt(dx * dx + dz * dz);
                if (d >= l.range) continue;
                in[size_t(z) * N + size_t(x)].push_back({bright * (1 - d / l.range), index});
            }
    }
    g.tiles.assign(size_t(N) * N, 0);
    for (size_t t = 0; t < in.size(); ++t) {
        auto& list = in[t];
        if (list.empty()) continue;
        if (list.size() > size_t(LightGrid::kPerTile)) {
            std::partial_sort(list.begin(), list.begin() + LightGrid::kPerTile, list.end(),
                              [](const auto& p, const auto& q) { return p.first > q.first; });
            list.resize(LightGrid::kPerTile);
        }
        const uint32_t at = uint32_t(g.tiles.size() - size_t(N) * N);
        g.tiles[t] = uint32_t(list.size()) << 24 | at;
        for (const auto& [w, i] : list) g.tiles.push_back(i);
    }
    return g;
}

} // namespace openac::render
