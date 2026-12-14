#pragma once
// Wet surfaces (docs/RAIN.md "Wet surfaces"): each material's own numbers changed on the CPU by the road's wetness and
// its standing water (Lighting::wetness, water), by the kind of surface it is (MeshSurface::wet). A wet road is darker,
// glossier and mirrors the sky and the track around through the reflection the eyes' shader has for glass and paint
// (the reflection map, at a share rising towards a glancing view; the water's share given apart); grass and
// sand only darken; walls and buildings darken a little less and shine a little. Cars are left as they are (their
// cabins are not told from their bodies here).
//
// After Lagarde's "Water drop 3b: physically based wet surfaces" (2013): a porous surface darkens and turns glossier as
// it soaks, water itself reflects about 2% square on (its fresnel). How much each kind darkens is Custom Shaders Patch's
// documented default (its Rain FX: 35% for most materials, 70% for soaking ones). The rest is set by eye.

#include "openac/render/surface.h"
#include "scene/model.h"

#include <string_view>

namespace openac::sim {
class Ground;
struct Surface;
} // namespace openac::sim

namespace openac::render {

// The kind of surface a track's mesh is from its material's shader and names, where they say: ksGrass and ksTree:
// Rough; then the material's name before the mesh's (a track's meshes are often named for the piece of terrain they
// were cut from, whatever is drawn on them): a name with grass, sand, gravel, dirt ...: Rough, with road, asphalt,
// tarmac, kerb, curb, pit lane: Road; ksMultilayer_fresnel_nm (AC's tarmac) is Road unless a name says Rough; else
// Plain.
MeshSurface::Wet wet_kind_named(std::string_view shader, std::string_view material, std::string_view mesh);

// Whether a physical surface (surfaces.ini) is paved: not a wall, the tires' grip on it at least 85% of a road's and
// nothing slowing a car rolling over it (damping 0.02 at most): asphalt, concrete, kerbs, paint; not grass (0.6),
// gravel (0.75 to 0.8, or damped) or sand (damped).
bool paved(const sim::Surface& s);

// The kind of surface a track's mesh is from the physical ground it lies on, where the ground tells: up to 24 of its
// triangles spread over it, each tried at its middle (the mesh placed at `offset` in the world). Where most (60%) lie
// on the ground (within 15 cm above or below a surface but a wall, facing up): Road where most of those are on paved
// surfaces and most of the triangles face up (their normals within 45 degrees of straight up), else Rough. A mesh
// off the ground that `named` calls Road and that does not face up (a road sign) is Plain. Otherwise `named`.
MeshSurface::Wet wet_kind_on_ground(const gt3r::scene::Mesh& mesh, const float offset[3], const sim::Ground& ground,
                                    MeshSurface::Wet named);

// A material's numbers as the forward shader takes them (FragmentUniforms' material, fresnel and glare).
struct WetMaterial {
    float ambient = 1, diffuse = 1, specular = 0, exponent = 1;
    float fresnel_c = 0, fresnel_exp = 5, fresnel_max = 0; // fresnel_max 0: no reflection
    bool fresnel_alpha = false;                             // the picture's alpha weighs it (an opaque mesh's mask)
    float glare_c = 0, glare_exp = 5, glare_max = 0, glare_tarmac = 0; // the specular by the view (glare_max 0: none)
    // The water's own mirror over the material's: water's fresnel (0.02 square on, to the power 5) at most this,
    // weighed by nothing of the material's (its picture's alpha, its txMaps' blue), the larger of the two seen (0: none).
    float water = 0;
    // The water's highlight: the least weight of its specular (the sun's and the lights'), whatever weighs the
    // material's own (its txMaps' red, its details' alpha; 0: none).
    float water_specular = 0;
};

// `m` wet: `wetness` and `water` 0..1 (both 0: unchanged).
void wet_material(WetMaterial& m, MeshSurface::Wet kind, float wetness, float water);

} // namespace openac::render
