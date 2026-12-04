#pragma once
// How much of the open sky each vertex of a car sees past the car itself (0..1), into its colour's alpha, and the
// direction it sees it in (its open rays' mean, x y z as 0..255 for -1..1, in its colour's red, green and blue; the
// normal where none is open): the forward renderer scales the ambient light by the share, and lets a reflection
// through as far as it falls within the cone of open sky about that direction (render/forward.h), so a cabin, a
// footwell or a wheel well is lit by the little sky that reaches it, and chrome facing a window still mirrors it.
// Worked out once, when the car is read.
//
// The models' opaque and alpha-tested triangles (in one frame: a car's body and its parts at rest) are marked in a
// grid of cells a few centimetres across; blended ones (glass) let the sky through. From each vertex, rays over the
// half of the sky its normal faces (more of them near the normal: a surface takes more light from straight ahead)
// march through the grid; the share that leaves it without meeting a marked cell is what it sees.

#include "scene/model.h"

#include <cstddef>
#include <vector>

namespace openac::render {

struct SkyVisibilityOptions {
    int rays = 32;          // per vertex
    float cell = 0.04f;     // metres (grown so no side of the grid exceeds max_cells)
    int max_cells = 160;
    float floor = 0.0f;     // the least a vertex sees (0..1)
};

// Writes every vertex's alpha in `models`, which `others` shade too (theirs left as they are); returns the vertices
// done.
size_t bake_sky_visibility(const std::vector<gt3r::scene::Model*>& models, const SkyVisibilityOptions& options = {},
                           const std::vector<const gt3r::scene::Model*>& others = {});

} // namespace openac::render
