#pragma once
// What a car casts in its shadow map instead of its own meshes (docs/PLAN.md "What casts"): one mesh, places alone, its
// opaque meshes each simplified until something would move by more than a texel or so of the map.

#include "openac/render/surface.h"

#include "scene/model.h"

#include <vector>

namespace openac::render {

// The most the player's car's moves, metres (its map's texels are 2 to 3 mm, read over four).
constexpr float kShadowMeshMoves = 0.003f;

// The mesh for `model`, whose meshes' `surfaces` it marks (MeshSurface::in_shadow_mesh): those opaque throughout, casting,
// drawn at any distance. Empty where there is none (a model without surfaces too). To be added after the model's own.
gt3r::scene::Mesh shadow_mesh(const gt3r::scene::Model& model, std::vector<MeshSurface>& surfaces, float moves);

// A mesh so made: of a level (scene::Mesh::lod) that only the shadow maps draw.
constexpr int kShadowMeshLod = 1000;

} // namespace openac::render
