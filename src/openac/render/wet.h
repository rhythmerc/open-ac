#pragma once
// Wet surfaces (docs/RAIN.md "Wet surfaces"): each material's own numbers changed on the CPU by the road's wetness and
// its standing water (Lighting::wetness, water), by the kind of surface it is (MeshSurface::wet). A wet road is darker,
// glossier and mirrors the sky and the track around through the reflection the eyes' shader has for glass and paint
// (the reflection map, at a share rising towards a glancing view; the water's share given apart); grass and
// sand only darken; walls and buildings darken a little less and shine a little. Cars apart (wet_car_material): the
// sky each vertex sees tells their cabins from their bodies.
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
// tarmac, kerb, curb, pit lane: Road; ksMultilayer_fresnel_nm (AC's tarmac, and many tracks' terrain) is Layered
// unless a name says which (the ground under it decides: wet_kind_on_ground; drawn as Rough where nothing has); else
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
// off the ground that `named` calls Road and that does not face up (a road sign) is Plain; one `named` Layered is
// Rough (terrain: hills and mountains drawn with the tarmac's shader, off the track's ground). Otherwise `named`.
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
    // A car's: its colour times 1 - darker s^2 at a vertex seeing a share s of the sky (wet_car_material; 0: as it is).
    float darker = 0;
};

// `m` wet: `wetness` and `water` 0..1 (both 0: unchanged).
void wet_material(WetMaterial& m, MeshSurface::Wet kind, float wetness, float water);

// A car's material wet (docs/RAIN.md "Wet cars"), `wetness` 0..1 (0: unchanged). Over everything a film of water: its
// own mirror (water's fresnel, at most a half at a glance) and highlight (a specular of 0.25 at least). Paint, glass
// and chrome (a reflection of 0.3 or more at most), already smooth, darken little (15%) and mirror more (their share
// of the reflection three times square on, rising twice as soon towards a glance) and more sharply (the exponent, which
// sets the reflection's blur and the glints', doubled); a tyre's or a plastic's own little reflection doubles.
// Tyres, rubber, plastics and leather (0.05 or less) darken as they soak (30%, about CSP's default 35% for most
// materials) and turn glossier (an exponent of 40 at least); between, between. Only as far as a vertex sees the sky:
// the cabin under its roof stays dry (`darker` in the shader; the mirror, as every reflection, within the sky it
// sees).
void wet_car_material(WetMaterial& m, float wetness);

// Puddles (docs/RAIN.md "Puddles"): a wet road's water varying over it, by how deep water would collect at each point
// (shaders/puddles.frag, mm: the road's hollows against the road around it, above 0 below a level, plus the pavement's
// own small hollows). Where it is deeper than `stands`, water stands: a mirror of water, level, as dark as a road soaked
// through. Where it is shallower than `whole`, the film is thin: damp, lighter and less glossy than the wet road.
// Between, the wet road's own numbers (wet_material) at `film_water`. As the standing water rises the puddles spread
// from the deepest hollows and merge; as the road dries its high, drained parts go damp first and the puddles last.
struct PuddleShading {
    // The standing water the road shows between the puddles (wet_material's `water`): a share of it, the rest
    // gathered into them.
    float film_water = 0;
    float stands = 1e4f; // mm: past it a puddle (1e4: none)
    float whole = -1e4f; // mm: below it damp
    // Damp: the exponent, the water's mirror and its specular's least weight times `damp_gloss`; the colour (its
    // ambient and diffuse light) times `damp_color`.
    float damp_gloss = 1, damp_color = 1;
    // Standing water: the colour times `pool_color`; its exponent, its mirror at most (of water's fresnel) and its
    // specular's least weight.
    float pool_color = 1, pool_exponent = 512, pool_water = 1, pool_specular = 1;
};

// A road's puddles at `wetness` and `water` (0..1, light/rain.h), `dry` its material's numbers before wet_material.
PuddleShading puddle_shading(const WetMaterial& dry, float wetness, float water);

} // namespace openac::render
