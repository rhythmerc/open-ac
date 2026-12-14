#include "openac/render/lights.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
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

namespace {

// IEEE half precision, rounded to nearest (what the shader's unpackHalf2x16 reads).
uint32_t half_of(float f) {
    uint32_t x;
    std::memcpy(&x, &f, 4);
    const uint32_t sign = (x >> 16) & 0x8000u;
    const int exp = int((x >> 23) & 0xff) - 127 + 15;
    uint32_t mant = x & 0x7fffffu;
    if (exp >= 31) return sign | 0x7bffu; // the largest
    if (exp <= 0) {
        if (exp < -10) return sign;
        mant |= 0x800000u;
        const int shift = 14 - exp;
        return sign | ((mant + (1u << (shift - 1))) >> shift);
    }
    const uint32_t h = sign | uint32_t(exp) << 10 | (mant >> 13);
    return h + ((mant >> 12) & 1u); // (a carry into the exponent is right)
}
uint32_t halves(float a, float b) { return half_of(a) | half_of(b) << 16; }
uint32_t unorms(float a, float b, float c, float d) {
    auto u = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); };
    return u(a) | u(b) << 8 | u(c) << 16 | u(d) << 24;
}
uint32_t bits(float f) {
    uint32_t x;
    std::memcpy(&x, &f, 4);
    return x;
}

// The share of its colour `l` gives at `p` (as light_at, with the surface facing it).
float share_at(const Light& l, float outer, float inner, const gr::Vec3& p) {
    const gr::Vec3 to = nearest_on(l, p) - p;
    const float d = gr::length(to);
    if (d >= l.range) return 0;
    const gr::Vec3 dir = d > 1e-4f ? to * (1 / d) : gr::Vec3{0, 1, 0};
    float k = 1 - smoothstep(l.range * l.gradient, l.range, d);
    if (outer < 1.5f) k *= smoothstep(outer, inner, -gr::dot(dir, l.direction));
    if (l.cutoff_soft > 0) k *= 1 - smoothstep(l.cutoff, l.cutoff + l.cutoff_soft, -dir.y - l.direction.y);
    return k;
}

// The most `l` gives over the tile from (x0, z0) to (x1, z1), between its floor and its range up: tried at the tile's
// points nearest to the light and to its beam a third and two thirds of its range out, each from the floor up; and a
// spot's also over the tile, 5 x 5 points from edge to edge and its middle's points 1.5, 3 and 6 m out (a headlamp's
// beam reaching the road just ahead), each where its beam's middle passes over it (no lower than the floor): so a
// beam crossing a tile's corner is found wherever the car stands.
float most_in(const Light& l, float x0, float z0, float x1, float z1) {
    const auto [outer, inner] = cone(l);
    const gr::Vec3 n = nearest_on(l, {0.5f * (x0 + x1), l.position.y, 0.5f * (z0 + z1)});
    const float lo = std::max(l.floor, n.y - l.range), hi = n.y + l.range;
    float most = 0;
    for (const float along : {0.0f, 1 / 3.0f, 2 / 3.0f}) {
        const gr::Vec3 a = n + l.direction * (along * l.range);
        const float x = std::clamp(a.x, x0, x1), z = std::clamp(a.z, z0, z1);
        for (const float y : {lo, std::max(a.y, lo), std::max(n.y, lo), lo + 0.25f * (hi - lo), lo + 0.5f * (hi - lo), hi}) {
            most = std::max(most, share_at(l, outer, inner, {x, y, z}));
            if (most >= 1) return 1;
        }
    }
    if (outer < 1.5f) {
        const float across = std::hypot(l.direction.x, l.direction.z);
        const auto beam_over = [&](float x, float z) {
            const gr::Vec3 m = nearest_on(l, {x, l.position.y, z});
            const float y = across > 1e-3f ? m.y + l.direction.y * std::hypot(x - m.x, z - m.z) / across : lo;
            most = std::max(most, share_at(l, outer, inner, {x, std::clamp(y, lo, hi), z}));
        };
        for (int j = 0; j <= 4; ++j)
            for (int i = 0; i <= 4; ++i) beam_over(x0 + (x1 - x0) * float(i) / 4, z0 + (z1 - z0) * float(j) / 4);
        for (const float out : {1.5f, 3.0f, 6.0f}) {
            const gr::Vec3 a = n + l.direction * out;
            beam_over(std::clamp(a.x, x0, x1), std::clamp(a.z, z0, z1));
        }
    }
    return most;
}

