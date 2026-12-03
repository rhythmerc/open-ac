#include "scene_view.h"

#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/track.h"
#include "openac/render/forward.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/car_spec.h"
#include "openac/sim/track_collision.h"

#include "base/file.h"
#include "formats/png_writer.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "render/math3d.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <cmath>
#include <cstdio>
#include <future>
#include <memory>
#include <vector>

namespace openac::app {

namespace gr = gt3r::render;

namespace {

std::string base_name(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

// A car folder's model: <folder>/<folder name>.kn5, else its first .kn5 that is not a lower detail level.
std::string car_model_file(const std::string& folder) {
    const std::string own = folder + "/" + base_name(folder) + ".kn5";
    if (gt3r::host_path_exists(own)) return own;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
        if (!e.dir && e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".kn5") == 0 && e.name.find("_lod") == std::string::npos &&
            e.name != "collider.kn5")
            return folder + "/" + e.name;
    return {};
}

// A car's moving part: the subtree of WHEEL_xx (spins, steers, rises with the suspension), DISC_xx (spins, steers) or
// SUSP_xx (steers, rises) at one corner (0 LF, 1 RF, 2 LR, 3 RR), about the node's place.
struct CarPart {
    gt3r::scene::Model model;
    std::vector<render::MeshSurface> surfaces;
    gr::Vec3 pivot;
    int corner = 0;
    bool spins = false, rises = false;
};

struct Loaded {
    std::string name;
    std::vector<CarPart> parts;
    gt3r::scene::Model model;
    std::vector<render::MeshSurface> surfaces;
    std::vector<ac::TrackPlace> places;
    std::array<float, 3> position{};
    std::vector<std::string> notes;
    std::string error;
    std::unique_ptr<sim::TrackCollision> collision; // its physical meshes (a track model's)
};

// A skin folder's pictures by lower-case file name.
std::map<std::string, gt3r::Bytes> skin_pictures(const std::string& car, std::string skin, std::string& chosen) {
    std::map<std::string, gt3r::Bytes> out;
    const std::string dir = car + "/skins";
    if (skin.empty()) {
        std::vector<std::string> names;
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir))
            if (e.dir) names.push_back(e.name);
        std::sort(names.begin(), names.end());
        if (!names.empty()) skin = names.front();
    }
    chosen = skin;
    if (skin.empty()) return out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir + "/" + skin)) {
        if (e.dir) continue;
        std::string low = e.name;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (auto bytes = gt3r::read_host_file(dir + "/" + skin + "/" + e.name)) out[low] = std::move(*bytes);
    }
    return out;
}

