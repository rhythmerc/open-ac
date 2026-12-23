#pragma once
// The other cars of a race as they are drawn: each at AC's own detail level for how far it is (formats/ac/car_lods.h), in its
// own skin, where sim::Field has it (a car without data stands on its place). docs/RACE.md.

#include "openac/render/forward.h"
#include "openac/render/lights.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/track_collision.h"

#include "render/math3d.h"
#include "scene/model.h"

#include <SDL3/SDL_platform_defines.h>

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gt3r::render {
class GpuContext;
class GpuModel;
} // namespace gt3r::render

namespace openac::app {

struct OtherCar {
    std::string car;  // its folder (content/cars/<name>)
    std::string skin; // skins/<name>; empty: the first by name
};

// Traffic on the track's lanes (docs/TRAFFIC.md): at most `cars` at once (0: none), from the layout's ai/fast_lane.aip
// (or `lanes`), drawn as these cars' folders (`kinds`; empty: a few of the install's everyday ones).
struct TrafficOptions {
    static constexpr int kAll = 1 << 16; // as many as its density wants (the most anywhere on its lanes, traffic::Traffic::most_wanted)
    int cars = 0;          // at most at once (0: none; kAll: no cap)
    std::string lanes;     // the lanes' file; empty: the layout's ai/fast_lane.aip
    std::vector<std::string> kinds; // drawn as these cars (folders, or names in the content's cars); none: the defaults
    std::string density = "normal"; // traffic::density_spacing
    unsigned seed = 0;              // the same traffic again; 0: new each drive
};

struct OtherCarsOptions {
#if defined(SDL_PLATFORM_ANDROID)
    static constexpr bool kLight = true;
#else
    static constexpr bool kLight = false;
#endif
    int nearest_level = kLight ? 1 : 0;        // the most detailed level drawn (0: the car's main model; 1: the next, from any nearer too)
    float turning_to = 45;                     // m: the levels shown nearer than this have wheels that turn and steer
    int max_picture = kLight ? 1024 : 2048;    // pictures larger than this are halved until they fit
    // The levels' distances (the car's lods.ini) times this: below 1, the plainer ones nearer (which levels turn their
    // wheels stays as it was). The Quest's half: 1.5 ms of a full grid's frame (docs/PLAN.md).
    float detail = kLight ? 0.5f : 1.0f;
    // In a full grid, the distances the levels are shown at times this besides (the levels made stay those made for
    // `detail`); fewer cars, less (grid_scale()). docs/RACE.md "Full grids".
    float full_grid = kLight ? 0.5f : 1.0f;
    // A car with no lower levels of its own (no data/lods.ini, a mod's single model) is given three made from its model,
    // drawn from 15, 45 and 200 m as Kunos' usually are (times `detail`): simplified so that nothing moves by more than
    // this angle as seen from where each starts (radians; 0: none made). Seven tenths of a milliradian: a pixel at 25 a
    // degree.
    float made_levels = 0.0007f;
    // The drivers at their wheels: 0 none, 1 their models' plainer level (`<name>_B.kn5`: rigid pieces on the same bones, the
    // first level's pictures), 2 the models themselves (docs/formats/assetto_corsa.md "The driver"). The Quest's plainer level:
    // a sixth of the triangles, next to nothing of a full grid's frame where the models took 1 ms (docs/PLAN.md).
    int drivers = kLight ? 1 : 2;
    // The install whose content/driver the models are read from (`--game`); empty: the one each car is in
    // (openac/base/game_folder.h).
    std::string game;
};

// Those distances' scale with `others` other cars on the grid: 1 up to a race's default 11, `full` from 23 on, between
// them in between.
inline float grid_scale(size_t others, float full) {
    const float t = (float(others) - 11.0f) / 12.0f;
    return 1.0f + (full - 1.0f) * (t < 0 ? 0.0f : t > 1 ? 1.0f : t);
}

class OtherCars {
public:
    // The cars' models read on a few threads, a car that several drive once; one that cannot be read is said and left out.
    static std::unique_ptr<OtherCars> load(const std::vector<OtherCar>& cars, const OtherCarsOptions& options);
    ~OtherCars();

