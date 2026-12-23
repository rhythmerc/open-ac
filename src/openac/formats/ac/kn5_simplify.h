#pragma once
// A model's meshes simplified for a place they are seen from: an Assetto Corsa cabin, seen from the driver's eyes, brought
// to a triangle budget (simplify_for_eye: the player's own car where it is over it, app/car_lod_files.h); a
// car seen from a distance (simplify_for_distance: the other cars' made levels, app/car_lod_files.h). Both by
// meshoptimizer's simplifier, third_party/meshoptimizer.

#include "openac/formats/ac/kn5.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <functional>
#include <vector>

namespace openac::ac {

struct EyeSimplify {
    std::array<float, 3> eye{};   // the place seen from, in the model's frame (m)
    float head_reach = 0.15f;     // m: the eye moves within this of it each way (a head turned, leaning)
    size_t budget = 60000;        // the most triangles the meshes may keep
    float least_angle = 0.00035f; // radians: the change always allowed (half a pixel at 25 pixels a degree)
    float most_angle = 0.02f;     // and the most allowed to meet the budget
    std::vector<bool> all_faces;  // per node: keeps the triangles facing away too
    const std::atomic<bool>* stop = nullptr;  // once set it ends soon, the model left half done
    std::function<void(float)> progress;      // 0..1, about, from the thread it is called on
};

struct EyeSimplified {
    size_t before = 0, after = 0; // triangles
    size_t unseen = 0;            // of them facing away from all of the head's reach
    float angle = 0;              // radians: the change allowed, as seen from the eye
    bool fits = true;             // within the budget (else simplified at most_angle)
};

// Simplifies the meshes `take` marks (in place: their vertices and indices). Their triangles facing away from every place
// the eye can be within head_reach go (back faces are not drawn), but those of the nodes `all_faces` marks (parts that
// turn); then each mesh is simplified so that none moves by more than the same angle as seen from the eye: that angle
// times its nearest point's distance, the least that meets the budget, never under least_angle. Meshes' open edges stay
// where they are (they meet others'); parts smaller than the change allowed may go; normals and picture coordinates
// weigh in.
EyeSimplified simplify_for_eye(Kn5& model, const std::vector<bool>& take, const EyeSimplify& opt);

// Changes each time simplify_for_eye makes other meshes from the same model.
constexpr int kEyeSimplifyVersion = 1;

struct DistanceSimplified {
    size_t before = 0, after = 0; // triangles
};
// The model's meshes (not skinned ones) as they are seen from `distance` metres or farther: a car's lower level where it
// has none of its own. Each is simplified so that nothing moves by more than `angle` (radians) as seen from there: that
// angle times the distance, its normals and picture coordinates weighing in as much as a change of the shading over a
// few tens of pixels (kn5_simplify.cpp). Its seams move too, as far as those allow; its open edges are held where they
// are as far as the change allows; its triangles are kept of even sizes. Parts smaller than the change go, and a mesh
// with nothing left is left empty.
// `whole_parts`: no part goes however small, and the open edges stay where they are (a track's cells: foliage of
// separate cards, and the seams where a cell meets the next, perhaps at another level).
DistanceSimplified simplify_for_distance(Kn5& model, float distance, float angle, bool whole_parts = false);
// Changes each time simplify_for_distance makes other meshes from the same model (levels kept from before are made again).
constexpr int kDistanceSimplifyVersion = 2;

} // namespace openac::ac
