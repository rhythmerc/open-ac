#pragma once
// Wet surfaces (docs/RAIN.md "Wet surfaces"): each material's own numbers changed on the CPU by the road's wetness and
// its standing water (Lighting::wetness, water), by the kind of surface it is (MeshSurface::wet), so the eyes' shader
// is unchanged. A wet road is darker, glossier and mirrors the sky and the track around through the reflection the
// shader already has for glass and paint (the reflection map, at a share rising towards a glancing view); grass and
// sand only darken; walls and buildings darken a little less and shine a little. Cars are left as they are (their
// cabins are not told from their bodies here).
//
// After Lagarde's "Water drop 3b: physically based wet surfaces" (2013): a porous surface darkens and turns glossier as
// it soaks, water itself reflects about 2% square on (its fresnel). How much each kind darkens is Custom Shaders Patch's
// documented default (its Rain FX: 35% for most materials, 70% for soaking ones). The rest is set by eye.

#include "openac/render/surface.h"

#include <string_view>

namespace openac::render {

// The kind of surface a track's mesh is from its material's shader and names, where they say: ksGrass and ksTree, or
// a name with grass, sand, gravel, dirt ...: Rough; ksMultilayer_fresnel_nm (AC's tarmac), or a name with road,
// asphalt, tarmac, kerb, curb, pit lane: Road; else Plain.
MeshSurface::Wet wet_kind_named(std::string_view shader, std::string_view material, std::string_view mesh);

// A material's numbers as the forward shader takes them (FragmentUniforms' material, fresnel and glare).
struct WetMaterial {
    float ambient = 1, diffuse = 1, specular = 0, exponent = 1;
    float fresnel_c = 0, fresnel_exp = 5, fresnel_max = 0; // fresnel_max 0: no reflection
    bool fresnel_alpha = false;                             // the picture's alpha weighs it (an opaque mesh's mask)
    float glare_c = 0, glare_exp = 5, glare_max = 0, glare_tarmac = 0; // the specular by the view (glare_max 0: none)
};

// `m` wet: `wetness` and `water` 0..1 (both 0: unchanged).
void wet_material(WetMaterial& m, MeshSurface::Wet kind, float wetness, float water);

} // namespace openac::render
