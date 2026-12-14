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

#include <deque>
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

    // The car's other glass (find_cabin_glass: side, rear and quarter windows, a glass roof), drawn by the same pass
    // with `others` on: no wipers, each point placed by the way it faces in the car's frame (projected along the car's
    // axis it faces most: the side glass onto the car's z and y, the rear glass onto x and y, a roof onto x and z; glass
    // facing ahead and not the windscreen's takes the windscreen's drops and motion, unwiped). Each kind its own drops,
    // motion and clock (GlassKind): fewer on the side glass, sheltered from the rain while moving. Its drops in two
    // layers, each with its own slots: those running (larger, a share of them; the smaller half of them sticking and
    // slipping while slow) and those clinging (sticking and slipping as their slots creep on, still while they do not).
    // A drop that sticks and slips lags behind its slots by up to a slot (pinned for most of each slot they move, then
    // slipping quickly to catch up), by `travel`.
    bool others = false;
    enum GlassKind { Side, Rear, Roof, kKinds };
    struct Other {
        float flow[2] = {0, 0};   // how far the running drops' slots have moved along its two axes, metres, modulo kFlowSlots slots
        float cling[2] = {0, 0};  // and the clinging drops' (the same way, slower)
        float travel[2] = {0, 0}; // how far the running and the clinging drops' slots have gone to stick and slip by, in
                                  // slots, modulo kFlowSlots
        float drift = 0;          // the way they move, radians from its second axis towards its first
        float streak = 0;         // how far a running drop is drawn out (0 .. 1)
        float clock = 0;          // drops given a slot in all
        float fill = 0.4f;        // the share of the slots holding one
        float size = 1;           // their size
        float running = 0.33f;    // the share of the drops running (the rest clinging)
    };
    Other other[kKinds];
    float since = 0;            // the clock (each kind's) from which their drops show (very negative: wet through at the start)
    float eyes_z = 0;           // the eyes in the car's frame, along it (the glass ahead of them and behind)
    // Each kind's glass's extent on its two axes (lo x, lo y, hi x, hi y; find as glass_boxes): a moving drop that
    // came onto it from off it is not drawn.
    float box[kKinds][4] = {{-1e9f, -1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, 1e9f, 1e9f}};

    // The windscreen's drops in the other glass's two layers too: running (the first; `running` of them, larger) and
    // clinging (the second, smaller; sticking and slipping on as the air pushes them, at `cling_speed`).
    float cling[2] = {0, 0};    // how far the windscreen's clinging drops' slots have moved (x, y), metres, modulo the wrap
    float travel[2] = {0, 0};   // how far its running and clinging drops' slots have gone to stick and slip by, in slots
    float running = 0.2f;       // the share of its drops running
    float slipping[1 + kKinds] = {}; // how far the clinging drops lag as they stick and slip (0 still .. 1 moving): the
                                     // windscreen's, then each kind's

    // The drops' past (GlassPast), for each glass (0 the windscreen, 1 + each kind): how far each layer's slots have
    // moved (running x y, clinging x y, metres) and how long the glass has been drying (seconds, at the rate it dries)
    // since its clock was k / (kPast - 1) of a drop back. A slot shows its last drop, given within a drop of the clock:
    // with these, where it landed (a moving drop that came onto the glass from off it, past an edge, is not drawn) and
    // how far it has dried (shrinking as d^2 falls at a steady rate, gone after its life).
    static constexpr int kPast = 9, kGlasses = 1 + kKinds;
    float past[kGlasses][kPast][4] = {};
    float dried[kGlasses][kPast] = {};
    float life[2] = {60, 120};  // a drop's life drying, seconds: the first plus the second times its size (0..1)
    float meander = 0.2f;       // how far a running drop wanders across its way as it goes (of its slot)
    // The water's film over each glass in heavy rain (glass_film; 0 none .. 1 the most): the windscreen's, then each
    // kind's. The windscreen's comes back over a third of a drop's time after a wiper passes.
    float film[1 + kKinds] = {};
};

