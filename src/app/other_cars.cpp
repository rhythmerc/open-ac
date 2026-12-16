#include "other_cars.h"
#include "car_shadows.h"

#include "car_files.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/car_lights.h"
#include "openac/formats/ac/car_lods.h"
#include "openac/formats/ac/kn5_simplify.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/formats/ac/driver.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/light/headlamps.h"
#include "openac/render/sky_visibility.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/car_spec.h"
#include "openac/sim/start_place.h"

#include "base/file.h"
#include "openac/base/game_folder.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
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
    float lowest = 0;                         // the model's lowest point: its tyres' bottoms, where its wheels are apart
    std::array<gr::Vec3, 4> wheels{};         // its wheels' middles (LF, RF, LR, RR), in its frame; all 0: not known
    std::string folder;
    std::vector<ac::CarLamp> lamps; // data/lights.ini (Level::drawn.lamps_of)
    CarShadows shadows;             // its ambient shadows (each placed car's items share its model)
    std::vector<gr::Vec3> headlamps; // where its headlamps shine from (light::headlamp_places, its nearest level's)
    std::string driver;   // its driver model's name (OtherCars::drivers_), empty none
    int driver_copy = -1; // which of that model's copies is posed in this car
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

// The meshes of `model` (kn5_model's of `file`, `surfaces` one each) that share a material and how they take the light
// joined into one each: a posed driver's rigid pieces (its _B level: 22 of them in 4 materials) drawn in a few draws.
// Meshes in a frame of their own (not kn5_model's) are left as they are.
void join_by_material(const ac::Kn5& file, gt3r::scene::Model& model, std::vector<render::MeshSurface>& surfaces) {
    static const std::array<float, 16> kSame{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (surfaces.size() != model.meshes.size()) return;
    std::vector<gt3r::scene::Mesh> meshes;
    std::vector<render::MeshSurface> kept;
    std::map<std::array<size_t, 3>, size_t> joined; // (material, casts, takes) -> its mesh in `meshes`
    for (size_t i = 0; i < model.meshes.size(); ++i) {
        gt3r::scene::Mesh& m = model.meshes[i];
        const render::MeshSurface& s = surfaces[i];
        const bool one = m.primitives.size() == 1 && m.transform == kSame && m.node >= 0 && size_t(m.node) < file.nodes.size();
        const std::array<size_t, 3> key{one ? file.nodes[size_t(m.node)].material : ~size_t(0), s.casts_shadows, s.takes_shadows};
        const auto at = one ? joined.find(key) : joined.end();
        if (at == joined.end()) {
            if (one) joined[key] = meshes.size();
            meshes.push_back(std::move(m)), kept.push_back(s);
            continue;
        }
        gt3r::scene::Mesh& into = meshes[at->second];
        const gt3r::u32 base = gt3r::u32(into.vertices.size());
        into.vertices.insert(into.vertices.end(), m.vertices.begin(), m.vertices.end());
        for (const gt3r::u32 k : m.indices) into.indices.push_back(base + k);
        into.primitives[0].index_count = gt3r::u32(into.indices.size());
    }
    model.meshes = std::move(meshes), surfaces = std::move(kept);
}

// `main` (read from `file`) simplified to be seen from `distance` metres at `angle` (ac::simplify_for_distance), kept in
// the car's folder beside it as Content Manager keeps the levels it makes: `<model>_openac_lod_<distance>m.kn5` (its
// "_lod" keeping it from being taken for the car's model), and beside that a `.key` naming the model's size and time, the
// angle and distance it was made for and the simplifier's version. Read from there when the key matches, else made again.
ac::Kn5 made_level(const std::string& car, const std::string& file, const ac::Kn5& main, float distance, float angle, int& kept) {
    const std::string name = base_name(file);
    std::string stem = name.substr(0, name.size() > 4 ? name.size() - 4 : name.size());
    char key[160] = "";
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(car))
        if (e.name == name)
            std::snprintf(key, sizeof key, "%s %llu %lld %.6f %.2f v%d", name.c_str(), (unsigned long long)e.size, (long long)e.mtime, double(angle),
                          double(distance), ac::kDistanceSimplifyVersion);
    char level[32];
    std::snprintf(level, sizeof level, "_openac_lod_%.0fm", double(distance));
    const std::string path = car + "/" + stem + level + ".kn5", key_path = path + ".key";
    if (key[0])
        if (const auto said = gt3r::read_host_file(key_path); said && std::string(said->begin(), said->end()) == key)
            if (const auto bytes = gt3r::read_host_file(path)) try {
                    ac::Kn5 m = ac::Kn5::parse(*bytes, false);
                    ++kept;
                    return m;
                } catch (const std::exception&) {
                }
    ac::Kn5 made;
    made.version = main.version, made.materials = main.materials, made.nodes = main.nodes;
    ac::simplify_for_distance(made, distance, angle);
    if (key[0] && gt3r::write_host_file(path, ac::write_kn5(made)))
        gt3r::write_host_file(key_path, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(key), std::strlen(key)));
    return made;
}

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
    // The driver models, each read once (with its pictures, for the copies' names and the one set of them).
    std::mutex driver_lock;
    std::map<std::string, std::shared_ptr<const ac::Kn5>> driver_files;
    std::map<std::string, std::shared_ptr<const ac::Kn5>> driver_drawn; // the level drawn: driver_files' or its _B
    // The driver at the wheel of a car: its driver3d.ini's model, posed by its driver_base_pos.knh. Its name, empty none.
    const auto seat_driver = [&](const std::string& car, const std::map<std::string, std::string>* data, std::vector<std::string>& notes,
                                 int& copy) -> std::string {
        if (!data || options.drivers <= 0) return {};
        const auto ini = data->find("driver3d.ini");
        const auto pose_bytes = gt3r::read_host_file(car + "/driver_base_pos.knh");
        if (ini == data->end()) return {};
        const auto name = ac::AcIni::parse(ini->second).get("MODEL", "NAME");
        if (!name || name->empty()) return {};
        try {
            // The pose: the car's own file, else (when it holds no bones: the 787B's) the steering's animation with the
            // wheel straight, its middle frame, which the pose files are (docs/formats/assetto_corsa.md "The driver").
            auto pose = pose_bytes ? ac::parse_knh(*pose_bytes) : std::map<std::string, std::array<float, 16>>{};
            if (!pose.count("DRIVER:RIG_Center"))
                if (const auto steer = gt3r::read_host_file(car + "/animations/steer.ksanim")) pose = ac::ksanim_frame(*steer, 0.5);
            if (!pose.count("DRIVER:RIG_Center")) return {}; // (not seated: better none than one standing up)
            std::shared_ptr<const ac::Kn5> file, drawn;
            {
                std::lock_guard<std::mutex> hold(driver_lock); // (read under the lock: a few at most, each once)
                const auto read_kn5 = [&](const std::string& n) -> std::shared_ptr<const ac::Kn5> {
                    auto bytes = gt3r::read_host_file(game_folder(options.game, car) + "/content/driver/" + n + ".kn5");
                    return bytes ? std::make_shared<const ac::Kn5>(ac::Kn5::parse(*bytes)) : nullptr;
                };
                auto& f = driver_files[*name];
                if (!f && !(f = read_kn5(*name))) throw std::runtime_error("content/driver/" + *name + ".kn5 cannot be read");
                auto& b = driver_drawn[*name];
                if (!b) b = options.drivers == 1 ? read_kn5(*name + "_B") : f;
                if (!b) b = f; // (no plainer level: the model itself)
                file = f, drawn = b;
            }
            ac::Kn5ModelOptions o;
            o.pictures = file.get(), o.texels = false;
            std::vector<render::MeshSurface> surfaces;
            const ac::Kn5 seated = ac::posed_driver(*drawn, pose);
            gt3r::scene::Model posed = ac::kn5_model(seated, o, notes, &surfaces);
            if (posed.meshes.empty()) return {};
            join_by_material(seated, posed, surfaces);
            std::lock_guard<std::mutex> hold(driver_lock);
            Driver& d = out->drivers_[*name];
            copy = int(d.copies.size());
            d.copies.push_back(std::move(posed)), d.copy_surfaces.push_back(std::move(surfaces));
            return *name;
        } catch (const std::exception& e) {
            notes.push_back(std::string("its driver: ") + e.what());
            return {};
        }
    };
    const auto read = [&](const Job& job) {
        std::vector<std::string> notes;
        const auto data = sim::car_data_files(job.car);
        int driver_copy = -1;
        const std::string driver = seat_driver(job.car, data ? &*data : nullptr, notes, driver_copy);
        std::vector<ac::CarLod> levels = car_levels(job.car, data ? &*data : nullptr);
        if (levels.empty()) throw std::runtime_error("no model");
        const auto main_bytes = gt3r::read_host_file(levels.front().file);
        if (!main_bytes) throw std::runtime_error(levels.front().file + " cannot be read");
        const ac::Kn5 main = ac::Kn5::parse(*main_bytes);
        // A single model: three lower levels made from it, drawn from where Kunos' usually are (15, 45 and 200 m) and each
        // made for where it starts (`made_for`: the distance each was simplified for; 0, as it is). The Quest's (nearest
        // level 1, detail a half): the first from 0 to 22.5 m, made for 7.5, as Kunos' second level is drawn there.
        std::vector<float> made_for(levels.size(), 0.0f);
        if (levels.size() == 1 && options.made_levels > 0) {
            const float far = levels.front().out > 200 ? levels.front().out : 1e9f; // (its lods.ini's lower files missing)
            const std::string file = levels.front().file;
            levels.front().out = 15;
            levels.push_back({file, 15, 45}), levels.push_back({file, 45, 200}), levels.push_back({file, 200, far});
            made_for = {0.0f, 15.0f, 45.0f, 200.0f};
        }
        // The levels from the nearest wanted, which is then shown from any nearer too.
        const int skipped = std::min(std::max(options.nearest_level, 0), int(levels.size()) - 1);
        levels.erase(levels.begin(), levels.begin() + skipped), made_for.erase(made_for.begin(), made_for.begin() + skipped);
        const bool with_main = levels.front().file == car_model_file(job.car, data ? &*data : nullptr) && made_for.front() == 0;
        levels.front().in = 0;
        std::shared_ptr<const sim::CarSpec> spec;
        if (data) {
            auto read = std::make_shared<sim::CarSpec>(sim::read_car_spec(*data, base_name(job.car)));
            sim::read_car_hull(*read, job.car);
            spec = std::move(read);
        }
        std::vector<ac::CarLamp> lamps;
        if (data)
            if (const auto li = data->find("lights.ini"); li != data->end()) lamps = ac::read_car_lights(ac::AcIni::parse(li->second));
        const ac::AmbientShadows shadows = ac::read_ambient_shadows(job.car, data ? &*data : nullptr, notes);
        std::vector<std::string> lamp_nodes;
        for (const ac::CarLamp& lamp : lamps) lamp_nodes.push_back(lamp.node);
        std::string named;
        std::vector<std::map<std::string, Bytes>> skins;
        for (const std::string& s : job.skins) skins.push_back(skin_pictures(job.car, s, named));
        // The levels' shapes once, then each skin's pictures on them.
        std::vector<Model::Level> shapes;
        double made_ms = 0; // making lower levels (or reading those kept)
        int made_kept = 0;  // of them read as kept
        for (size_t i = 0; i < levels.size(); ++i) {
            Model::Level l;
            const float detail = std::max(options.detail, 0.05f);
            l.in = levels[i].in * detail, l.out = levels[i].out * detail;
            const bool turning = levels[i].in < options.turning_to;
            if (i == 0 && with_main) {
                l.drawn = ac::outside_model(main, main, &skins.front(), notes, turning, &lamp_nodes);
            } else if (made_for[i] > 0) {
                const auto began = std::chrono::steady_clock::now();
                const ac::Kn5 made = made_level(job.car, levels[i].file, main, made_for[i] * detail, options.made_levels, made_kept);
                made_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
                l.drawn = ac::outside_model(made, main, &skins.front(), notes, turning, &lamp_nodes);
            } else {
                const auto level_bytes = gt3r::read_host_file(levels[i].file);
                if (!level_bytes) continue;
                l.drawn = ac::outside_model(ac::Kn5::parse(*level_bytes), main, &skins.front(), notes, turning, &lamp_nodes);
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
            m->spec = spec, m->lowest = shapes.front().lo.y, m->folder = job.car, m->driver = driver, m->driver_copy = driver_copy;
            // A level whose wheels are apart has its bounds without them: its lowest point is then the body's (its splitter,
            // its floor), and stood on that the tyres sank into the road by the car's ground clearance. The tyres' bottoms.
            if (const Model::Level& near = shapes.front(); near.turning()) {
                for (size_t w = 0; w < 4; ++w) {
                    const auto& c = near.drawn.wheel_middles[w];
                    m->wheels[w] = {c[0], c[1], c[2]};
                    const float radius = spec ? (w < 2 ? spec->front.tyre.radius : spec->rear.tyre.radius) : 0.0f;
                    if (radius > 0) m->lowest = std::min(m->lowest, c[1] - radius);
                }
            }
            m->lamps = lamps;
            m->headlamps = light::headlamp_places(shapes.front().drawn.model, shapes.front().drawn.lamps_of, lamps);
            m->shadows.pictures = shadows;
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
        // Each level: its distances, its draws (the body's and its wheels', each a mesh's primitive) and triangles.
        std::string each;
        for (const Model::Level& l : shapes) {
            size_t draws = 0, triangles = 0;
            const auto count = [&](const gt3r::scene::Model& m, size_t copies) {
                for (const gt3r::scene::Mesh& mesh : m.meshes)
                    for (const gt3r::scene::Primitive& p : mesh.primitives) draws += copies, triangles += copies * p.index_count / 3;
            };
            count(l.drawn.model, 1);
            if (l.turning()) count(l.drawn.wheels, 1); // (its four items each draw their own wheel's meshes of it)
            char one[96];
            std::snprintf(one, sizeof one, "%s%.0f-%.0f m %zu draws %zuk", each.empty() ? "" : ", ", double(l.in), double(l.out), draws, triangles / 1000);
            each += one;
        }
        char made[48] = "";
        if (made_ms > 0) std::snprintf(made, sizeof made, ", lower levels %s in %.0f ms", made_kept ? "read" : "made", made_ms);
        std::printf("other car %s: %zu levels (%s)%s, %zu skins%s\n", base_name(job.car).c_str(), shapes.size(), each.c_str(), made, job.skins.size(),
                    first.c_str());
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
    // Each driver model: its copies in one, with its pictures read once.
    for (auto& [name, d] : out->drivers_) {
        std::vector<std::string> notes;
        ac::Kn5ModelOptions o;
        o.max_picture = gt3r::u32(std::max(options.max_picture / 2, 64));
        o.pictures = driver_files[name].get();
        std::vector<render::MeshSurface> surfaces; // (as the copies were made: their detail pictures too)
        const gt3r::scene::Model dressed = ac::kn5_model(*driver_drawn[name], o, notes, &surfaces);
        bool same = true;
        for (const gt3r::scene::Model& c : d.copies) {
            same = same && c.textures.size() == dressed.textures.size();
            for (size_t t = 0; same && t < c.textures.size(); ++t) same = c.textures[t].name == dressed.textures[t].name;
        }
        if (!same) std::printf("note: driver %s: its copies' pictures differ (drawn without them)\n", name.c_str());
        else d.model.textures = dressed.textures;
        for (size_t t = 0; t < d.model.textures.size(); ++t) bytes += d.model.textures[t].rgba.size();
        for (size_t k = 0; k < d.copies.size(); ++k) {
            gt3r::scene::Model& c = d.copies[k];
            std::vector<char> shown(d.model.meshes.size(), 0);
            for (gt3r::scene::Mesh& mesh : c.meshes) {
                if (!same)
                    for (auto& p : mesh.primitives) p.texture = -1;
                d.model.meshes.push_back(std::move(mesh)), shown.push_back(1);
            }
            d.surfaces.insert(d.surfaces.end(), d.copy_surfaces[k].begin(), d.copy_surfaces[k].end());
            for (int a = 0; a < 3; ++a) {
                d.model.bounds_min[a] = k ? std::min(d.model.bounds_min[a], c.bounds_min[a]) : c.bounds_min[a];
                d.model.bounds_max[a] = k ? std::max(d.model.bounds_max[a], c.bounds_max[a]) : c.bounds_max[a];
            }
            d.shown.push_back(std::move(shown));
        }
        for (std::vector<char>& s : d.shown) s.resize(d.model.meshes.size(), 0);
        d.lo = {d.model.bounds_min[0], d.model.bounds_min[1], d.model.bounds_min[2]};
        d.hi = {d.model.bounds_max[0], d.model.bounds_max[1], d.model.bounds_max[2]};
        d.copies.clear(), d.copy_surfaces.clear();
        size_t triangles = 0;
        for (const gt3r::scene::Mesh& m : d.model.meshes)
            for (const auto& p : m.primitives) triangles += p.index_count / 3;
        std::printf("driver %s%s: in %zu cars, %zu meshes, %zuk triangles in all\n", name.c_str(),
                    driver_drawn[name] != driver_files[name] ? " (its _B level)" : "", d.shown.size(), d.model.meshes.size(),
                    (triangles + 500) / 1000);
    }
    out->texture_bytes_ = bytes;
    std::printf("other cars: %zu, of %zu kinds in %zu skins, read in %.1f s; %.0f MB of pictures\n", cars.size(), jobs.size(),
                out->models_.size(), double(SDL_GetTicksNS() - t0) * 1e-9, double(out->texture_bytes_) / 1048576.0);
    return out;
}

OtherCars::~OtherCars() = default;

void OtherCars::place(size_t i, const sim::Ground& ground, const gr::Vec3& position, const gr::Vec3& forward) {
    if (i >= model_of_.size() || model_of_[i] < 0 || !models_[size_t(model_of_[i])]) return;
    const Model& m = *models_[size_t(model_of_[i])];
    Placed p;
    p.model = size_t(model_of_[i]);
    const auto hit = sim::ground_under(ground, {position.x, position.y, position.z});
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
    for (auto& [name, d] : drivers_) {
        d.gpu = std::make_unique<gr::GpuModel>(gpu, d.model, gr::GpuModel::Layout::Joined);
        ok = d.gpu->valid() && ok;
        d.model = gt3r::scene::Model{}; // on the GPU now
    }
    for (auto& m : models_)
        if (m)
            for (Model::Level& l : m->levels) {
                l.gpu = std::make_unique<gr::GpuModel>(gpu, l.drawn.model, gr::GpuModel::Layout::Joined);
                ok = l.gpu->valid() && ok;
                if (l.turning()) l.wheels = std::make_unique<gr::GpuModel>(gpu, l.drawn.wheels, gr::GpuModel::Layout::Joined), ok = l.wheels->valid() && ok;
                l.drawn.model = l.drawn.wheels = gt3r::scene::Model{}; // on the GPU now
            }
    for (auto& m : models_)
        if (m) ok = m->shadows.upload(gpu) && ok;
    for (Placed& p : placed_) {
        p.first_item = items.size(), p.level = -1;
        const Model& m = *models_[p.model];
        p.glow.assign(m.levels.size(), {});
        for (size_t k = 0; k < m.levels.size(); ++k)
            if (!m.lamps.empty()) p.glow[k].resize(m.levels[k].drawn.lamps_of.size());
        for (size_t k = 0; k < m.levels.size(); ++k) {
            const Model::Level& l = m.levels[k];
            for (size_t part = 0; part < l.items(); ++part) {
                items.push_back({part ? l.wheels.get() : l.gpu.get(), p.at, part ? &l.drawn.wheel_surfaces : &l.drawn.surfaces, false, l.lo, l.hi});
                render::ForwardRenderer::Item& item = items.back();
                if (part) item.shown = &l.drawn.wheel_meshes[part - 1];
                else if (!p.glow[k].empty()) item.glow = &p.glow[k];
                item.travels = true, item.hidden = true; // (until look_from())
                item.casts = k == m.caster() ? render::ForwardRenderer::Item::Casts::Always : render::ForwardRenderer::Item::Casts::Never;
            }
        }
        // Its driver (inside the car: no shadow of its own), shown by look_from().
        if (const auto d = drivers_.find(m.driver); d != drivers_.end() && d->second.gpu && m.driver_copy >= 0) {
            const Driver& dr = d->second;
            p.driver_item = int(items.size());
            items.push_back({dr.gpu.get(), p.at, &dr.surfaces, false, dr.lo, dr.hi});
            render::ForwardRenderer::Item& item = items.back();
            item.shown = &dr.shown[size_t(m.driver_copy)];
            item.travels = true, item.hidden = true, item.casts = render::ForwardRenderer::Item::Casts::Never;
        }
        p.shadow_item = items.size();
        models_[p.model]->shadows.add_items(items, p.at, false);
        for (size_t k = p.shadow_item; k < items.size(); ++k) items[k].hidden = true; // (until look_from())
    }
    uploaded_ = true;
    return ok;
}

std::shared_ptr<const sim::CarSpec> OtherCars::spec(size_t i) const { return models_[placed_[i].model]->spec; }

const std::string& OtherCars::folder(size_t i) const { return models_[placed_[i].model]->folder; }

std::vector<size_t> OtherCars::looks(size_t i) const {
    std::vector<size_t> out;
    const std::string& car = models_[placed_[i].model]->folder;
    for (size_t m = 0; m < models_.size(); ++m)
        if (models_[m] && models_[m]->folder == car) out.push_back(m);
    return out;
}

void OtherCars::wear(size_t i, size_t look, std::vector<render::ForwardRenderer::Item>& items) {
    Placed& p = placed_[i];
    if (p.model == look || look >= models_.size() || !models_[look] || models_[look]->folder != models_[p.model]->folder) return;
    p.model = look;
    // Its items drawn with the skin's model, its levels' shapes the same (its driver and its shadows the car's: kept).
    size_t n = p.first_item;
    for (const Model::Level& l : models_[look]->levels) {
        if (!uploaded_ || n + l.items() > items.size()) return; // (not uploaded yet: upload() takes it)
        for (size_t part = 0; part < l.items(); ++part) {
            render::ForwardRenderer::Item& item = items[n++];
            item.model = part ? l.wheels.get() : l.gpu.get();
            item.surfaces = part ? &l.drawn.wheel_surfaces : &l.drawn.surfaces;
            if (part) item.shown = &l.drawn.wheel_meshes[part - 1];
        }
    }
}

const std::array<gr::Vec3, 4>& OtherCars::wheels(size_t i) const { return models_[placed_[i].model]->wheels; }

void OtherCars::move(size_t i, const sim::CarSim& car, bool braking, bool lights, const sim::Ground* ground,
                     std::vector<render::ForwardRenderer::Item>& items) {
    Placed& p = placed_[i];
    const Model& model = *models_[p.model];
    if (p.away) p.away = false, p.level = -1, casting(p, true, items); // (look_from() shows a level again)
    for (size_t k = 0; k < p.glow.size(); ++k)
        ac::lamp_glow(model.lamps, model.levels[k].drawn.lamps_of, braking, lights, p.glow[k]);
    p.at = gr::Mat4::from(car.model_matrix());
    if (p.driver_item >= 0 && size_t(p.driver_item) < items.size()) items[size_t(p.driver_item)].placement = p.at;
    if (p.level >= 0) model.shadows.place(items, p.shadow_item, p.at, &car, ground, p.level == 0);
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

void OtherCars::move_to(size_t i, const sim::V3& ground_point, const sim::V3& forward, float camber, float wheel_turn, bool braking,
                        bool lights, const sim::Ground* ground, std::vector<render::ForwardRenderer::Item>& items) {
    Placed& p = placed_[i];
    const Model& model = *models_[p.model];
    if (p.away) p.away = false, p.level = -1, casting(p, true, items); // (look_from() shows a level again)
    for (size_t k = 0; k < p.glow.size(); ++k)
        ac::lamp_glow(model.lamps, model.levels[k].drawn.lamps_of, braking, lights, p.glow[k]);
    // The model's frame: z along `forward`, x to its side (level, then leant by the camber about z), y up from both.
    const float fl = float(std::sqrt(sim::dot(forward, forward)));
    const gr::Vec3 z = fl > 0 ? gr::Vec3{float(forward.x) / fl, float(forward.y) / fl, float(forward.z) / fl} : gr::Vec3{0, 0, 1};
    gr::Vec3 x = gr::normalize(gr::Vec3{z.z, 0, -z.x});
    gr::Vec3 y = gr::cross(z, x);
    const float c = std::cos(camber), s = std::sin(camber);
    const gr::Vec3 xl = x * c + y * s, yl = y * c - x * s;
    x = xl, y = yl;
    gr::Mat4 at;
    at.m[0] = x.x, at.m[1] = x.y, at.m[2] = x.z, at.m[3] = 0;
    at.m[4] = y.x, at.m[5] = y.y, at.m[6] = y.z, at.m[7] = 0;
    at.m[8] = z.x, at.m[9] = z.y, at.m[10] = z.z, at.m[11] = 0;
    at.m[12] = float(ground_point.x) - y.x * model.lowest, at.m[13] = float(ground_point.y) - y.y * model.lowest;
    at.m[14] = float(ground_point.z) - y.z * model.lowest, at.m[15] = 1;
    p.at = at;
    if (p.driver_item >= 0 && size_t(p.driver_item) < items.size()) items[size_t(p.driver_item)].placement = p.at;
    if (p.level >= 0) model.shadows.place(items, p.shadow_item, p.at, nullptr, ground, false);
    size_t n = p.first_item;
    for (const Model::Level& l : model.levels) {
        if (n + l.items() > items.size()) return; // (not uploaded yet)
        items[n++].placement = p.at;
        if (!l.turning()) continue;
        for (size_t w = 0; w < 4; ++w) {
            const gr::Vec3 middle{l.drawn.wheel_middles[w][0], l.drawn.wheel_middles[w][1], l.drawn.wheel_middles[w][2]};
            render::ForwardRenderer::Item& item = items[n++];
            item.spins = true;
            item.spin = gr::translate(middle) * gr::rotate_x(wheel_turn) * gr::translate(-middle);
            item.placement = p.at * item.spin;
        }
    }
}

void OtherCars::casting(const Placed& p, bool on, std::vector<render::ForwardRenderer::Item>& items) const {
    if (!uploaded_) return; // (its items not there yet)
    const Model& model = *models_[p.model];
    size_t n = p.first_item;
    for (size_t k = 0; k < model.levels.size(); ++k)
        for (size_t part = 0; part < model.levels[k].items() && n < items.size(); ++part, ++n)
            if (k == model.caster()) items[n].casts = on ? render::ForwardRenderer::Item::Casts::Always : render::ForwardRenderer::Item::Casts::Never;
}

void OtherCars::hide(size_t i, std::vector<render::ForwardRenderer::Item>& items) {
    Placed& p = placed_[i];
    if (p.away) return;
    p.away = true, p.level = -1;
    // Not drawn, and no shadow either: its caster level casts while hidden only while it is out (a slot without a car
    // stands where the drive started, and cast every one's shadow there).
    casting(p, false, items);
    const Model& model = *models_[p.model];
    size_t n = p.first_item;
    for (const Model::Level& l : model.levels)
        for (size_t k = 0; k < l.items() && n < items.size(); ++k) items[n++].hidden = true;
    if (p.driver_item >= 0 && size_t(p.driver_item) < items.size()) items[size_t(p.driver_item)].hidden = true;
    for (size_t k = p.shadow_item; k < p.shadow_item + model.shadows.items() && k < items.size(); ++k) items[k].hidden = true;
}

void OtherCars::release_gpu() {
    for (auto& m : models_)
        if (m)
            for (Model::Level& l : m->levels) l.gpu.reset(), l.wheels.reset();
    for (auto& m : models_)
        if (m) m->shadows.release_gpu();
    for (auto& [name, d] : drivers_) d.gpu.reset();
}

void OtherCars::add_headlamps(const gr::Vec3& eyes, std::vector<render::Light>& lights) const {
    for (const Placed& p : placed_)
        if (p.level >= 0 && !p.away)
            light::add_headlamp_beams(models_[p.model]->headlamps, p.at,
                                      gr::length(p.at.transform_point({0, 0, 0}) - eyes) > kHeadlampsApart, lights);
}

void OtherCars::look_from(const gr::Vec3& eyes, std::vector<render::ForwardRenderer::Item>& items) {
    eyes_ = eyes;
    for (Placed& p : placed_) {
        if (p.away) continue;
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
        // Its driver with every level but the plainest (made for 200 m and more): it comes and goes as the car changes too.
        if (p.driver_item >= 0 && size_t(p.driver_item) < items.size())
            items[size_t(p.driver_item)].hidden = levels.size() > 1 && size_t(level) == levels.size() - 1;
        // Its ambient shadows likewise (the tyres' with the nearest level only: move()).
        const CarShadows& sh = models_[p.model]->shadows;
        if (sh.pictures.body >= 0 && p.shadow_item + sh.items() <= items.size())
            items[p.shadow_item + size_t(sh.pictures.body)].hidden = levels.size() > 1 && size_t(level) == levels.size() - 1;
    }
}

std::string OtherCars::shown_by_level() const {
    std::vector<int> at;
    int shown = 0, near = 0;
    float nearest = 1e9f;
    for (const Placed& p : placed_) {
        if (p.away || p.level < 0) continue;
        ++shown;
        if (size_t(p.level) >= at.size()) at.resize(size_t(p.level) + 1);
        ++at[size_t(p.level)];
        const float far = gr::length(p.at.transform_point({0, 0, 0}) - eyes_);
        nearest = std::min(nearest, far), near += far < 30;
    }
    if (shown == 0) return "";
    std::string each;
    for (size_t i = 0; i < at.size(); ++i) each += (i ? " " : "") + std::to_string(at[i]);
    char out[160];
    std::snprintf(out, sizeof out, "%d shown, by level %s; %d within 30 m, the nearest %.0f m", shown, each.c_str(), near, double(nearest));
    return out;
}

} // namespace openac::app
