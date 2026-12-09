#include "other_cars.h"

#include "car_files.h"

#include "openac/formats/ac/car_lods.h"
#include "openac/render/sky_visibility.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/car_spec.h"

#include "base/file.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <thread>

namespace openac::app {

namespace gr = gt3r::render;

struct OtherCars::Model {
    struct Level {
        ac::OutsideModel drawn;
        float in = 0, out = 0;
        std::unique_ptr<gr::GpuModel> gpu, wheels;
        gr::Vec3 lo, hi;
        bool turning() const { return !drawn.wheel_surfaces.empty(); }
        size_t items() const { return turning() ? 5 : 1; } // the body, then each wheel
    };
    std::vector<Level> levels;
    std::shared_ptr<const sim::CarSpec> spec; // null without data
    float lowest = 0;                         // the model's lowest point
    // The level that casts every one's shadow: the plainest but one (the plainest is made for 200 m and more).
    size_t caster() const { return levels.size() > 1 ? levels.size() - 2 : 0; }
};

namespace {

// A car and the skins it is wanted in.
struct Job {
    std::string car;
    std::vector<std::string> skins;
    std::vector<size_t> to; // where each skin's model goes
};

} // namespace

std::unique_ptr<OtherCars> OtherCars::load(const std::vector<OtherCar>& cars, const OtherCarsOptions& options) {
    const Uint64 t0 = SDL_GetTicksNS();
    std::unique_ptr<OtherCars> out(new OtherCars);
    std::vector<Job> jobs;
    for (const OtherCar& c : cars) {
        auto job = std::find_if(jobs.begin(), jobs.end(), [&](const Job& j) { return j.car == c.car; });
        if (job == jobs.end()) jobs.push_back({c.car, {}, {}}), job = jobs.end() - 1;
        const auto skin = std::find(job->skins.begin(), job->skins.end(), c.skin);
        if (skin != job->skins.end()) {
            out->model_of_.push_back(int(job->to[size_t(skin - job->skins.begin())]));
            continue;
        }
        job->skins.push_back(c.skin), job->to.push_back(out->models_.size());
        out->model_of_.push_back(int(out->models_.size()));
        out->models_.push_back(nullptr);
    }

    std::atomic<size_t> next = 0, bytes = 0;
    const auto read = [&](const Job& job) {
        std::vector<std::string> notes;
        const auto data = sim::car_data_files(job.car);
        std::vector<ac::CarLod> levels = car_levels(job.car, data ? &*data : nullptr);
        if (levels.empty()) throw std::runtime_error("no model");
        const auto main_bytes = gt3r::read_host_file(levels.front().file);
        if (!main_bytes) throw std::runtime_error(levels.front().file + " cannot be read");
        const ac::Kn5 main = ac::Kn5::parse(*main_bytes);
        // The levels from the nearest wanted, which is then shown from any nearer too.
        levels.erase(levels.begin(), levels.begin() + std::min(std::max(options.nearest_level, 0), int(levels.size()) - 1));
        const bool with_main = levels.front().file == car_model_file(job.car, data ? &*data : nullptr);
        levels.front().in = 0;
        std::shared_ptr<const sim::CarSpec> spec;
        if (data) {
            auto read = std::make_shared<sim::CarSpec>(sim::read_car_spec(*data, base_name(job.car)));
            sim::read_car_hull(*read, job.car);
            spec = std::move(read);
        }
        std::string named;
        std::vector<std::map<std::string, Bytes>> skins;
        for (const std::string& s : job.skins) skins.push_back(skin_pictures(job.car, s, named));
        // The levels' shapes once, then each skin's pictures on them.
        std::vector<Model::Level> shapes;
        for (size_t i = 0; i < levels.size(); ++i) {
            Model::Level l;
            l.in = levels[i].in, l.out = levels[i].out;
            if (i == 0 && with_main) {
                l.drawn = ac::outside_model(main, main, &skins.front(), notes, l.in < options.turning_to);
            } else {
                const auto level_bytes = gt3r::read_host_file(levels[i].file);
                if (!level_bytes) continue;
                l.drawn = ac::outside_model(ac::Kn5::parse(*level_bytes), main, &skins.front(), notes, l.in < options.turning_to);
            }
            if (l.drawn.model.meshes.empty()) continue;
            std::vector<gt3r::scene::Model*> parts{&l.drawn.model};
            if (l.turning()) parts.push_back(&l.drawn.wheels);
            render::bake_sky_visibility(parts);
            const gt3r::scene::Model& m = l.drawn.model;
            l.lo = {m.bounds_min[0], m.bounds_min[1], m.bounds_min[2]}, l.hi = {m.bounds_max[0], m.bounds_max[1], m.bounds_max[2]};
            shapes.push_back(std::move(l));
        }
        if (shapes.empty()) throw std::runtime_error("nothing to draw in its models");
        ac::CarPictures pictures(main, gt3r::u32(std::max(options.max_picture, 64)));
        for (size_t k = 0; k < job.skins.size(); ++k) {
            auto m = std::make_unique<Model>();
            m->spec = spec, m->lowest = shapes.front().lo.y;
            pictures.wear(skins[k]);
            for (const Model::Level& s : shapes) {
                Model::Level l;
                l.drawn = s.drawn, l.in = s.in, l.out = s.out, l.lo = s.lo, l.hi = s.hi;
                pictures.dress(l.drawn.model, notes);
                if (l.turning()) pictures.dress(l.drawn.wheels, notes);
                m->levels.push_back(std::move(l));
            }
            out->models_[job.to[k]] = std::move(m); // (its own place: no other thread's)
        }
        bytes += pictures.bytes();
        const std::string first = notes.empty() ? "" : ", " + std::to_string(notes.size()) + " notes, e.g. " + notes.front();
        std::printf("other car %s: %zu levels, %zu skins%s\n", base_name(job.car).c_str(), shapes.size(), job.skins.size(), first.c_str());
    };
    const auto work = [&] {
        for (size_t i; (i = next++) < jobs.size();) try {
                read(jobs[i]);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "other car %s left out: %s\n", base_name(jobs[i].car).c_str(), e.what());
            }
    };
    // (a few at once: each holds its car's whole model file meanwhile)
    std::vector<std::thread> threads;
    for (size_t i = 1; i < std::min<size_t>({jobs.size(), 4, std::max(1u, std::thread::hardware_concurrency())}); ++i) threads.emplace_back(work);
    work();
    for (std::thread& t : threads) t.join();
    out->texture_bytes_ = bytes;
    std::printf("other cars: %zu, of %zu kinds in %zu skins, read in %.1f s; %.0f MB of pictures\n", cars.size(), jobs.size(),
                out->models_.size(), double(SDL_GetTicksNS() - t0) * 1e-9, double(out->texture_bytes_) / 1048576.0);
    return out;
}

