#include "openac/stream/streamed_ground.h"

#include <algorithm>
#include <cmath>

namespace openac::stream {

StreamedGround::StreamedGround(std::vector<sim::Surface> surfaces, double square)
    : surfaces_(sim::with_wall(std::move(surfaces))), square_(square) {}

void StreamedGround::add(int key, std::shared_ptr<const sim::TrackCollision> ground, const sim::V3& lo, const sim::V3& hi) {
    remove(key);
    cells_[key] = {std::move(ground), lo, hi};
    for (long long x = (long long)std::floor(lo.x / square_); x <= (long long)std::floor(hi.x / square_); ++x)
        for (long long z = (long long)std::floor(lo.z / square_); z <= (long long)std::floor(hi.z / square_); ++z) grid_[key_of(x, z)].push_back(key);
}

void StreamedGround::remove(int key) {
    const auto it = cells_.find(key);
    if (it == cells_.end()) return;
    const sim::V3 lo = it->second.lo, hi = it->second.hi;
    for (long long x = (long long)std::floor(lo.x / square_); x <= (long long)std::floor(hi.x / square_); ++x)
        for (long long z = (long long)std::floor(lo.z / square_); z <= (long long)std::floor(hi.z / square_); ++z) {
            const auto g = grid_.find(key_of(x, z));
            if (g == grid_.end()) continue;
            g->second.erase(std::remove(g->second.begin(), g->second.end(), key), g->second.end());
            if (g->second.empty()) grid_.erase(g);
        }
    cells_.erase(it);
}

size_t StreamedGround::triangles() const {
    size_t n = 0;
    for (const auto& [key, c] : cells_) n += c.ground->triangles();
    return n;
}

void StreamedGround::cells_in(const sim::V3& lo, const sim::V3& hi, std::vector<const Cell*>& out) const {
    out.clear();
    for (long long x = (long long)std::floor(lo.x / square_); x <= (long long)std::floor(hi.x / square_); ++x)
        for (long long z = (long long)std::floor(lo.z / square_); z <= (long long)std::floor(hi.z / square_); ++z) {
            const auto g = grid_.find(key_of(x, z));
            if (g == grid_.end()) continue;
            for (const int key : g->second) {
                const Cell& c = cells_.at(key);
                if (c.lo.x > hi.x || c.hi.x < lo.x || c.lo.y > hi.y || c.hi.y < lo.y || c.lo.z > hi.z || c.hi.z < lo.z) continue;
                if (std::find(out.begin(), out.end(), &c) == out.end()) out.push_back(&c);
            }
        }
}

std::optional<sim::RayHit> StreamedGround::cast(const sim::V3& origin, const sim::V3& dir, double max) const {
    const sim::V3 to = origin + dir * max;
    const sim::V3 lo{std::min(origin.x, to.x), std::min(origin.y, to.y), std::min(origin.z, to.z)};
    const sim::V3 hi{std::max(origin.x, to.x), std::max(origin.y, to.y), std::max(origin.z, to.z)};
    thread_local std::vector<const Cell*> near;
    cells_in(lo, hi, near);
    std::optional<sim::RayHit> best;
    for (const Cell* c : near)
        if (auto hit = c->ground->cast(origin, dir, best ? best->distance : max); hit && (!best || hit->distance < best->distance)) best = hit;
    return best;
}

bool StreamedGround::nothing_in(const sim::V3& lo, const sim::V3& hi) const {
    thread_local std::vector<const Cell*> near;
    cells_in(lo, hi, near);
    for (const Cell* c : near)
        if (!c->ground->nothing_in(lo, hi)) return false;
    return true;
}

} // namespace openac::stream