Loaded load_kn5(const std::string& path, std::array<float, 3> position, const std::map<std::string, gt3r::Bytes>* replace,
                const std::vector<sim::Surface>* surfaces, bool car_parts) {
    Loaded l;
    l.name = base_name(path);
    l.position = position;
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) {
        l.error = "cannot be read";
        return l;
    }
    try {
        const ac::Kn5 kn5 = ac::Kn5::parse(*bytes);
        l.places = ac::track_places(kn5);
        ac::Kn5ModelOptions opt;
        opt.max_picture = 4096;
        opt.replace = replace;
        std::vector<bool> body = ac::active_nodes(kn5);
        // A track's places (AC_START_n, AC_PIT_n, ...) carry marker meshes: left out with whatever is under them.
        std::vector<bool> marker(kn5.nodes.size(), false);
        for (size_t i = 0; i < kn5.nodes.size(); ++i) {
            marker[i] = kn5.nodes[i].name.rfind("AC_", 0) == 0 || (kn5.nodes[i].parent >= 0 && marker[size_t(kn5.nodes[i].parent)]);
            if (marker[i]) body[i] = false;
        }
        opt.take = &body;
        if (car_parts) {
            static const char* corners[4] = {"LF", "RF", "LR", "RR"};
            for (int c = 0; c < 4; ++c)
                for (const char* kind : {"WHEEL_", "DISC_", "SUSP_"}) {
                    const int root = kn5.find(std::string(kind) + corners[c]);
                    if (root < 0) continue;
                    std::vector<bool> take(kn5.nodes.size(), false), in(kn5.nodes.size(), false);
                    for (size_t i = size_t(root); i < kn5.nodes.size(); ++i) {
                        in[i] = int(i) == root || (kn5.nodes[i].parent >= 0 && in[size_t(kn5.nodes[i].parent)]);
                        take[i] = in[i] && body[i];
                        if (in[i]) body[i] = false;
                    }
                    ac::Kn5ModelOptions part_opt = opt;
                    part_opt.take = &take;
                    CarPart p;
                    p.model = ac::kn5_model(kn5, part_opt, l.notes, &p.surfaces);
                    const std::array<float, 16> w = kn5.world(root);
                    p.pivot = {w[12], w[13], w[14]};
                    p.corner = c;
                    p.spins = kind[0] != 'S', p.rises = kind[0] != 'D';
                    l.parts.push_back(std::move(p));
                }
            opt.take = &body;
        }
        l.model = ac::kn5_model(kn5, opt, l.notes, &l.surfaces);
        if (surfaces) {
            l.collision = std::make_unique<sim::TrackCollision>(*surfaces);
            std::vector<std::string> unnamed;
            l.collision->add_model(kn5, {position[0], position[1], position[2]}, unnamed);
            if (!unnamed.empty()) l.notes.push_back(std::to_string(unnamed.size()) + " meshes start with digits but name no surface, e.g. " + unnamed.front());
        }
    } catch (const std::exception& e) {
        l.error = e.what();
    }
    return l;
}

gr::Mat4 from_rows(const std::array<float, 16>& r) {
    // Row vectors (p x M) to our column vectors (M' p): the same numbers read column-major.
    return gr::Mat4::from(r);
}

} // namespace