OtherCars::~OtherCars() = default;

void OtherCars::place(size_t i, const sim::TrackCollision& ground, const gr::Vec3& position, const gr::Vec3& forward) {
    if (i >= model_of_.size() || model_of_[i] < 0 || !models_[size_t(model_of_[i])]) return;
    const Model& m = *models_[size_t(model_of_[i])];
    Placed p;
    p.model = size_t(model_of_[i]);
    const auto hit = ground.cast({position.x, position.y + 3, position.z}, {0, -1, 0}, 10);
    const sim::V3 at = hit ? hit->point : sim::V3{position.x, position.y, position.z};
    p.ground = at, p.forward = {forward.x, 0, forward.z};
    if (m.spec) { // as its own physics stands it there
        sim::CarSim sim(*m.spec, ground);
        sim.place(at, {forward.x, 0, forward.z});
        p.at = gr::Mat4::from(sim.model_matrix());
    } else {
        p.at = gr::translate({float(at.x), float(at.y) - m.lowest, float(at.z)}) * gr::rotate_y(std::atan2(forward.x, forward.z));
    }
    placed_.push_back(p);
}

bool OtherCars::upload(gr::GpuContext& gpu, std::vector<render::ForwardRenderer::Item>& items) {
    bool ok = true;
    for (auto& m : models_)
        if (m)
            for (Model::Level& l : m->levels) {
                l.gpu = std::make_unique<gr::GpuModel>(gpu, l.drawn.model);
                ok = l.gpu->valid() && ok;
                if (l.turning()) l.wheels = std::make_unique<gr::GpuModel>(gpu, l.drawn.wheels), ok = l.wheels->valid() && ok;
                l.drawn.model = l.drawn.wheels = gt3r::scene::Model{}; // on the GPU now
            }
    for (Placed& p : placed_) {
        p.first_item = items.size(), p.level = -1;
        const Model& m = *models_[p.model];
        for (size_t k = 0; k < m.levels.size(); ++k) {
            const Model::Level& l = m.levels[k];
            for (size_t part = 0; part < l.items(); ++part) {
                items.push_back({part ? l.wheels.get() : l.gpu.get(), p.at, part ? &l.drawn.wheel_surfaces : &l.drawn.surfaces, false, l.lo, l.hi});
                render::ForwardRenderer::Item& item = items.back();
                if (part) item.shown = &l.drawn.wheel_meshes[part - 1];
                item.travels = true, item.hidden = true; // (until look_from())
                item.casts = k == m.caster() ? render::ForwardRenderer::Item::Casts::Always : render::ForwardRenderer::Item::Casts::Never;
            }
        }
    }
    return ok;
}

