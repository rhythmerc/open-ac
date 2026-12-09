#pragma once
// The other cars of a race as they are drawn: each at AC's own detail level for how far it is (formats/ac/car_lods.h), in its
// own skin, where sim::Field has it (a car without data stands on its place). No sound yet, nothing to hit. docs/RACE.md.

#include "openac/render/forward.h"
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

struct OtherCarsOptions {
#if defined(SDL_PLATFORM_ANDROID)
    static constexpr bool kLight = true;
#else
    static constexpr bool kLight = false;
#endif
    int nearest_level = kLight ? 1 : 0;        // the most detailed level drawn (0: the car's main model; 1: the next, from any nearer too)
    float turning_to = 45;                     // m: the levels shown nearer than this have wheels that turn and steer, and
                                               // a driver at the wheel
    int max_picture = kLight ? 1024 : 2048;    // pictures larger than this are halved until they fit
};

class OtherCars {
public:
    // The cars' models read on a few threads, a car that several drive once; one that cannot be read is said and left out.
    static std::unique_ptr<OtherCars> load(const std::vector<OtherCar>& cars, const OtherCarsOptions& options);
    ~OtherCars();

    // Car `i` (of those asked for) at rest on the ground at `position`, facing `forward`.
    void place(size_t i, const sim::TrackCollision& ground, const gt3r::render::Vec3& position, const gt3r::render::Vec3& forward);
    // The models onto the GPU (then gone from main memory), and an item a level of each placed car added to `items`.
    bool upload(gt3r::render::GpuContext& gpu, std::vector<render::ForwardRenderer::Item>& items);
    void release_gpu();
    // The placed cars, and one's own data (null without), its place on the ground and the way it faces there. move(): drawn as
    // `car` is from now on, its wheels too.
    size_t size() const { return placed_.size(); }
    std::shared_ptr<const sim::CarSpec> spec(size_t i) const;
    const std::string& folder(size_t i) const; // its car's folder
    const sim::V3& ground_place(size_t i) const { return placed_[i].ground; }
    const sim::V3& facing(size_t i) const { return placed_[i].forward; }
    void move(size_t i, const sim::CarSim& car, std::vector<render::ForwardRenderer::Item>& items);
    // Each car's level for eyes at `eyes`, in the `items` upload() added to.
    void look_from(const gt3r::render::Vec3& eyes, std::vector<render::ForwardRenderer::Item>& items);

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
        int driver_item = -1; // its driver's, -1 none
    };
    std::vector<std::unique_ptr<Model>> models_;
    std::vector<int> model_of_; // each car asked for: its model, -1 none
    std::vector<Placed> placed_;
    size_t texture_bytes_ = 0;
};

} // namespace openac::app
