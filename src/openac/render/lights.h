#pragma once
// Lights besides the sun (a track's lamps, a car's headlamps): point, spot and line lights without shadows, each
// reaching a range (docs/LIGHTING.md "Dynamic lights"). Drawn per pixel through a grid of square tiles over the
// world's x and z around the eyes: each tile lists the lights that reach it, at most kPerTile of them (the brightest
// there), so a pixel weighs only its tile's. Lights fade out from 384 to 486 m from the eyes (along x or z), before
// the grid's edge at 512. World-space, so a headset's two eyes, the mirrors and the reflection map
// share it.

#include "render/math3d.h"

#include <cstdint>
#include <unordered_map>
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
    // The lowest it lights (metres, world y): the ground under it, which a lamp lights nothing past (none: its range
    // down). A tile lists the light only where it reaches something above it (LightTiles).
    float floor = -1e30f;
    // Kept in a full tile before the rest (the player's own headlamps: a light left out of a tile ends at its edge,
    // and they light what is right ahead of the eyes). Marked so in its record: the lights at low resolution hold
    // their light steady as it moves with the car (light_low.frag's own share).
    bool kept = false;
};

// The grid and the lights as the forward shader reads them (forward.frag "lights").
struct LightGrid {
    static constexpr int kSide = 64;      // tiles a side
    static constexpr float kTile = 16;    // metres
    static constexpr int kPerTile = 16;   // the most a tile may hold
    static constexpr int kVec4s = 3;      // a light's (uvec4s: its middle and reach as floats, the rest as halves)
    float origin_x = 0, origin_z = 0;     // the grid's lower corner
    int count = 0;                        // lights in `data`
    std::vector<uint32_t> data;           // kVec4s uvec4s a light
    // kSide x kSide words, row by row along x (count << 24 | where its list starts after them), then the lists.
    std::vector<uint32_t> tiles;
};

// A light's light, below which a tile does not list it (display space: about 1 of 255 on a white surface at most).
constexpr float kLeastLight = 0.02f;

// Builds the grid each frame. Each light is listed in the tiles where it gives at least kLeastLight somewhere: the
// most it gives over a tile (its falloff, cone and flat top, anywhere between its floor and its range) is worked out
// once for a light standing still and kept while it is given each frame (its colour may change). A tile keeps the
// `per_tile` that light the most of it (render::Light::kept first).
class LightTiles {
public:
    LightGrid build(const std::vector<Light>& lights, const gr::Vec3& eyes, int per_tile = LightGrid::kPerTile);
    // A spot's tiles are tried within the box its cone reaches (a car's headlamps, worked out again each frame as they
    // move: a sixth of the tiles within their range); `whole_reach` tries every tile within the range (for tests).
    bool whole_reach = false;
    // An experiment (docs/LIGHTING_COST.md): a spot's record carries the smallest sphere about its cone (and its cap)
    // as its middle and reach, which the shaders test first, and the way from there to its apex in place of a line
    // (marked by the sign of its full reach's half): a texel behind a headlamp or beside its beam passed over on that
    // first test, without its other two thirds read. Off: its apex's sphere of its range.
    bool bound_spots = false;

private:
    struct Reach {
        std::vector<int32_t> x, z; // the world's tiles (its x and z over kTile, floored)
        std::vector<float> most;   // the share of its colour it gives there at most
        std::vector<float> mean;   // and on average on its ground (which a full tile keeps it by)
        uint32_t used = 0;         // the last build that was given it
    };
    std::unordered_map<uint64_t, Reach> reach_;
    uint32_t builds_ = 0;
};

// A grid without keeping anything (LightTiles::build).
LightGrid build_light_grid(const std::vector<Light>& lights, const gr::Vec3& eyes, int per_tile = LightGrid::kPerTile);
// The light `l` gives a point `p` facing `n` (unit), on a white surface of diffuse weight 1, without highlights: what
// the shader works out (for tests and checks).
gr::Vec3 light_at(const Light& l, const gr::Vec3& p, const gr::Vec3& n);

} // namespace openac::render
