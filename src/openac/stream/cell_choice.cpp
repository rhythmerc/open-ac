#include "openac/stream/cell_choice.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace openac::stream {

namespace {

// How far a point is from a box (0 within it).
double to_box(const sim::V3& p, const sim::V3& lo, const sim::V3& hi) {
    const double dx = std::max({lo.x - p.x, 0.0, p.x - hi.x}), dy = std::max({lo.y - p.y, 0.0, p.y - hi.y}),
                 dz = std::max({lo.z - p.z, 0.0, p.z - hi.z});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

double across(const sim::V3& p, const sim::V3& lo, const sim::V3& hi) { // over X and Z only
    const double dx = std::max({lo.x - p.x, 0.0, p.x - hi.x}), dz = std::max({lo.z - p.z, 0.0, p.z - hi.z});
    return std::sqrt(dx * dx + dz * dz);
}

sim::V3 v(const std::array<float, 3>& a, const sim::V3& o) { return {a[0] + o.x, a[1] + o.y, a[2] + o.z}; }

} // namespace

int level_for(const TrackPack::Cell& cell, double allowed) {
    int level = 0;
    for (size_t k = 0; k < cell.levels.size(); ++k)
        if (cell.levels[k].error <= allowed) level = int(k) + 1;
    return level;
}

std::vector<Wanted> wanted_cells(const TrackPack& pack, const std::vector<Placed>& models, const sim::V3& eyes,
                                 const std::vector<sim::V3>& cars, const CellChoice& choice) {
    std::vector<Wanted> out;
    for (const Placed& m : models) {
        const size_t first = out.size();
        for (size_t i = 0; i < pack.cells().size(); ++i) {
            const TrackPack::Cell& c = pack.cells()[i];
            if (c.source != m.source || c.is_block()) continue;
            const sim::V3 lo = v(c.lo, m.offset), hi = v(c.hi, m.offset);
            if (c.whole) {
                // (drawn at any distance: its levels, where it has them, by its distance)
                const double d = c.levels.empty() ? 0.0 : to_box(eyes, lo, hi);
                if (choice.limit > 0 && c.physical == 0 && to_box(eyes, lo, hi) > choice.limit) continue;
                out.push_back({i, c.physical > 0, float(d), choice.pixel > 0 && c.physical == 0 ? level_for(c, d * choice.pixel) : 0});
                continue;
            }
            if (c.physical > 0) {
                double nearest = 1e30;
                for (const sim::V3& car : cars) nearest = std::min(nearest, across(car, lo, hi));
                if (nearest <= choice.ground_reach) {
                    out.push_back({i, true, float(nearest)});
                    continue;
                }
            }
            // Seen from: within each piece's draw distance of its mesh's middle (mesh_middles), else of its own, which is
            // in the cell's box.
            // A narrow view reaches farther (CellChoice::lod_scale below 1): the seen-from box grown by what the
            // farthest piece gains; a wide one keeps the box (a little more wanted than drawn).
            const double d = to_box(eyes, lo, hi), reach = c.reach / std::max(double(choice.lod_scale), 0.1);
            const double grown = std::max(0.0, reach - c.reach);
            const bool seen = choice.mesh_middles ? c.seen_lo[0] <= c.seen_hi[0] && to_box(eyes, v(c.seen_lo, m.offset), v(c.seen_hi, m.offset)) <= choice.margin + grown
                                                  : c.reach > 0 && d <= reach + choice.margin;
            if (seen && (choice.limit <= 0 || d <= choice.limit)) out.push_back({i, false, float(d), choice.pixel > 0 ? level_for(c, d * choice.pixel) : 0});
        }
        // Blocks in their members' place: where the eyes are block_from or more from the block, and none of its members
        // wanted is a car's ground.
        if (!choice.blocks) continue;
        std::map<u32, bool> blocks; // a block of a member wanted, and whether it can stand for them
        for (size_t k = first; k < out.size(); ++k)
            if (const u32 b = pack.cells()[out[k].cell].block; b != ~0u) {
                auto [it, fresh] = blocks.emplace(b, true);
                if (out[k].ground) it->second = false;
            }
        std::map<u32, double> used; // the blocks standing in, and their distance
        for (const auto& [b, can] : blocks) {
            if (!can) continue;
            // (from its square, its members' squares together: its pieces' box reaches as far as their triangles do,
            // SRP's km long within 1 km of eyes kilometres from the square)
            const TrackPack::Cell& bc = pack.cells()[b];
            const double size = pack.cell_size();
            std::array<float, 3> lo{1e30f, bc.lo[1], 1e30f}, hi{-1e30f, bc.hi[1], -1e30f};
            for (const u32 mi : bc.members) {
                const TrackPack::Cell& mc = pack.cells()[mi];
                lo[0] = std::min(lo[0], float(mc.x * size)), hi[0] = std::max(hi[0], float((mc.x + 1) * size));
                lo[2] = std::min(lo[2], float(mc.z * size)), hi[2] = std::max(hi[2], float((mc.z + 1) * size));
            }
            const double d = to_box(eyes, v(lo, m.offset), v(hi, m.offset));
            if (d >= bc.block_from) used[b] = to_box(eyes, v(bc.lo, m.offset), v(bc.hi, m.offset));
            if (used.count(b) && choice.limit > 0 && d > choice.limit) used[b] = -1; // (past the limit: neither it nor its members)
        }
        if (used.empty()) continue;
        size_t kept = first;
        for (size_t k = first; k < out.size(); ++k) {
            const u32 b = pack.cells()[out[k].cell].block;
            if (b != ~0u && used.count(b)) continue;
            out[kept++] = out[k];
        }
        out.resize(kept);
        for (const auto& [b, d] : used) {
            if (d < 0) continue;
            const TrackPack::Cell& bc = pack.cells()[b];
            out.push_back({b, false, float(d), choice.pixel > 0 ? level_for(bc, d * choice.pixel) : 0});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Wanted& a, const Wanted& b) {
        return a.ground != b.ground ? a.ground : a.distance < b.distance;
    });
    return out;
}

} // namespace openac::stream
