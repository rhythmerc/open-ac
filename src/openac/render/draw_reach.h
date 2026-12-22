#pragma once
// Which of a track's meshes are drawn, by distance: ours, in a headset (docs/STREAMING.md "Our own draw distances"),
// in place of AC's rule (a mesh's draw distance against the way to its middle, weighed by the view's FOV: a road piece
// 1.5 km long drawn to 750 m goes while the car is nearly on it). A mesh goes by its nearest point to the eyes, at
// kReachShare of the distance its file asks for, whatever the FOV. One drawn near with a plainer one standing in for it
// farther off keeps AC's way for the two to swap, at the file's own distances: they are measured alike, so neither
// leaves a gap before the other.

#include "openac/render/surface.h"
#include "render/math3d.h"
#include "scene/model.h"

#include <array>
#include <vector>

namespace openac::render {

inline constexpr float kReachShare = 0.7f;

// How draw distances are taken for a view: AC's, weighed by `scale` (Views::lod_scale), or ours (`nearest`) for the
// meshes measure_reach measured.
struct ReachRule {
    float scale = 1;
    bool nearest = false;
};

// A track's model with its surfaces, and where it stands.
struct ReachPart {
    const gt3r::scene::Model* model = nullptr;
    std::vector<MeshSurface>* surfaces = nullptr;
    std::array<float, 3> position{};
};

// Measures a track's meshes for our rule, all its models together (a stand-in may be in another): their boxes
// (MeshSurface::reach_half), and how far each is drawn from its nearest point (MeshSurface::reach; none for one with a
// stand-in). Returns how many have one. A mesh's stand-in: one drawn from about where it ends (MeshSurface::lod_in from
// 0.6 to 1.25 of its lod_out) whose box holds its middle, or the other way round; taken generously, since a mesh wrongly
// taken to have one is only drawn somewhat farther.
int measure_reach(const std::vector<ReachPart>& track);

// The way from `eye` to the nearest point of a mesh's box: its middle `centre` and half sides in the mesh's frame,
// which `world` places.
float box_distance(const gt3r::render::Mat4& world, const gt3r::render::Vec3& centre, const float (&half)[3], const gt3r::render::Vec3& eye);

// Whether a mesh is drawn from `eye`, or from anywhere within `slack` metres of it. `centre`: its box's middle, in its frame.
bool in_reach(const ReachRule& rule, const gt3r::render::Mat4& world, const gt3r::render::Vec3& centre, const MeshSurface* surface,
              const gt3r::render::Vec3& eye, float slack = 0);

} // namespace openac::render