// The past of one glass's drop clock (Windscreen::past and dried): what each layer's slots had moved and how long the
// glass had dried when the clock last passed each value, kept back a drop and a little more. The clock moves only while
// it rains, so the drops given before it stopped keep their time: they dry and they run off; and those given when it
// rains again are new, while the old ones keep what they were.
class GlassPast {
public:
    // Now: the clock, the drying so far (seconds), each layer's slots' travel so far (unwrapped, metres).
    struct State {
        double clock = 0, dry = 0;
        double run[2] = {0, 0}, cling[2] = {0, 0};
    };
    void reset() { entries_.clear(), moved_ = {}; }
    void record(const State& now);
    // For k from 0 to kPast - 1: how far each layer has moved since the clock was k / (kPast - 1) back, and how long
    // it has dried since.
    void table(const State& now, float past[Windscreen::kPast][4], float dried[Windscreen::kPast]) const;

private:
    State at(double clock, const State& now) const;
    std::deque<State> entries_;
    State moved_; // as it was when the clock last moved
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

// The car's other glass seen from the driver's `eyes` (in the car's frame, as its meshes are): rays fanned all about
// (every 15 degrees around, from 15 below level to straight up; from the eyes and 15 cm to each side of them, past the
// seat's headrest) to the first triangle within 4 m that is not cut out; where that is blended (glass) and nothing
// solid lies within 60 cm past it (the car's outside: not a dial's glass in front of its face), its mesh is hit. The
// meshes hit at least twice that are not in `skip` (the windscreen's), in the model's order. Its main level only
// (lod 0). None in an open car with no windows up.
std::vector<int> find_cabin_glass(const gt3r::scene::Model& car, const gr::Vec3& eyes, const std::vector<int>& skip);

// Each kind's extent on its two axes (Windscreen::box), from the glass `meshes` of `car` (in the car's frame) placed as
// windscreen.frag places a point: off the windscreen's plane (`glass`), by the way it faces in the car's frame (the
// side glass on its z and y, the rear (behind `eyes_z`) on x and y, a roof on x and z). 1 cm larger each way; a kind
// with no glass: everything.
void glass_boxes(const gt3r::scene::Model& car, const WindscreenGlass& glass, const std::vector<int>& meshes, float eyes_z,
                 float box[Windscreen::kKinds][4]);

// Where the car's glass is, for the rain's sound on it (sound/rain_sound.h RainCabin), in the car's frame: the
// windscreen from `glass`'s extent (its middle, the way it faces out, its area), and the rest of the glass in `glass`'s
// and `others`' meshes (the main level's blended triangles off the windscreen's plane, within 2.5 m of the `eyes` and
// no lower than 45 cm under them: not a lamp's glass), each triangle by the way it faces out (away from the eyes) along
// the car's axis it faces most: across, the side window on that side (x to the car's left); back, the rear glass; up or
// ahead, left out. Each its middle and the way it faces (both by area) and its area; none found: area 0. And whether
// the car has a roof over the eyes: anything of the model's main level (not cut out) straight over them within 1 m.
struct GlassPanel {
    gr::Vec3 middle{}, facing{};
    float area = 0;
};
struct GlassPanels {
    GlassPanel windscreen, left, right, rear;
    bool roof = false;
};
GlassPanels glass_panels(const gt3r::scene::Model& car, const WindscreenGlass& glass, const std::vector<int>& others, const gr::Vec3& eyes);

// How the drops move on the car's other glass (Windscreen::Other: their two axes as the shader projects them), in
// m/s: `velocity` the car's and `accel` its acceleration (less gravity), `down` gravity's way, all in the car's frame
// (x across, y up, z ahead); `intensity` the rain's (light::RainState). Drops held by the glass (contact-angle
// hysteresis) until a force larger than its hold moves them: the larger ones run (gravity's pull grows as their volume,
// the hold as their width; the air's as their height times its speed squared), the smaller cling (docs/RAIN.md "The
// other glass"). The running drops (`along`): the air drags them back along the side glass and the roof (from about
// 20 km/h; 1 m/s along the side at 200 km/h, a little up as it goes), little on the rear glass in the car's wake;
// gravity runs them down vertical glass when the air is slow (2 cm/s); braking, accelerating and a turn throw them the
// other way in the glass's plane (thrown_speed, as on the windscreen). The clinging ones (`cling`,
// their mean speed the running ones' way): still until the air pushes them (from 50 km/h, 3 cm/s at 160 km/h along the
// side glass), sticking and slipping. The share running (`running`): 12% at rest in a drizzle to 25% in heavy rain
// (drops merging into larger ones), up to 60% at speed (the air moving the smaller ones too). Ours, set by eye.
// How fast a braking, accelerating or turning car's force (`force`, m/s^2 in the glass's plane; eased over half a
// second by the caller: a moment's jolt moves none) throws the running drops along the glass: from 0.15 g, 0.2 m/s
// at 0.7 g, 0.25 m/s past 0.9 g. Set by eye (2026-12-14: half of what it was, which the headset showed too quick).
float thrown_speed(float force);

struct GlassDrift {
    float along[Windscreen::kKinds][2];
    float cling[Windscreen::kKinds];
    float running[Windscreen::kKinds];
};
GlassDrift cabin_glass_drift(const gr::Vec3& velocity, const gr::Vec3& accel, const gr::Vec3& down, float intensity = 0);
// The share of the windscreen's drops (windscreen_drop_rate) each kind of other glass is given at `speed` m/s: rain
// falls on glass as it faces into the rain's way relative to the car (falling at about 7 m/s, coming from ahead as fast
// as the car goes): side glass (leaning in a little) a third at rest and a sixth moving; the rear glass most at rest
// and little moving (in the car's wake); a roof all of it.
float cabin_glass_rate(Windscreen::GlassKind kind, float speed);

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
// The windscreen's clinging drops' speed on the glass (the running drops' way) at `speed` m/s, and the share of its
// drops running in rain of `intensity`: as the other glass's (cabin_glass_drift), the air meeting it squarely (the
// small drops moved from about 50 km/h, 4 cm/s at 160 km/h; 12% to 25% running at rest, 60% at speed). Ours.
struct ScreenCling {
    float speed = 0, running = 0;
};
ScreenCling windscreen_cling(float speed, float intensity);
// How far the rain of `intensity` is towards the heaviest the weather gives (0 to light rain, 0.3; 1 from 0.7, a
// downpour): more drops on the glass (not larger: large drops close to the eyes look comical), and a film of water between them (glass_film), so that a downpour
// is hard to see through. Ours, set by eye (2026-12-14: at most a twentieth of the glass was covered).
float downpour(float intensity);
// The film of water over the glass in rain of `intensity` (0 none .. 1 the most; from light rain on, downpour) at
// `speed` m/s (thinner as the air sweeps it: two thirds of it from 180 km/h).
float glass_film(float intensity, float speed);

// How fast the glass dries (Windscreen::dried's seconds a second): only as the rain stops (none in rain of 0.03 or
// more), faster with the air past it (`speed` m/s: twice at 54 km/h).
float glass_drying(float intensity, float speed);

} // namespace openac::render