std::shared_ptr<const sim::CarSpec> OtherCars::spec(size_t i) const { return models_[placed_[i].model]->spec; }

void OtherCars::move(size_t i, const sim::CarSim& car, std::vector<render::ForwardRenderer::Item>& items) {
    Placed& p = placed_[i];
    p.at = gr::Mat4::from(car.model_matrix());
    size_t n = p.first_item;
    for (const Model::Level& l : models_[p.model]->levels) {
        if (n + l.items() > items.size()) return; // (not uploaded yet)
        items[n++].placement = p.at;
        if (!l.turning()) continue;
        for (size_t c = 0; c < 4; ++c) {
            const sim::WheelState& w = car.state().wheels[c];
            const gr::Vec3 middle{l.drawn.wheel_middles[c][0], l.drawn.wheel_middles[c][1], l.drawn.wheel_middles[c][2]};
            render::ForwardRenderer::Item& item = items[n++];
            item.spins = true;
            item.spin = gr::translate(middle) * gr::rotate_x(float(w.turn)) * gr::translate(-middle);
            item.placement = p.at * gr::translate(middle + gr::Vec3{0, float(w.travel), 0}) * gr::rotate_y(float(w.steer)) * gr::translate(-middle) * item.spin;
        }
    }
}

void OtherCars::release_gpu() {
    for (auto& m : models_)
        if (m)
            for (Model::Level& l : m->levels) l.gpu.reset(), l.wheels.reset();
}

void OtherCars::look_from(const gr::Vec3& eyes, std::vector<render::ForwardRenderer::Item>& items) {
    for (Placed& p : placed_) {
        const std::vector<Model::Level>& levels = models_[p.model]->levels;
        const float far = gr::length(p.at.transform_point({0, 0, 0}) - eyes);
        // The level shown is kept a little past its distances, so a head's small movements don't switch it to and fro.
        if (p.level >= 0 && far >= levels[size_t(p.level)].in - 1 && far < levels[size_t(p.level)].out + 1) continue;
        int level = int(levels.size()) - 1; // (past the farthest: still that one)
        for (int i = level; i >= 0; --i)
            if (far < levels[size_t(i)].out) level = i;
        p.level = level;
        size_t n = p.first_item;
        for (size_t i = 0; i < levels.size(); ++i)
            for (size_t k = 0; k < levels[i].items() && n < items.size(); ++k) items[n++].hidden = int(i) != level;
    }
}

} // namespace openac::app
