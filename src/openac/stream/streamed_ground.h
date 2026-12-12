#pragma once
// The ground of a streamed track (docs/STREAMING.md "The streamer"): the physical meshes of the cells loaded now, each
// cell's own sim::TrackCollision, found through a grid over X and Z of the squares their boxes cover.

#include "openac/sim/track_collision.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace openac::stream {

class StreamedGround : public sim::Ground {
public:
    // `surfaces`: those each cell's collision was made with (sim::TrackCollision's: then WALL, as each cell's has it).
    // `square`: the grid's, m.
    explicit StreamedGround(std::vector<sim::Surface> surfaces, double square = 64);

    // A cell's collision (built), its box in the world (lo <= hi); one already under `key` is replaced.
    void add(int key, std::shared_ptr<const sim::TrackCollision> ground, const sim::V3& lo, const sim::V3& hi);
    void remove(int key);
    bool has(int key) const { return cells_.count(key) != 0; }
    size_t size() const { return cells_.size(); }
    size_t triangles() const;

    std::optional<sim::RayHit> cast(const sim::V3& origin, const sim::V3& dir, double max) const override;
    bool nothing_in(const sim::V3& lo, const sim::V3& hi) const override;
    const sim::Surface& surface(int index) const override { return sim::surface_in(surfaces_, index); }

private:
    struct Cell {
        std::shared_ptr<const sim::TrackCollision> ground;
        sim::V3 lo, hi;
    };
    std::vector<sim::Surface> surfaces_;
    double square_;
    std::unordered_map<int, Cell> cells_;
    std::unordered_map<long long, std::vector<int>> grid_; // a square's key -> the cells over it
    long long key_of(long long x, long long z) const { return (x << 32) ^ (z & 0xffffffffLL); }
    // The cells whose boxes meet the box lo..hi, each once.
    void cells_in(const sim::V3& lo, const sim::V3& hi, std::vector<const Cell*>& out) const;
};

} // namespace openac::stream
