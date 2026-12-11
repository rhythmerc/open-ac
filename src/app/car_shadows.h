#pragma once
// A car's ambient shadows drawn (ac::AmbientShadows: AC's pictures of the shade under the body and each tyre): an item
// per picture, laid each frame on the track's ground under the car's wheels.
#include "openac/formats/ac/ambient_shadows.h"
#include "openac/render/forward.h"

#include <array>
#include <memory>
#include <vector>

namespace gt3r::render {
class GpuContext;
class GpuModel;
} // namespace gt3r::render

namespace openac::sim {
class CarSim;
class Ground;
} // namespace openac::sim

namespace openac::app {

struct CarShadows {
    ac::AmbientShadows pictures;
    std::unique_ptr<gt3r::render::GpuModel> gpu;
    std::array<std::vector<char>, 5> shown; // per item: its own mesh

    bool empty() const { return pictures.empty(); }
    size_t items() const { return pictures.model.meshes.size(); }
    bool upload(gt3r::render::GpuContext& gpu);
    void release_gpu();
    // Its items, appended to `items`: `moves` the player's car's (drawn as it is), else another's (Item::travels).
    void add_items(std::vector<render::ForwardRenderer::Item>& items, const gt3r::render::Mat4& at, bool moves);
    // Its items from `first` laid on `ground` straight under each of `car`'s wheels (in the air, or off the ground,
    // under its tyre's contact), the car's model drawn at `at`; without the car, flat at the model's y 0 and no
    // tyres'. `tyres`: the tyres' drawn at all.
    void place(std::vector<render::ForwardRenderer::Item>& items, size_t first, const gt3r::render::Mat4& at, const sim::CarSim* car,
               const sim::Ground* ground, bool tyres = true) const;
};

} // namespace openac::app
