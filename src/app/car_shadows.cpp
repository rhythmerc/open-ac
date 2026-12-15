#include "car_shadows.h"

#include "openac/sim/car_sim.h"
#include "openac/sim/track_collision.h"
#include "render/gpu_model.h"

namespace openac::app {

namespace gr = gt3r::render;
using Item = render::ForwardRenderer::Item;

namespace {
// What the shadows' meshes are beyond their model: no shadow of their own.
const std::vector<render::MeshSurface>& plain_surfaces() {
    static const std::vector<render::MeshSurface> s(5, [] {
        render::MeshSurface m;
        m.casts_shadows = false;
        return m;
    }());
    return s;
}
} // namespace

bool CarShadows::upload(gr::GpuContext& ctx) {
    gpu.reset();
    if (empty()) return true;
    gpu = std::make_unique<gr::GpuModel>(ctx, pictures.model, gr::GpuModel::Layout::Joined); // (the model kept: it is small)
    return gpu->valid();
}

void CarShadows::release_gpu() { gpu.reset(); }

void CarShadows::add_items(std::vector<Item>& items, const gr::Mat4& at, bool moves) {
    if (!gpu) return;
    const gt3r::scene::Model& m = pictures.model;
    const gr::Vec3 lo{m.bounds_min[0], m.bounds_min[1], m.bounds_min[2]}, hi{m.bounds_max[0], m.bounds_max[1], m.bounds_max[2]};
    for (size_t k = 0; k < this->items(); ++k) {
        shown[k].assign(this->items(), 0);
        shown[k][k] = 1;
        items.push_back({gpu.get(), at, &plain_surfaces(), moves, lo, hi});
        Item& item = items.back();
        item.shown = &shown[k];
        item.travels = !moves;
        item.casts = Item::Casts::Never;
    }
}

void CarShadows::place(std::vector<Item>& items, size_t first, const gr::Mat4& at, const sim::CarSim* car, const sim::Ground* ground,
                       bool tyres) const {
    if (empty() || items.size() < first + this->items()) return;
    std::array<gr::Vec3, 4> middles{};
    std::array<float, 4> below{};
    ac::GroundPlane plane;
    if (car) {
        const gr::Mat4 into = gr::inverse(at);
        for (size_t c = 0; c < 4; ++c) {
            const sim::WheelState& w = car->state().wheels[c];
            const sim::TyreSpec& t = c < 2 ? car->spec().front.tyre : car->spec().rear.tyre;
            middles[c] = into.transform_point({float(w.hub.x), float(w.hub.y), float(w.hub.z)});
            below[c] = t.radius - float(w.deflection);
            if (ground)
                if (const auto hit = ground->cast(w.hub, {0, -1, 0}, 2.0))
                    below[c] = middles[c].y - into.transform_point({float(hit->point.x), float(hit->point.y), float(hit->point.z)}).y;
        }
        plane = ac::ground_under(middles, below);
    }
    if (pictures.body >= 0) items[first + size_t(pictures.body)].placement = at * ac::body_shadow_at(plane);
    for (size_t c = 0; c < 4; ++c) {
        if (pictures.tyres[c] < 0) continue;
        Item& item = items[first + size_t(pictures.tyres[c])];
        item.hidden = !car || !tyres;
        if (car) item.placement = at * ac::tyre_shadow_at(plane, middles[c], float(car->state().wheels[c].steer));
    }
}

} // namespace openac::app
