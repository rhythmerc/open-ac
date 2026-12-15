#pragma once
// Which cells of a track's pack to have loaded (docs/STREAMING.md "The streamer"), from where the eyes and the cars are.

#include "openac/sim/math.h"
#include "openac/stream/track_pack.h"

#include <vector>

namespace openac::stream {

// One of the layout's models: the pack's source and where the layout places it ([MODEL_n] POSITION).
struct Placed {
    u32 source = 0;
    sim::V3 offset;
};

struct CellChoice {
    // m: how far past a cell's seen-from box the eyes may be while it is wanted (the distance covered while it loads).
    float margin = 100;
    // m across the ground (X and Z) from each car to a cell with physical pieces that it needs loaded.
    float ground_reach = 150;
    // A piece's draw distance measured from the middle of the mesh it was cut from (MeshSurface::lod_middle), not
    // from its own: the rule that hides a mesh kilometres long where the player drives on it (docs/STREAMING.md).
    bool mesh_middles = false;
    // The eyes' vertical FOV over 80 (render::Views::lod_scale): draw distances reach farther by its inverse.
    float lod_scale = 1;
    // The angle a pixel of the eyes' spans (radians): a cell's made levels (TrackPack::Level) drawn where their error is
    // under one at the cell's nearest point. 0: none (the cells as they are).
    float pixel = 0;
    // No cell drawn wanted past this many metres from the eyes (0: none left out).
    float limit = 0;
    // A pack's blocks (TrackPack::Cell::block_from) wanted in their members' place, where far enough.
    bool blocks = true;
};

struct Wanted {
    size_t cell = 0;
    bool ground = false;  // for a car's ground (needed before any drawn one)
    float distance = 0;   // from the eyes to its box (0 within), or from the nearest car for the ground's
    int level = 0;        // 0: the cell as it is; n: its levels[n - 1] (the coarsest under a pixel there)
};

// The coarsest of the cell's levels whose error is at most `allowed` metres (0: the cell as it is).
int level_for(const TrackPack::Cell& cell, double allowed);

// The layout's models' cells to have loaded: each kept whole; each whose seen-from box (TrackPack::Cell::seen_lo, hi)
// the eyes are within `margin` of; each with physical pieces within `ground_reach` of a car; a block in place of its
// members wanted where the eyes are at least its block_from off and none of them is wanted for a car's ground (each
// piece in it still drawn by its own draw distance). The ground's first, then the rest, each nearest first.
std::vector<Wanted> wanted_cells(const TrackPack& pack, const std::vector<Placed>& models, const sim::V3& eyes,
                                 const std::vector<sim::V3>& cars, const CellChoice& choice = {});

} // namespace openac::stream
