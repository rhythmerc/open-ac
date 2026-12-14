#pragma once
// The lamps a wet road mirrors (docs/RAIN.md "Lamps on a wet road"): at night a wet road shows each bright lamp as a long
// streak stretched towards the viewer, the lamp's light reflected off the water film by every point between the
// viewer and the lamp's foot whose slope (the film's ripples, the asphalt's grain under it) turns it to the eye. That
// is a highlight, not what the reflection map holds: the lamps are small, far brighter than the display shows, and
// most of the streak lies outside their pools (where the lights at low resolution give nothing to highlight).
//
// So each frame a small map of the sky the road mirrors is made from the lamps alone (shaders/wet_lamps.frag): for each
// direction above the horizon, the point of a flat road under the eyes whose mirror direction it is (the eyes mirrored
// through the road's plane, a ray from there: exact for every point of that plane), and there, for each of a few
// dozen lamps, the water's highlight towards the eyes (Blinn-Phong at the water's gloss, normalized so that a sharper
// lobe is brighter) times the light that reaches the point from the lamp. The eyes read it at their reflection's
// direction on a wet road's pixels (forward.frag), times the water's fresnel, as they read the reflection map: a read
// and a few operations a pixel, no loop over lights.
//
// The map covers the upper half of the sphere of directions, folded as an octahedron's upper half onto a square
// (the direction's x and z over the sum of its components' sizes, turned 45 degrees): no seam, a little more than
// even in its texels.

#include "openac/render/lights.h"

#include <vector>

namespace openac::render {

// A lamp as the map's pass reads it: three vec4s (WetLampsUniforms lamp).
struct WetLamp {
    float at[4];     // xyz its place less the eyes'; w: the distance (squared) within which its light reaches in full
    float color[4];  // rgb its color (display space); w: 1 for a spot
    float dir[4];    // xyz where a spot shines; w: the cosine of its cone's outer edge
    float cone[4];   // x the cosine of its inner edge; y a beam's flat top (render::Light::cutoff), z its softness (0: none); w: 0
};

constexpr int kWetLamps = 48; // the most a map takes (the brightest seen from the eyes)

// The map's pass's uniforms (shaders/wet_lamps.frag WetLampsUniforms).
struct WetLampsUniforms {
    float eye[4];   // x: kWetLampGlare; y, z 0; w: how far the road's plane is under the eyes, metres
    float gloss[4]; // x: the water's exponent; y: the lobe's gain ((n + 8) / 8 pi, times kWetLampGain); z: lamps listed;
                    // w: one over the map's side, texels
    WetLamp lamp[kWetLamps];
};

// The light reaching a point in full within half the lamp's range, falling off as the inverse square past it.
constexpr float kWetLampReach = 0.5f;
// How much a spot's lens still shows outside its cone, seen from in front of it (its glare: a street lamp's head is
// seen from the road far past the pool it lights, a car's headlamps from anywhere ahead of it): this share, as far
// as the point is in front of the lens (from 0.1 behind its plane to 0.3 in front, in the cosine from its direction).
constexpr float kWetLampGlare = 0.8f;
// The highlight's brightness over the normalized lobe's: pi, as the lights' diffuse light is added without its 1 / pi
// (a white surface lit by a color shows that color).
constexpr float kWetLampGain = 3.14159265f;
// A lamp's color as the map takes it held to this at its brightest channel, the others in proportion (its hue kept):
// tracks' configs give colors far past what the display shows, made for an exposure of their own (Highlands' street
// lamps: 12.75; SRP's: 1.5).
constexpr float kWetLampMost = 2.0f;

// The water's exponent on a road wet through with `water` standing (render/wet.h: 60, and 120 more on standing water).
float wet_lamps_exponent(float water);

// How much of a light's glare reaches a point in direction `towards` (unit, from the light): a point light all; a spot
// within its cone as its light does (cone and flat top), outside it kWetLampGlare as far as the point is in front of it.
float wet_lamp_glare(const Light& l, const gr::Vec3& towards);

// The lamps the map takes: those not kept (the player's own headlamps, which shine away from the eyes), above the road
// under the eyes, the brightest as the eyes see them (their color, the inverse square past their reach and their
// glare towards the eyes) first, up to kWetLamps. `eyes`: their middle; `road`: the road's height under them.
std::vector<WetLamp> pick_wet_lamps(const std::vector<Light>& lights, const gr::Vec3& eyes, float road);

// The map's texture coordinates (0..1) for a direction (unit; below the horizon taken as on it), and back.
void wet_lamps_uv(const gr::Vec3& r, float& u, float& v);
gr::Vec3 wet_lamps_direction(float u, float v);

} // namespace openac::render