// The farthest a spot's cone (`outer`: the cosine of its edge) of length `range` reaches from its apex along the unit axis
// `e`, and back along it (each 0 or more): along `e` as far as the cone's nearest direction to it goes, the range times
// the cosine of the angle between them (the whole range when `e` is within the cone).
std::pair<float, float> cone_reach(const gr::Vec3& direction, float outer, float range, const gr::Vec3& e) {
    const float edge = std::acos(std::clamp(outer, -1.0f, 1.0f));
    const auto along = [&](float c) {
        const float apart = std::acos(std::clamp(c, -1.0f, 1.0f)) - edge;
        return apart <= 0 ? range : apart >= 1.5707964f ? 0.0f : range * std::cos(apart);
    };
    const float c = gr::dot(direction, e);
    return {along(c), along(-c)};
}

// The light `l` gives the tile on average, on its ground (its floor; none known: 8 m under it): 4 x 4 points over it.
float mean_in(const Light& l, float x0, float z0, float x1, float z1) {
    const auto [outer, inner] = cone(l);
    const float y = l.floor > -1e29f ? l.floor + 0.1f : l.position.y - 8;
    float sum = 0;
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i)
            sum += share_at(l, outer, inner, {x0 + (x1 - x0) * (i + 0.5f) / 4, y, z0 + (z1 - z0) * (j + 0.5f) / 4});
    return sum / 16;
}

uint64_t key_of(const Light& l) {
    const float f[] = {l.position.x, l.position.y, l.position.z, l.line.x, l.line.y, l.line.z, l.range, l.gradient, l.direction.x,
                       l.direction.y, l.direction.z, l.spot, l.sharpness, l.cutoff, l.cutoff_soft, l.floor};
    uint64_t h = 1469598103934665603ull;
    const auto* b = reinterpret_cast<const unsigned char*>(f);
    for (size_t i = 0; i < sizeof f; ++i) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

} // namespace