    // Car `i` (of those asked for) at rest on the ground at `position`, facing `forward`.
    void place(size_t i, const sim::Ground& ground, const gt3r::render::Vec3& position, const gt3r::render::Vec3& forward);
    // The models onto the GPU (then gone from main memory), and an item a level of each placed car added to `items`.
    bool upload(gt3r::render::GpuContext& gpu, std::vector<render::ForwardRenderer::Item>& items);
    void release_gpu();
    // The placed cars, and one's own data (null without), its place on the ground and the way it faces there. move(): drawn as
    // `car` is from now on, its wheels too.
    size_t size() const { return placed_.size(); }
    std::shared_ptr<const sim::CarSpec> spec(size_t i) const;
    const std::string& folder(size_t i) const; // its car's folder
    // The looks (models: a car in a skin) car `i` can wear, its car's in each skin read, and the one it wears. wear(): in
    // `look` (one of looks(i)) from now on.
    std::vector<size_t> looks(size_t i) const;
    size_t look(size_t i) const { return placed_[i].model; }
    void wear(size_t i, size_t look, std::vector<render::ForwardRenderer::Item>& items);
    // Its wheels' middles (LF, RF, LR, RR) in its frame (x to its side, z ahead), all 0 when not known.
    const std::array<gt3r::render::Vec3, 4>& wheels(size_t i) const;
    const sim::V3& ground_place(size_t i) const { return placed_[i].ground; }
    // Where car `i` is drawn now (its model -> world: x to its side, z ahead), and whether it is hidden (hide()).
    const gt3r::render::Mat4& placement(size_t i) const { return placed_[i].at; }
    bool away(size_t i) const { return placed_[i].away; }
    const sim::V3& facing(size_t i) const { return placed_[i].forward; }
    // `braking`: its brake lamps lit; `lights`: its lights on. (Shown again if hidden.)
    void move(size_t i, const sim::CarSim& car, bool braking, bool lights, const sim::Ground* ground,
              std::vector<render::ForwardRenderer::Item>& items);
    // Drawn standing where it is told, without physics (traffic, docs/TRAFFIC.md): its lowest point on `ground_point`,
    // facing `forward` (pitch too), leaning `camber` radians about it; its wheels turned `wheel_turn` radians.
    void move_to(size_t i, const sim::V3& ground_point, const sim::V3& forward, float camber, float wheel_turn, bool braking,
                 bool lights, const sim::Ground* ground, std::vector<render::ForwardRenderer::Item>& items);
    // Not drawn at all until moved again (move_to(), move()).
    void hide(size_t i, std::vector<render::ForwardRenderer::Item>& items);
    // The levels' distances times this (grid_scale()), as they are looked from.
    void set_scale(float scale) { scale_ = scale; }
    // Each car's level for eyes at `eyes`, in the `items` upload() added to.
    void look_from(const gt3r::render::Vec3& eyes, std::vector<render::ForwardRenderer::Item>& items);
    // The shown cars' headlamp beams (light::add_headlamp_beams; one beam a car past kHeadlampsApart from `eyes`).
    void add_headlamps(const gt3r::render::Vec3& eyes, std::vector<render::Light>& lights) const;
    static constexpr float kHeadlampsApart = 40;
    // For a log: the cars shown, how many at each level (nearest first), how many within 30 m of the eyes look_from() was
    // last given, and the nearest's distance there. "" with none shown.
    std::string shown_by_level() const;

    size_t texture_bytes() const { return texture_bytes_; }

private:
    OtherCars() = default;
    struct Model; // a car in a skin
    // A driver model (content/driver/<name>.kn5), posed in each car that has it: one model of all of them, the pictures
    // once, each car shown its own.
    struct Driver {
        std::vector<gt3r::scene::Model> copies; // each car's, as it sits there (its pictures named, not read)
        std::vector<std::vector<render::MeshSurface>> copy_surfaces;
        gt3r::scene::Model model;
        std::vector<render::MeshSurface> surfaces;
        std::vector<std::vector<char>> shown; // each copy's meshes in `model`
        std::unique_ptr<gt3r::render::GpuModel> gpu;
        gt3r::render::Vec3 lo{1, 1, 1}, hi{0, 0, 0};
    };
    std::map<std::string, Driver> drivers_;
    struct Placed {
        size_t model = 0;
        gt3r::render::Mat4 at;
        sim::V3 ground, forward;
        size_t first_item = 0;
        int level = -1;       // shown
        bool away = false;    // hidden (hide())
        int driver_item = -1; // its driver's, -1 none
        size_t shadow_item = 0; // its ambient shadows' first (CarShadows::items() of them)
        std::vector<std::vector<std::array<float, 4>>> glow; // per level, per mesh: its lamps' emission (Item::glow)
    };
    // Its casting levels' items cast its shadow (out on the road) or not (away: hide()).
    void casting(const Placed& p, bool on, std::vector<render::ForwardRenderer::Item>& items) const;
    std::vector<std::unique_ptr<Model>> models_;
    std::vector<int> model_of_; // each car asked for: its model, -1 none
    std::vector<Placed> placed_;
    size_t texture_bytes_ = 0;
    float scale_ = 1;       // set_scale()
    bool uploaded_ = false; // upload() done: the placed cars' items are there
    gt3r::render::Vec3 eyes_{};  // look_from()'s last
};

} // namespace openac::app
