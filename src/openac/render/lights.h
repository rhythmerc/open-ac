#pragma once
// Lights besides the sun (a track's lamps, a car's headlamps): point, spot and line lights without shadows, each
// reaching a range (docs/LIGHTING.md "Dynamic lights"). Drawn per pixel through a grid of square tiles over the
// world's x and z around the eyes: each tile lists the lights that reach it, at most kPerTile of them (the brightest
// there), so a pixel weighs only its tile's. Lights fade out from 384 to 486 m from the eyes (along x or z), before
// the grid's edge at 512. World-space, so a headset's two eyes, the mirrors and the reflection map
// share it.

#include "render/math3d.h"

#include <cstdint>
#include <vector>

namespace openac::render {

namespace gr = gt3r::render;

struct Light {
    gr::Vec3 position;            // a line light's start
    gr::Vec3 line{};              // a line light's end minus its start (0: a point)
    gr::Vec3 color{1, 1, 1};      // at its brightest (display space, added to what it lights times its colour)
    float range = 40;             // metres: nothing past it
    float gradient = 0.2f;        // the share of the range it reaches at full strength before fading to 0 at the range
    gr::Vec3 direction{0, -1, 0}; // where a spot shines (unit)
    float spot = 0;               // a spot's cone, degrees across (0: all around)
    float sharpness = 0.3f;       // 0: brightest in the cone's middle, fading to its edge; 1: even up to the edge
    float concentration = 0.88f;  // 1: the surfaces it lights by how squarely they face it; 0: all alike
    float specular = 0;           // its highlights' weight
    // A beam's flat top (a headlamp's): past `cutoff` above its direction (the sine of the angle, along the world's y)
    // it fades out over `cutoff_soft` more. 0 soft: none.
    float cutoff = 0, cutoff_soft = 0;
};

// The grid and the lights as the forward shader reads them (forward.frag "lights").
struct LightGrid {
    static constexpr int kSide = 64;      // tiles a side
    static constexpr float kTile = 16;    // metres
    static constexpr int kPerTile = 16;
    static constexpr int kVec4s = 5;      // a light's
    float origin_x = 0, origin_z = 0;     // the grid's lower corner
    int count = 0;                        // lights in `data`
    std::vector<float> data;              // kVec4s vec4s a light
    // kSide x kSide words, row by row along x (count << 24 | where its list starts after them), then the lists.
    std::vector<uint32_t> tiles;
};

// The grid around `eyes` of the lights that reach into it (their colour 0 left out).
LightGrid build_light_grid(const std::vector<Light>& lights, const gr::Vec3& eyes);

// The light `l` gives a point `p` facing `n` (unit), on a white surface of diffuse weight 1, without highlights: what
// the shader works out (for tests and checks).
gr::Vec3 light_at(const Light& l, const gr::Vec3& p, const gr::Vec3& n);

} // namespace openac::render