LightGrid LightTiles::build(const std::vector<Light>& lights, const gr::Vec3& eyes, int per_tile) {
    constexpr int N = LightGrid::kSide;
    constexpr float T = LightGrid::kTile;
    per_tile = std::clamp(per_tile, 1, LightGrid::kPerTile);
    const uint32_t build = ++builds_;
    LightGrid g;
    const int ox = int(std::floor(eyes.x / T)) - N / 2, oz = int(std::floor(eyes.z / T)) - N / 2; // the world's tile at the corner
    g.origin_x = float(ox) * T, g.origin_z = float(oz) * T;
    // Each tile's lights with their light there at most.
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
        // Where it reaches: the tiles within its range, each with the most it gives there (kept while given).
        Reach& r = reach_[key_of(in_world)];
        if (r.used == 0) {
            const gr::Vec3 a = l.position, b = l.position + l.line;
            float lo_x = std::min(a.x, b.x) - l.range, hi_x = std::max(a.x, b.x) + l.range;
            float lo_z = std::min(a.z, b.z) - l.range, hi_z = std::max(a.z, b.z) + l.range;
            // A spot: the box its cone reaches.
            if (const float outer = cone(l).first; outer < 1.5f && gr::dot(l.line, l.line) <= 0 && !whole_reach) {
                const auto [px, nx] = cone_reach(l.direction, outer, l.range, {1, 0, 0});
                const auto [pz, nz] = cone_reach(l.direction, outer, l.range, {0, 0, 1});
                lo_x = a.x - nx, hi_x = a.x + px, lo_z = a.z - nz, hi_z = a.z + pz;
            }
            const int x0 = int(std::floor(lo_x / T)), x1 = int(std::floor(hi_x / T));
            const int z0 = int(std::floor(lo_z / T)), z1 = int(std::floor(hi_z / T));
            for (int z = z0; z <= z1; ++z)
                for (int x = x0; x <= x1; ++x)
                    if (const float m = most_in(l, float(x) * T, float(z) * T, float(x + 1) * T, float(z + 1) * T); m > 1e-3f)
                        r.x.push_back(x), r.z.push_back(z), r.most.push_back(m),
                            r.mean.push_back(mean_in(l, float(x) * T, float(z) * T, float(x + 1) * T, float(z + 1) * T));
        }
        r.used = build;
        uint32_t index = UINT32_MAX;
        for (size_t i = 0; i < r.most.size(); ++i) {
            const float there = bright * r.most[i];
            const int x = r.x[i] - ox, z = r.z[i] - oz;
            if (there < kLeastLight || x < 0 || z < 0 || x >= N || z >= N) continue;
            if (index == UINT32_MAX) index = uint32_t(g.count++);
            // A full tile keeps those that light the most of it (a small bright lamp in its corner after a street
            // lamp lighting all its road), the player's headlamps first.
            in[size_t(z) * N + size_t(x)].push_back({l.kept ? 1e30f : bright * (r.mean[i] + 0.1f * r.most[i]), index});
        }
        if (index == UINT32_MAX) continue;
        // Its record: its middle and reach (for the shader's first test) as floats, the rest as halves.
        const auto [outer, inner] = cone(l);
        gr::Vec3 mid = l.position + l.line * 0.5f, line = l.line;
        float reach = l.range + 0.5f * gr::length(l.line);
        uint32_t full = half_of(l.range * std::clamp(l.gradient, 0.0f, 0.999f));
        // (bound_spots) The smallest sphere about a spot's cone and cap: through its apex and its cap's rim, its middle
        // on its axis, up to 45 degrees off it; past, through the rim alone. Where it is not much smaller, as before.
        if (bound_spots && outer < 1.5f && gr::dot(l.line, l.line) <= 0) {
            const float half_angle = std::acos(std::clamp(outer, -1.0f, 1.0f));
            const float along = half_angle <= 0.7853982f ? l.range / (2 * outer) : l.range * outer;
            const float radius = half_angle <= 0.7853982f ? along : l.range * std::sin(half_angle);
            if (outer > 0 && radius < 0.9f * l.range) {
                const gr::Vec3 center = l.position + l.direction * along;
                mid = center, reach = radius + 0.05f, line = l.position - center, full |= 0x8000u;
            }
        }
        const uint32_t v[LightGrid::kVec4s * 4] = {
            bits(mid.x), bits(mid.y), bits(mid.z), bits(reach),
            halves(l.color.x, l.color.y), halves(l.color.z, outer), halves(l.direction.x, l.direction.y), halves(l.direction.z, inner),
            halves(line.x, line.y), halves(line.z, l.range), full | half_of(l.kept ? 1.0f : 0.0f) << 16,
            unorms(std::clamp(l.concentration, 0.0f, 1.0f), l.specular / 4, l.cutoff * 2 + 0.5f, l.cutoff_soft * 4)};
        g.data.insert(g.data.end(), std::begin(v), std::end(v));
    }
    // The lights given no more are forgotten.
    for (auto it = reach_.begin(); it != reach_.end();) it = it->second.used == build ? std::next(it) : reach_.erase(it);
    g.tiles.assign(size_t(N) * N, 0);
    for (size_t t = 0; t < in.size(); ++t) {
        auto& list = in[t];
        if (list.empty()) continue;
        if (list.size() > size_t(per_tile)) {
            std::partial_sort(list.begin(), list.begin() + per_tile, list.end(), [](const auto& p, const auto& q) { return p.first > q.first; });
            list.resize(size_t(per_tile));
        }
        const uint32_t at = uint32_t(g.tiles.size() - size_t(N) * N);
        g.tiles[t] = uint32_t(list.size()) << 24 | at;
        for (const auto& [w, i] : list) g.tiles.push_back(i);
    }
    return g;
}

LightGrid build_light_grid(const std::vector<Light>& lights, const gr::Vec3& eyes, int per_tile) {
    LightTiles t;
    return t.build(lights, eyes, per_tile);
}

} // namespace openac::render
