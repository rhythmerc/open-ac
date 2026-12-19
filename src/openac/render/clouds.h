#pragma once
// Procedural clouds (docs/CLOUDS.md): a layer of cloud a kilometre or two up, kilometres across, marched through into a
// cube of directions around the eyes (render/cloud_cache.h) a slice at a time, and the sky drawn with that cube as it
// was with the game's cloud pictures. This half is the CPU's: the weather that shapes them (what a weather system
// changes), the noise they are carved from (made once at the start), and how much of the sun they let through at a
// place (their shadow, cheaply: one ray from the car).
//
// Our own, after the ideas of Guerrilla's talks on Horizon Zero Dawn's clouds (SIGGRAPH 2015, 2017: a weather map of
// where cloud is, a height profile by its kind, eroded by tiling Perlin-Worley noise) and Hillaire's on Frostbite's
// (SIGGRAPH 2016: light scattered many times as a few octaves of the once-scattered). No code from either.

#include "render/math3d.h"

#include <cstdint>
#include <vector>

namespace openac::render {

namespace gr = gt3r::render;

// The knobs a weather sets (and a weather system would move over time).
struct CloudWeather {
    float coverage = 0;      // how much of the sky holds cloud: 0 none, 1 overcast
    float type = 0.5f;       // their kind: 0 stratus (a flat sheet), 0.5 stratocumulus, 1 cumulus (tall heaps)
    float density = 1;       // how much light a metre of cloud takes, times the usual
    float base = 1500;       // the layer's floor, metres above the eyes
    float thickness = 1800;  // metres from its floor to its top (heaps reach it; sheets fill its lowest part)
    float wind = 5;          // the clouds' drift, m/s
    float wind_heading = 60; // the way they drift towards, degrees from +z towards +x
    // The rain the clouds let fall where their cover is heavy (light/rain.h; on light::RainState::intensity's scale:
    // 0.1 drizzle, 0.3 light rain, 0.5 heavy rain); 0 none.
    float rain = 0;
    bool operator==(const CloudWeather&) const = default;
};

// The noise they are carved from, tiling, made once (make_cloud_textures).
struct CloudTextures {
    // A cube of shape_size^3 texels, RGBA8 (memory order R, G, B, A), x fastest then y (up) then z: r a cloud's heaps
    // (Perlin noise raised by Worley noise's billows, then widened by finer billows), its values spread evenly over
    // 0..1 so that a share c of it is above 1 - c; g, b and a Worley noise's sums at 4, 8 and 16 cells across (its
    // billows, finer and finer). Spans kShapePeriod metres in the world, and kDetailPeriod as the detail that wears
    // the heaps' edges away.
    int shape_size = 0;
    std::vector<uint32_t> shape;
    // A square of map_size^2 texels, RGBA8, x fastest then z, kMapPeriod metres across: r where clouds gather (spread
    // evenly over 0..1 as the heaps are), g how their kind strays from the weather's (0.5: as it is), b and a how far
    // from a place its heaps are read (kStrayUp, kStrayAside metres, less half of it).
    int map_size = 0;
    std::vector<uint32_t> map;
    unsigned id = 0; // changes when they are made again
    static constexpr float kShapePeriod = 5000, kDetailPeriod = 700, kMapPeriod = 48000; // metres
    // The heaps repeat every 5 km: read alike everywhere, a few clouds stood in a grid, lined up towards the horizon in steps.
    // So each place reads them from higher or lower in the cube (other clouds: it repeats upwards too) and from aside,
    // strayed over 7 to 10 km: shared with cloud_march.frag.
    static constexpr float kStrayUp = 7000, kStrayAside = 900; // metres
    static constexpr float kPlanet = 6371000;                                              // the earth's radius, metres
};

// The textures from `seed` (the same seed, the same noise). Shape sides of 32 to 128 texels; the map 64 to 1024.
CloudTextures make_cloud_textures(int shape_size = 64, int map_size = 256, unsigned seed = 1);

// What the cloud cache is drawn from in a frame: the weather, its noise, and how far the wind has carried the clouds
// (metres along x and z; the drift is kept in double and wrapped into each texture's period when used).
struct CloudSky {
    CloudWeather weather;
    const CloudTextures* textures = nullptr;
    double drift_x = 0, drift_z = 0;
    int size = 256;   // the cache's face, texels
    int slices = 32;  // a face drawn again in this many slices, one each frame (1: all of it every frame)
    // Each refresh marched at its own place within each texel and added to the last refreshes' result moved by how far
    // the clouds have gone against the eyes since (docs/CLOUDS.md "Temporal"); off: the texels' middles, blended in place.
    bool temporal = true;
    // The sky reading each band of the cache where its clouds have drifted since it was refreshed (CloudCache::ages).
    bool follow = true;
    // The weather carried along by the wind for `seconds`.
    void step(double seconds);
    // Where the textures are read for a place at (x, z) in the world: each texture's corner, metres, wrapped into its
    // period (the drift and the place taken in double, so the floats added to them in the shader stay small).
    struct Offsets {
        float map[2], shape[2], detail[2];
    };
    Offsets offsets(double x, double z) const;
};

// Tiling noise, for the textures and their tests: Perlin's gradient noise (about -1..1) and Worley's (1 at a cell's
// point, falling to 0 a cell away) at a point given in cells, repeating every `period` cells along each axis.
float tiling_perlin(float x, float y, float z, int period, unsigned seed);
float tiling_worley(float x, float y, float z, int period, unsigned seed);

// The cloud's density at a place, metres from (x, z) in the world (y up, the ground there at 0), without the detail
// that wears its edges (the CPU's copy of cloud_march.frag's coarse density, before CloudWeather::density; 0 outside
// the layer).
float cloud_density(const CloudSky& sky, double x, double z, const gr::Vec3& at);
// How much of the light from `to_light` (unit) reaches (x, z) through the layer (1: none taken), along one ray of a
// few steps: the clouds' shadow there.
float cloud_light_through(const CloudSky& sky, double x, double z, const gr::Vec3& to_light, int steps = 8);
// The clouds' shadows over the ground (docs/CLOUDS.md "Their shadow"): how much of the light comes through the layer, in a
// square map that goes with the clouds (so it holds as they drift, and only its edges and the sun's way are new), a row
// or a few done again each frame, read where a place's way to the light meets the layer's floor.
class CloudShadows {
public:
    static constexpr int kSide = 128;
    static constexpr float kTexel = 80; // metres
    // Moved to the eyes (world) and the way to the light (unit); all of it done at once the first time, over
    // 16 calls after a jump (the weather's, the light's from the sun to the moon).
    void update(const CloudSky& sky, const gr::Vec3& eyes, const gr::Vec3& to_light);
    // How much of the light gets to a place (world), as forward.vert has it (1: all; the map's mean far off).
    float at(const gr::Vec3& world) const;
    const std::vector<uint8_t>& texels() const { return texels_; } // rows along z, of 255
    unsigned version() const { return version_; } // changes as they do
    // For the shader: the eyes; how far the way to the light goes aside, a metre up (x, z); where in the map the eyes'
    // own place is (of its side); its mean.
    struct Place {
        gr::Vec3 eyes{};
        float aside_x = 0, aside_z = 0, u = 0, v = 0, mean = 1;
    };
    const Place& place() const { return place_; }

private:
    std::vector<uint8_t> texels_;
    unsigned version_ = 0;
    Place place_;
    CloudWeather weather_;
    unsigned textures_id_ = 0;
    gr::Vec3 to_light_{};
    double at_x_ = 0, at_z_ = 0;
    int next_row_ = 0, owed_ = 0; // the row to do next, and how many a jump still wants soon
};
// How much of the sky the clouds cover over (x, z) in the world: the weather's coverage where the weather map gathers
// them, about 0 to 1 (past 1, overcast with no holes); the weather's coverage alone without their noise.
float cloud_cover_at(const CloudSky& sky, double x, double z);
// The cache made temporal (CloudSky::temporal, docs/CLOUDS.md "Temporal"). The n-th refresh's place within a texel,
// -0.5 to 0.5 each way: the R2 sequence (from the plastic number, the golden ratio's in two dimensions), whose first n
// places cover the texel evenly for any n, so a texel's running mean is its whole area's.
void cloud_jitter(unsigned n, float& x, float& y);
// How far along a direction going up by `dy` (its y, unit) from the eyes to the shell `height` metres above the ground
// around the earth (cloud_march.frag's to_shell): the layer is met this far out.
float cloud_shell_distance(float dy, float height);
// Where the cache held, at its last refresh, what is now towards `d` (unit): the clouds `height` metres up (met at
// most `farthest` out) moved by `shift_x`, `shift_z` metres against the eyes since (the drift's place in the noise less
// the eyes', then less now: the car's travel less the wind's). The clouds are kilometres away: a direction alone.
gr::Vec3 cloud_history_dir(const gr::Vec3& d, float height, float farthest, float shift_x, float shift_z);

// The extinction a metre of density 1 has (CloudWeather::density 1), per metre: shared with cloud_march.frag.
inline constexpr float kCloudExtinction = 0.008f;

} // namespace openac::render
