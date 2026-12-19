#pragma once
// How much of the sky, and of the sunlit ground and walls about it, each vertex of a track sees (docs/LIGHTING.md "Shade
// on the track"): what stands over a place takes the sky's light from it (a tunnel, a forest's floor, an alley), and what
// the sun lights about it throws some back. Both are shares of directions alone, so they hold at any hour; the renderer
// weighs them by the sky's light and the sun's (render::Lighting::shade_depth, ground_light).
//
// The track's triangles are gathered in a sparse grid of cells a metre across, each stopping as much light as the surface
// in it is wide (a pole little, a wall all, leaves half): the shade of what is large, not of kerbs and posts. From each
// vertex 64 rays over the half of all directions its normal faces march through it, as far as kReach.
//
// A vertex under the ground (a wall's foot in the earth) is taken as at the ground above it: its triangles would spread
// the dark there up the wall.

#include "render/math3d.h"
#include "scene/model.h"

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace openac::light {

class TrackShade {
public:
    static constexpr float kReach = 80.0f; // metres: what is farther hides nothing
    static constexpr int kRays = 64;
    static constexpr int kSquare = 32;                  // metres
    static constexpr size_t kMostBytes = size_t(768) << 20; // of cells: no more are made past it (full() then)

    struct Seen {
        float sky = 1;    // the sky, of what a surface facing the same way sees of it in the open
        float ground = 0; // of all it faces, what lies under the open sky itself (the ground about it, walls)
        bool operator==(const Seen&) const = default;
    };

    // Only the ground within `reach` metres of these places (a lap's line) is gathered and painted, by squares of kSquare;
    // the rest is left as in the open. Before add(); without it, everything.
    void only_near(const std::vector<gt3r::render::Vec3>& places, float reach);

    // A track model's opaque and alpha-tested triangles, standing at `at`. One thread; then finish(), once.
    void add(const gt3r::scene::Model& model, const std::array<float, 3>& at);
    void finish();
    bool empty() const { return columns_.empty(); }
    bool full() const { return full_; }
    size_t bytes() const { return bricks_.size() * sizeof(Brick) + columns_.size() * sizeof(Column) + stack_.size() * 4; }

    // At a place on a surface facing `normal` (the world's frame). From any thread, after finish().
    Seen seen(const gt3r::render::Vec3& place, const gt3r::render::Vec3& normal) const;

    // Those of the vertices within only_near's reach, into their colour: red the sky's share, green 1 less the ground's, blue and alpha whole (a vertex
    // left white is in the open, over nothing); on `threads` (0: as many
    // as the processor has). Returns the vertices done.
    size_t paint(gt3r::scene::Model& model, const std::array<float, 3>& at, int threads = 0) const;

private:
    using Vec3 = gt3r::render::Vec3;
    static constexpr int kSide = 8; // cells a brick's side
    struct Brick {
        std::uint16_t hides[kSide * kSide * kSide] = {}; // the light stopped, kWhole all; with kLeaves, mostly by leaves
        std::int16_t up[kSide * kSide * kSide] = {};     // its opaque surface's area facing up, less that facing down
    };
    static constexpr int kWhole = 1024, kLeaves = 0x8000;
    struct Column { // the bricks over one square of the ground: stack_[first ..], from the brick `low` up
        std::uint32_t first = 0;
        std::int16_t low = 0, count = 0;
    };
    const Brick* brick(int x, int y, int z) const; // (a brick's numbers, not a cell's)
    // The light left along `way` (unit) from `from`, as far as kReach; `met`: the place before what stopped it, and whether
    // that is leaves.
    float left(const Vec3& from, const Vec3& way, Vec3* met = nullptr, bool* leaves = nullptr) const;
    Vec3 above_ground(Vec3 from) const;
    bool near(float x0, float z0, float x1, float z1) const; // any of it within only_near's reach
    void mark(const Vec3& a, const Vec3& b, const Vec3& c, bool leaves, std::uint64_t& last, std::uint32_t& last_brick);

    std::unordered_map<std::uint64_t, std::uint32_t> index_; // while gathering
    std::vector<Brick> bricks_;
    std::vector<Column> columns_;      // nx_ by nz_
    std::vector<std::uint32_t> stack_; // bricks_' numbers (~0: none)
    std::vector<char> near_; // squares: near_nx_ by near_nz_ from (near_x_, near_z_), in kSquare; empty: everywhere
    int near_x_ = 0, near_z_ = 0, near_nx_ = 0, near_nz_ = 0;
    bool full_ = false;
    int x0_ = 0, z0_ = 0, nx_ = 0, nz_ = 0;
};

} // namespace openac::light
