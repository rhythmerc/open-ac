#include "openac/light/bolt.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

namespace {

struct Random {
    uint32_t s;
    explicit Random(uint32_t seed) : s(seed * 2654435761u + 0x6a09e667u) {
        if (!s) s = 1;
    }
    float uniform() { // 0..1
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return float(s >> 8) / float(1u << 24);
    }
    float between(float a, float b) { return a + (b - a) * uniform(); }
};

// A unit way at right angles to `along` (unit), at random about it.
gr::Vec3 aside(const gr::Vec3& along, Random& rng) {
    const gr::Vec3 any = std::fabs(along.y) < 0.9f ? gr::Vec3{0, 1, 0} : gr::Vec3{1, 0, 0};
    const gr::Vec3 u = gr::normalize(gr::cross(along, any)), v = gr::cross(along, u);
    const float a = rng.between(0, 6.2831853f);
    return u * std::cos(a) + v * std::sin(a);
}

// The points of a channel from `from` to `to` after `levels` rounds of midpoint displacement: each segment's middle
// moved aside by up to `rough` of its length (and a little along it, so the steps are uneven).
std::vector<gr::Vec3> displaced(const gr::Vec3& from, const gr::Vec3& to, int levels, float rough, Random& rng) {
    std::vector<gr::Vec3> p{from, to};
    for (int l = 0; l < levels; ++l) {
        std::vector<gr::Vec3> next;
        next.reserve(p.size() * 2);
        for (size_t i = 0; i + 1 < p.size(); ++i) {
            const gr::Vec3 d = p[i + 1] - p[i];
            const float len = gr::length(d);
            const gr::Vec3 along = d * (1.0f / std::max(len, 1e-6f));
            const gr::Vec3 mid = (p[i] + p[i + 1]) * 0.5f + aside(along, rng) * (rng.between(0.15f, 1.0f) * rough * len) +
                                 along * (rng.between(-0.12f, 0.12f) * len);
            next.push_back(p[i]), next.push_back(mid);
        }
        next.push_back(p.back());
        p = std::move(next);
    }
    return p;
}

void add(std::vector<BoltSegment>& out, const std::vector<gr::Vec3>& p, float light_top, float light_tip) {
    const float n = float(p.size() - 1);
    for (size_t i = 0; i + 1 < p.size(); ++i)
        out.push_back({p[i], p[i + 1], light_top + (light_tip - light_top) * float(i) / n, light_top + (light_tip - light_top) * float(i + 1) / n});
}

} // namespace

Bolt make_bolt(const gr::Vec3& top, const gr::Vec3& ground, uint32_t seed) {
    Random rng(seed);
    Bolt b;
    const float tall = gr::length(top - ground);
    // The main channel: rough enough that it wanders some tens of metres a hundred (0.28 of a segment's length aside at
    // every level).
    const std::vector<gr::Vec3> main = displaced(top, ground, kMainLevels, 0.28f, rng);
    add(b.main, main, 1, 1);
    // Branches off its upper two thirds, reaching down and out a sixth to a third of its height, fainter and fading;
    // some forking once more.
    const int branches = 2 + int(rng.uniform() * float(kMostBranches - 1) + 0.5f);
    for (int k = 0; k < branches; ++k) {
        const size_t at = size_t(rng.between(0.06f, 0.65f) * float(main.size() - 1));
        const gr::Vec3 from = main[at];
        const float a = rng.between(0, 6.2831853f), reach = rng.between(0.16f, 0.34f) * tall;
        const float out = rng.between(0.7f, 1.5f); // (branches leave at 35 to 55 degrees from straight down)
        const gr::Vec3 way = gr::normalize(gr::Vec3{std::cos(a) * out, -1.0f, std::sin(a) * out});
        gr::Vec3 to = from + way * reach;
        to.y = std::max(to.y, ground.y + 0.05f * tall); // (a branch stops short of the ground)
        const float light = rng.between(0.6f, 0.9f);
        const std::vector<gr::Vec3> p = displaced(from, to, kBranchLevels, 0.3f, rng);
        add(b.branches, p, light, 0.1f);
        if (rng.uniform() < 0.6f) {
            const size_t fork = size_t(rng.between(0.2f, 0.6f) * float(p.size() - 1));
            const float f = float(fork) / float(p.size() - 1), fa = a + rng.between(0.5f, 1.2f) * (rng.uniform() < 0.5f ? -1.0f : 1.0f);
            const gr::Vec3 fway = gr::normalize(gr::Vec3{std::cos(fa) * 1.1f, -1.0f, std::sin(fa) * 1.1f});
            gr::Vec3 fto = p[fork] + fway * (reach * rng.between(0.3f, 0.5f));
            fto.y = std::max(fto.y, ground.y + 0.05f * tall);
            add(b.branches, displaced(p[fork], fto, kBranchLevels - 1, 0.3f, rng), light * (1 - 0.9f * f) * 0.8f, 0.05f);
        }
    }
    return b;
}

} // namespace openac::light