int run_scene(const SceneOptions& opt) {
    // Load: every track model and the car on threads.
    std::vector<std::future<Loaded>> jobs;
    const Uint64 t0 = SDL_GetTicksNS();
    std::optional<ac::TrackLayout> layout;
    if (!opt.track.empty()) {
        layout = ac::track_layout(opt.track, opt.layout);
        if (!layout) {
            std::fprintf(stderr, "no track models in %s\n", opt.track.c_str());
            return 1;
        }
        std::printf("track %s%s%s: %zu models\n", base_name(opt.track).c_str(), layout->layout.empty() ? "" : " / ",
                    layout->layout.c_str(), layout->models.size());
    }
    // The surfaces: the game's own (system/data/surfaces.ini, three folders above a track's), then the track's.
    std::vector<sim::Surface> surfaces;
    if (layout) {
        for (const std::string& f : {opt.track + "/../../../system/data/surfaces.ini", layout->data_dir() + "/surfaces.ini"})
            if (const auto text = gt3r::read_host_file(f)) sim::read_surfaces(std::string(text->begin(), text->end()), surfaces);
        std::printf("%zu surfaces\n", surfaces.size());
        for (const ac::TrackLayout::Model& m : layout->models)
            jobs.push_back(std::async(std::launch::async, load_kn5, layout->root + "/" + m.file, m.position,
                                      static_cast<const std::map<std::string, gt3r::Bytes>*>(nullptr), &surfaces, false));
    }
    const std::string car_file = opt.car.empty() ? std::string() : car_model_file(opt.car);
    if (!opt.car.empty() && car_file.empty()) {
        std::fprintf(stderr, "no car model in %s\n", opt.car.c_str());
        return 1;
    }
    std::optional<std::future<Loaded>> car_job;
    std::string skin;
    const std::map<std::string, gt3r::Bytes> skin_files = car_file.empty() ? std::map<std::string, gt3r::Bytes>{} : skin_pictures(opt.car, opt.skin, skin);
    if (!car_file.empty()) {
        std::printf("car %s, skin %s\n", base_name(opt.car).c_str(), skin.empty() ? "(none)" : skin.c_str());
        car_job = std::async(std::launch::async, load_kn5, car_file, std::array<float, 3>{}, &skin_files,
                             static_cast<const std::vector<sim::Surface>*>(nullptr), true);
    }
    std::vector<Loaded> track;
    for (auto& j : jobs) track.push_back(j.get());
    std::optional<Loaded> car;
    if (car_job) car = car_job->get();
    size_t triangles = 0, textures = 0;
    for (const Loaded& l : track) {
        if (!l.error.empty()) std::fprintf(stderr, "%s: %s\n", l.name.c_str(), l.error.c_str());
        for (const std::string& n : l.notes) std::printf("note: %s: %s\n", l.name.c_str(), n.c_str());
        const gr::ModelStats st = gr::model_stats(l.model);
        triangles += st.triangles, textures += st.textures;
    }
    if (car) {
        if (!car->error.empty()) std::fprintf(stderr, "%s: %s\n", car->name.c_str(), car->error.c_str());
        for (const std::string& n : car->notes) std::printf("note: %s: %s\n", car->name.c_str(), n.c_str());
    }
    std::printf("loaded in %.1f s: track %zu triangles, %zu textures\n", double(SDL_GetTicksNS() - t0) / 1e9, triangles, textures);

    // What the car touches, and the car's physics.
    std::unique_ptr<sim::TrackCollision> ground;
    if (layout) {
        ground = std::make_unique<sim::TrackCollision>(surfaces);
        for (Loaded& l : track)
            if (l.collision) ground->merge(*l.collision), l.collision.reset();
        ground->build();
        std::printf("collision: %zu triangles\n", ground->triangles());
    }
    std::unique_ptr<sim::CarSim> drive;
    if (car && ground) {
        if (const auto files = sim::car_data_files(opt.car)) {
            sim::CarSpec spec = sim::read_car_spec(*files, base_name(opt.car));
            for (const std::string& n : spec.notes) std::printf("note: physics: %s\n", n.c_str());
            drive = std::make_unique<sim::CarSim>(std::move(spec), *ground);
        } else {
            std::printf("note: %s has no data.acd or data folder: the car stands still\n", opt.car.c_str());
        }
    }

    // The car's place: the named one, else the first grid spot or pit box, else the origin.
    gr::Mat4 car_at;
    {
        const ac::TrackPlace* found = nullptr;
        for (const Loaded& l : track)
            for (const ac::TrackPlace& p : l.places)
                if (!found && p.name == opt.place) found = &p;
        for (const char* fallback : {"AC_START_0", "AC_PIT_0", "AC_HOTLAP_START_0"})
            for (const Loaded& l : track)
                for (const ac::TrackPlace& p : l.places)
                    if (!found && p.name == fallback) found = &p;
        if (found && drive) {
            const auto p = found->position(), f = found->forward();
            const sim::V3 at{p[0], p[1], p[2]};
            const auto hit = ground->cast(at + sim::V3{0, 3, 0}, {0, -1, 0}, 10);
            drive->place(hit ? hit->point : at, {f[0], f[1], f[2]});
        }
        if (found) {
            car_at = from_rows(found->matrix);
            const auto pos = found->position(), fwd = found->forward();
            std::printf("car at %s: (%.1f, %.1f, %.1f) facing (%.2f, %.2f, %.2f)\n", found->name.c_str(), double(pos[0]), double(pos[1]),
                        double(pos[2]), double(fwd[0]), double(fwd[1]), double(fwd[2]));
        } else if (!track.empty()) {
            std::printf("no grid spot or pit box: the car at the origin\n");
        }
        // The model's lowest point on the place (the car's own ride height comes with its physics).
        if (car) car_at = car_at * gr::translate({0, -car->model.bounds_min[1], 0});
        if (drive) car_at = gr::Mat4::from(drive->model_matrix());
    }

    // Held inputs over the keys and pad.
    auto held = [&](sim::Controls c) {
        c.throttle = std::max(c.throttle, opt.throttle);
        if (opt.steer != 0) c.steer = opt.steer;
        return c;
    };
    auto status_line = [&] {
        const sim::CarState& s = drive->state();
        char line[160];
        std::snprintf(line, sizeof line, "%6.1f km/h  gear %s  %5.0f rpm  clutch %.2f", drive->forward_speed() * 3.6,
                      s.gear < 0 ? "R" : s.gear == 0 ? "N" : std::to_string(s.gear).c_str(), s.rpm(), s.clutch);
        return std::string(line);
    };
    if (opt.report > 0) {
        if (!drive) {
            std::fprintf(stderr, "--report needs a car with physics on a track\n");
            return 1;
        }
        const sim::Controls c = held({});
        for (int i = 0, n = int(opt.report / sim::CarSim::kStep); i <= n; ++i) {
            if (i % int(0.5 / sim::CarSim::kStep) == 0) {
                const sim::CarState& s = drive->state();
                std::printf("%5.1f s  %s  at (%.1f, %.2f, %.1f)  loads", s.time, status_line().c_str(), s.position.x, s.position.y, s.position.z);
                for (const sim::WheelState& w : s.wheels) std::printf(" %5.0f%s", w.load, w.contact ? "" : "*");
                std::printf("  surface %s\n", s.wheels[0].surface >= 0 ? ground->surface(s.wheels[0].surface).key.c_str() : "-");
            }
            drive->step(c);
        }
        return 0;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("open-ac", opt.width, opt.height, SDL_WINDOW_RESIZABLE);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    gr::GpuOptions go;
    go.msaa = opt.msaa;
    std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(window, go);
    if (!gpu || gpu->gles()) {
        std::fprintf(stderr, "no SDL_GPU device: %s\n", SDL_GetError());
        return 1;
    }
    int status = 0;
    {
        SDL_GPUDevice* device = gpu->device();
        const SDL_GPUSampleCount samples = gpu->sample_count();
        const SDL_GPUTextureFormat depth_format = gpu->depth_format();
        render::ShadowOptions shadows;
        if (!opt.shadows) shadows.size = 0;
        render::ForwardRenderer fr(*gpu, {gr::GpuContext::kColorFormat, depth_format, samples, false, 1}, shadows);
        std::vector<std::unique_ptr<gr::GpuModel>> models;
        std::vector<render::ForwardRenderer::Item> items;
        for (const Loaded& l : track) {
            models.push_back(std::make_unique<gr::GpuModel>(*gpu, l.model));
            items.push_back({models.back().get(), gr::translate({l.position[0], l.position[1], l.position[2]}), &l.surfaces});
        }
        size_t car_item = SIZE_MAX;
        if (car) {
            models.push_back(std::make_unique<gr::GpuModel>(*gpu, car->model));
            car_item = items.size();
            items.push_back({models.back().get(), car_at, &car->surfaces});
            for (const CarPart& p : car->parts) {
                models.push_back(std::make_unique<gr::GpuModel>(*gpu, p.model));
                items.push_back({models.back().get(), car_at, &p.surfaces});
            }
        }
        SDL_Gamepad* pad = nullptr;
        double sim_time = 0, steer_now = 0;
        bool reverse = false;
        gr::Vec3 chase_eye{}, chase_look{};
        bool chase_set = false;
        if (!fr.valid()) {
            std::fprintf(stderr, "the renderer cannot start: %s\n", SDL_GetError());
            return 1;
        }
        SDL_Renderer* r = gpu->renderer2d();
        SDL_Texture* frame_tex = nullptr;
        SDL_GPUTexture *color_ms = nullptr, *depth = nullptr;
        int tw = 0, th = 0;
        auto release_targets = [&] {
            if (frame_tex) SDL_DestroyTexture(frame_tex);
            if (color_ms) SDL_ReleaseGPUTexture(device, color_ms);
            if (depth) SDL_ReleaseGPUTexture(device, depth);
            frame_tex = nullptr, color_ms = depth = nullptr;
        };

        // Cameras.
        const gr::Vec3 car_pos = car_at.transform_point({0, 0, 0});
        const gr::Vec3 car_fwd = gr::normalize(car_at.transform_point({0, 0, 1}) - car_pos);
        bool chase = car.has_value() && !opt.camera;
        gr::Vec3 cam = opt.camera ? gr::Vec3{(*opt.camera)[0], (*opt.camera)[1], (*opt.camera)[2]} : car_pos - car_fwd * 7.0f + gr::Vec3{0, 2.5f, 0};
        gr::Vec3 target = opt.look_at ? gr::Vec3{(*opt.look_at)[0], (*opt.look_at)[1], (*opt.look_at)[2]} : car_pos + gr::Vec3{0, 0.8f, 0};
        const gr::Vec3 d0 = gr::normalize(target - cam);
        float yaw = std::atan2(d0.x, d0.z), pitch = std::asin(std::clamp(d0.y, -1.0f, 1.0f));
        bool looking = false;
        Uint64 last = SDL_GetTicksNS();
        double fps_time = 0;
        int fps_frames = 0;
        render::Lighting light;
        light.sun_strength = 2.2f;
        light.ambient = {0.55f, 0.62f, 0.72f};
        if (const auto sun = layout ? ac::track_sun(*layout) : std::nullopt) light.sun = {(*sun)[0], (*sun)[1], (*sun)[2]};

        for (int frame = 0;; ++frame) {
            bool quit = false;
            for (SDL_Event e; SDL_PollEvent(&e);) {
                if (e.type == SDL_EVENT_QUIT) quit = true;
                else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) quit = true;
                else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_C) chase = !chase && car.has_value();
                else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_R && !e.key.repeat) reverse = !reverse;
                else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) reverse = !reverse;
                else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
                else if (drive && ((e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_BACKSPACE) ||
                                   (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH))) {
                    const gr::Vec3 p = car_pos, f = car_fwd;
                    const auto hit = ground->cast({p.x, p.y + 3, p.z}, {0, -1, 0}, 10);
                    drive->place(hit ? hit->point : sim::V3{p.x, p.y, p.z}, {f.x, f.y, f.z});
                    reverse = false;
                }
                else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) looking = true;
                else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) looking = false;
                else if (e.type == SDL_EVENT_MOUSE_MOTION && looking) {
                    yaw -= e.motion.xrel * 0.004f;
                    pitch = std::clamp(pitch - e.motion.yrel * 0.004f, -1.5f, 1.5f);
                }
            }
            if (quit) break;
            const Uint64 now = SDL_GetTicksNS();
            const float dt = float(double(now - last) * 1e-9);
            last = now;
            fps_time += dt, ++fps_frames;
            if (fps_time > 2.0) {
                std::printf("%.1f fps\n", fps_frames / fps_time);
                fps_time = 0, fps_frames = 0;
            }
            const gr::Vec3 fwd{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
            if (!chase) {
                const bool* keys = SDL_GetKeyboardState(nullptr);
                const float speed = (keys[SDL_SCANCODE_LSHIFT] ? 60.0f : 12.0f) * dt;
                const gr::Vec3 right = gr::normalize(gr::cross(fwd, {0, 1, 0}));
                if (keys[SDL_SCANCODE_W]) cam = cam + fwd * speed;
                if (keys[SDL_SCANCODE_S]) cam = cam - fwd * speed;
                if (keys[SDL_SCANCODE_D]) cam = cam + right * speed;
                if (keys[SDL_SCANCODE_A]) cam = cam - right * speed;
                if (keys[SDL_SCANCODE_E]) cam.y += speed;
                if (keys[SDL_SCANCODE_Q]) cam.y -= speed;
            }
            // The car: the inputs, then the simulation's fixed steps over this frame's time (a fixed frame for shots).
            gr::Vec3 body_pos = car_pos, body_fwd = car_fwd;
            if (drive) {
                const bool* keys = SDL_GetKeyboardState(nullptr);
                sim::Controls c;
                const bool k = chase; // the arrows drive while the camera follows the car
                c.throttle = k && keys[SDL_SCANCODE_UP] ? 1 : 0;
                c.brake = k && keys[SDL_SCANCODE_DOWN] ? 1 : 0;
                c.handbrake = k && keys[SDL_SCANCODE_SPACE] ? 1 : 0;
                const double steer_to = k ? (keys[SDL_SCANCODE_RIGHT] ? 1 : 0) - (keys[SDL_SCANCODE_LEFT] ? 1 : 0) : 0;
                const double rate = (steer_to == 0 || steer_to * steer_now < 0 ? 5.0 : 2.5) * double(dt);
                steer_now = steer_now + std::clamp(steer_to - steer_now, -rate, rate);
                c.steer = steer_now;
                if (pad) {
                    const auto axis = [&](SDL_GamepadAxis a) { return double(SDL_GetGamepadAxis(pad, a)) / 32767.0; };
                    c.throttle = std::max(c.throttle, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
                    c.brake = std::max(c.brake, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
                    const double x = axis(SDL_GAMEPAD_AXIS_LEFTX);
                    if (std::fabs(x) > 0.08) c.steer = std::clamp(x, -1.0, 1.0);
                    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) c.handbrake = 1;
                }
                c.reverse = reverse;
                c = held(c);
                sim_time += opt.shot.empty() ? std::min(double(dt), 0.1) : 1.0 / 60;
                while (sim_time >= sim::CarSim::kStep) {
                    drive->step(c);
                    sim_time -= sim::CarSim::kStep;
                }
                const gr::Mat4 body = gr::Mat4::from(drive->model_matrix());
                items[car_item].placement = body;
                const sim::CarState& s = drive->state();
                for (size_t i = 0; i < car->parts.size(); ++i) {
                    const CarPart& p = car->parts[i];
                    const sim::WheelState& w = s.wheels[size_t(p.corner)];
                    const gr::Vec3 at = p.pivot + gr::Vec3{0, p.rises ? float(w.travel) : 0.0f, 0};
                    items[car_item + 1 + i].placement = body * gr::translate(at) * gr::rotate_y(float(w.steer)) *
                                                        gr::rotate_x(p.spins ? float(w.turn) : 0.0f) * gr::translate(-p.pivot);
                }
                body_pos = {float(s.position.x), float(s.position.y), float(s.position.z)};
                const sim::V3 f = s.rotation.matrix().column(2);
                body_fwd = gr::normalize(gr::Vec3{float(f.x), 0, float(f.z)});
                if (frame % 30 == 0) SDL_SetWindowTitle(window, ("open-ac  " + status_line()).c_str());
            }
            // The chase camera: behind and above the car, eased toward its place.
            {
                const gr::Vec3 want_eye = body_pos - body_fwd * 6.0f + gr::Vec3{0, 2.0f, 0};
                const gr::Vec3 want_look = body_pos + gr::Vec3{0, 0.6f, 0};
                const float ease = chase_set ? std::min(1.0f, dt * 6.0f) : 1.0f;
                chase_eye = chase_eye + (want_eye - chase_eye) * ease;
                chase_look = chase_look + (want_look - chase_look) * ease;
                chase_set = true;
            }
            const gr::Vec3 eye = chase ? chase_eye : cam;
            const gr::Vec3 look = chase ? chase_look : cam + fwd;

            int w = 0, h = 0;
            SDL_GetCurrentRenderOutputSize(r, &w, &h);
            if (w <= 0 || h <= 0) continue;
            if (w != tw || h != th) {
                release_targets();
                frame_tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
                if (frame_tex) SDL_SetTextureBlendMode(frame_tex, SDL_BLENDMODE_NONE);
                SDL_GPUTextureCreateInfo ci{};
                ci.type = SDL_GPU_TEXTURETYPE_2D;
                ci.width = Uint32(w), ci.height = Uint32(h), ci.layer_count_or_depth = 1, ci.num_levels = 1;
                ci.sample_count = samples;
                if (samples != SDL_GPU_SAMPLECOUNT_1) {
                    ci.format = gr::GpuContext::kColorFormat;
                    ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
                    color_ms = SDL_CreateGPUTexture(device, &ci);
                }
                ci.format = depth_format;
                ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
                depth = SDL_CreateGPUTexture(device, &ci);
                tw = w, th = h;
            }
            SDL_GPUTexture* resolve = static_cast<SDL_GPUTexture*>(
                SDL_GetPointerProperty(SDL_GetTextureProperties(frame_tex), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
            if (!resolve || !depth) {
                std::fprintf(stderr, "no frame targets: %s\n", SDL_GetError());
                status = 1;
                break;
            }
            render::Views views;
            views.view_proj[0] = gr::perspective(0.95f, float(w) / float(h), 0.1f, 20000.0f) * gr::look_at(eye, look, {0, 1, 0});
            views.eye[0] = eye;
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            render::ForwardRenderer::Stats stats;
            fr.draw_shadows(cmd, items, views, light, &stats);
            SDL_GPUColorTargetInfo ct{};
            ct.texture = color_ms ? color_ms : resolve;
            ct.load_op = SDL_GPU_LOADOP_CLEAR;
            ct.clear_color = {0.62f, 0.74f, 0.88f, 1.0f};
            ct.store_op = color_ms ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
            ct.resolve_texture = color_ms ? resolve : nullptr;
            SDL_GPUDepthStencilTargetInfo depth_target{};
            depth_target.texture = depth;
            depth_target.clear_depth = 0; // reversed depth
            depth_target.load_op = SDL_GPU_LOADOP_CLEAR;
            depth_target.store_op = SDL_GPU_STOREOP_DONT_CARE;
            depth_target.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
            depth_target.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
            SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &depth_target);
            if (pass) {
                fr.draw(cmd, pass, items, views, light, &stats);
                SDL_EndGPURenderPass(pass);
            }
            SDL_SubmitGPUCommandBuffer(cmd);
            if (frame == 0)
                std::printf("frame: %d meshes, %d draws, %d culled; shadows %d draws, %d culled\n", stats.meshes, stats.draws, stats.culled,
                            stats.shadow_draws, stats.shadow_culled);

            SDL_SetRenderTarget(r, nullptr);
            SDL_RenderTexture(r, frame_tex, nullptr, nullptr);
            if (!opt.shot.empty() && frame >= opt.shot_frame) {
                SDL_Surface* s = SDL_RenderReadPixels(r, nullptr);
                SDL_Surface* rgba = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888) : nullptr;
                bool ok = false;
                if (rgba) {
                    std::vector<gt3r::u32> px(size_t(rgba->w) * size_t(rgba->h));
                    for (int y = 0; y < rgba->h; ++y)
                        SDL_memcpy(px.data() + size_t(y) * size_t(rgba->w), static_cast<const Uint8*>(rgba->pixels) + size_t(y) * size_t(rgba->pitch),
                                   size_t(rgba->w) * 4);
                    ok = gt3r::write_host_file(opt.shot, gt3r::encode_png(gt3r::u32(rgba->w), gt3r::u32(rgba->h), px));
                }
                if (s) SDL_DestroySurface(s);
                if (rgba) SDL_DestroySurface(rgba);
                std::printf(ok ? "written %s\n" : "cannot write %s\n", opt.shot.c_str());
                status = ok ? 0 : 1;
                SDL_RenderPresent(r);
                break;
            }
            SDL_RenderPresent(r);
            gpu->frame_presented();
        }
        SDL_WaitForGPUIdle(device);
        if (pad) SDL_CloseGamepad(pad);
        if (drive) std::printf("%s\n", status_line().c_str());
        release_targets();
    }
    gpu.reset();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}

} // namespace openac::app
