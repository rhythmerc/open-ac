#pragma once
// Rain on the windscreen (docs/RAIN.md "The windscreen"): drops drawn on the car's glass itself (its meshes marked
// MeshSurface::windscreen, drawn again over themselves after they are drawn: shaders/windscreen.vert, .frag), so they
// are where the glass is for both eyes. In the glass's own frame (across it, up along it), a grid of slots of
// `slot` metres, each now and then taking a new drop as the rain falls (`clock`: how many drops a slot has been given in
// all); a drop stays until a wiper passes over it (`wiped`: the clock when each cell of a coarser grid over the glass was
// last wiped) or the air blows it off the glass's top at speed (the slots move up the glass by `flow` metres, the drops
// stretched by `streak`). Each drop a little lens: the world about the car (the reflection map) seen through it bent and
// upside down, dark at its rim, a glint of the sky.

#include "render/math3d.h"
#include "scene/model.h"

#include <optional>
#include <vector>

namespace openac::render {

namespace gr = gt3r::render;

struct Windscreen {
    bool on = false;          // drawn (the drops' switch on, the car with a windscreen, rain fallen on it)
    gr::Mat4 to_glass;        // the car's frame (its glass meshes') -> the glass's: x across it, y up along it, z out of it, metres
    float lo[2] = {0, 0}, hi[2] = {0, 0}; // the glass's extent in its frame (x, y)
    float clock = 0;          // drops given a slot in all (its rate the rain's)
    float flow = 0;           // how far the drops have been blown up the glass, metres, modulo kFlowWrap
    float flow_x = 0;         // and across it (its x), metres, modulo the same
    float drift = 0;          // the way they move on the glass, radians from its up towards its x (0: straight up)
    float streak = 0;         // how far a drop is drawn out along the way it is blown, 0 .. 1
    float fill = 0.55f;       // the share of the slots holding a drop
    float size = 1;           // the drops' size (larger in heavy rain)
    float slot = 0.014f;      // a slot's side, metres
    gr::Vec3 sky{};           // the glint's colour (the sky's), in the lighting's space
    // The cells of the wiped grid over the glass's extent, kCellsX across by kCellsY up: the clock when a wiper last
    // passed over each (very negative: never).
    static constexpr int kCellsX = 48, kCellsY = 24;
    float wiped[kCellsX * kCellsY] = {};
    // The slots' flow wraps after this many slots (their numbers taken modulo it, so the wrap is seamless).
    static constexpr int kFlowSlots = 4096;
};

// The windscreen of a car's model (its frame, as its meshes' vertices are: the car's), found from the driver's `eyes`:
// rays fanned ahead (35 degrees each side, 10 down to 20 up) to the first blended (glass) triangle within 2 m; the meshes
// they hit at least three times are its glass. Its plane: through the hits, facing as their triangles do on average
// (away from the eyes); its up the car's up along it; its extent the glass's vertices facing within 45 degrees as it
// does and within 12 cm of the plane, and 2 cm more. None (an open car, an open-wheeler) without three such hits, or
// where the glass is under 50 cm across or 25 cm up it (a small screen or deflector).
struct WindscreenGlass {
    gr::Mat4 from_car;            // the car's frame -> the glass's (x across, y up along it, z out of it)
    float lo[2] = {0, 0}, hi[2] = {0, 0};
    std::vector<int> meshes;      // the model's meshes that are its glass
};
std::optional<WindscreenGlass> find_windscreen(const gt3r::scene::Model& car, const gr::Vec3& eyes);

// Which cells of the wiped grid (Windscreen::wiped, over `glass`'s extent) the wipers cover at each of their frames:
// `parts` the wipers' models (at rest, in the car's frame), `frames[f][k]` part k's placement at frame f (the car's frame
// at rest -> as the animation has it). Each frame's cells are those under it (points along its triangles' edges) and
// between them and the next frame's (the sweep between), so the blade leaves no cell out however fast it goes.
std::vector<std::vector<int>> wiper_cells(const WindscreenGlass& glass, const std::vector<const gt3r::scene::Model*>& parts,
                                          const std::vector<std::vector<gr::Mat4>>& frames);

// How the wipers move through their cycle, for their sound (sound/wiper_sound.h), from the same parts and frames: at each
// frame how far out they are (their points' mean distance from where the first frame, parked, has them: 0 there, 1 at
// the far end) and how far they move to the next frame (the same mean, metres), and where in the cycle (0..1) they are
// furthest out (where they turn back). Empty for no parts.
struct WiperStroke {
    std::vector<float> out, metres;
    double turn = 0.5;
};
WiperStroke wiper_stroke(const std::vector<const gt3r::scene::Model*>& parts, const std::vector<std::vector<gr::Mat4>>& frames);

// How many drops a slot is given a second by rain of `intensity` (light::RainState): about one in 2 s in heavy rain
// (0.5), one in 12 s in a drizzle. Ours.
float windscreen_drop_rate(float intensity);
// How fast the air blows drops up the glass at `speed` m/s: none below about 30 km/h, 0.7 m/s at 200 km/h. Ours.
float windscreen_flow(float speed);

} // namespace openac::render
