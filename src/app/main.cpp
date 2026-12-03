// open-ac: for now a viewer of Assetto Corsa models.
//
//   open-ac <model.kn5 | car folder>                     the model, turning; drag to orbit, wheel to zoom
//   open-ac <car folder> --unpack <out folder>           the car's data.acd unpacked into a folder
//   options: --shot <out.png> --shot-frame <n>           the picture of frame n written, then quit
//   open-ac --track <track folder> [--layout <name>] [--car <car folder>] [--place AC_PIT_3]
//            [--cam x,y,z --look x,y,z]                  a track and a car (scene_view.h)
//            [--throttle 0..1 --steer -1..1]             inputs held (for checks)
//            [--report <seconds>]                        drive that long without a window, printing the car's state
//   open-ac <model.kn5 | car folder> --xr                in a VR headset (GT3R_XR builds; headset.h): --views 1|2,
//            --msaa n, --frames n, --copies n, --gpu-time; --shot writes both eyes
//   --no-shadows                                         the sun casts no shadows (track scene and headset)

#include "openac/formats/ac/acd.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_model.h"

#include "headset.h"
#include "scene_view.h"

#include "base/app_identity.h"
#include "base/file.h"
#include "formats/png_writer.h"
#include "render/camera.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "render/view3d.h"

#include "openac_version.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <array>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace ac = openac::ac;
namespace render = gt3r::render;

std::string file_name(const std::string& path) {
    std::string p = path;
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

bool ends_with(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    return s.size() >= n && SDL_strcasecmp(s.c_str() + s.size() - n, suffix) == 0;
}

// A car folder's model: <folder>/<folder name>.kn5, else its first .kn5.
std::string model_in(const std::string& folder) {
    const std::string own = folder + "/" + file_name(folder) + ".kn5";
    if (gt3r::host_path_exists(own)) return own;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
        if (!e.dir && ends_with(e.name, ".kn5")) return folder + "/" + e.name;
    return {};
}

int unpack(const std::string& folder, const std::string& out) {
    const auto pack = gt3r::read_host_file(folder + "/data.acd");
    if (!pack) {
        std::fprintf(stderr, "%s/data.acd cannot be read\n", folder.c_str());
        return 1;
    }
    const auto files = ac::read_acd(*pack, ac::acd_key(file_name(folder)));
    gt3r::host_make_dir(out);
    for (const auto& [name, text] : files) {
        const std::string path = out + "/" + name;
        if (!gt3r::write_host_file(path, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size()))) {
            std::fprintf(stderr, "%s cannot be written\n", path.c_str());
            return 1;
        }
    }
    std::printf("%zu files into %s\n", files.size(), out.c_str());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    gt3r::set_app_identity({"open-ac", OPENAC_VERSION, "open-ac"});
    std::string path, shot, unpack_to;
    int shot_frame = 60;
    bool xr = false;
    openac::app::HeadsetOptions headset;
    openac::app::SceneOptions scene;
    auto vec3 = [](const char* s) {
        std::array<float, 3> v{};
        std::sscanf(s, "%f,%f,%f", &v[0], &v[1], &v[2]);
        return v;
    };
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--xr") xr = true;
        else if (a == "--track" && i + 1 < argc) scene.track = argv[++i];
        else if (a == "--layout" && i + 1 < argc) scene.layout = argv[++i];
        else if (a == "--car" && i + 1 < argc) scene.car = argv[++i];
        else if (a == "--skin" && i + 1 < argc) scene.skin = argv[++i];
        else if (a == "--throttle" && i + 1 < argc) scene.throttle = std::atof(argv[++i]);
        else if (a == "--steer" && i + 1 < argc) scene.steer = std::atof(argv[++i]);
        else if (a == "--report" && i + 1 < argc) scene.report = std::atof(argv[++i]);
        else if (a == "--place" && i + 1 < argc) scene.place = argv[++i];
        else if (a == "--cam" && i + 1 < argc) scene.camera = vec3(argv[++i]);
        else if (a == "--look" && i + 1 < argc) scene.look_at = vec3(argv[++i]);
        else if (a == "--views" && i + 1 < argc) headset.views = std::atoi(argv[++i]);
        else if (a == "--msaa" && i + 1 < argc) headset.msaa = std::atoi(argv[++i]);
        else if (a == "--frames" && i + 1 < argc) headset.frames = std::atoi(argv[++i]);
        else if (a == "--copies" && i + 1 < argc) headset.copies = std::atoi(argv[++i]);
        else if (a == "--gpu-time") headset.gpu_time = true;
        else if (a == "--no-shadows") scene.shadows = headset.shadows = false;
        else if (a == "--shot" && i + 1 < argc) shot = argv[++i];
        else if (a == "--shot-frame" && i + 1 < argc) shot_frame = std::atoi(argv[++i]);
        else if (a == "--unpack" && i + 1 < argc) unpack_to = argv[++i];
        else if (path.empty()) path = a;
    }
    if (!scene.track.empty()) {
        scene.shot = shot;
        scene.shot_frame = shot_frame;
        if (!scene.car.empty() || !path.empty()) scene.car = scene.car.empty() ? path : scene.car;
        return openac::app::run_scene(scene);
    }
    if (path.empty()) {
        std::fprintf(stderr, "usage: open-ac <model.kn5 | car folder> [--unpack <out>] [--shot <png> --shot-frame <n>]\n");
        return 2;
    }
    if (!unpack_to.empty()) return unpack(path, unpack_to);

    const std::string kn5_path = gt3r::host_is_directory(path) ? model_in(path) : path;
    const auto bytes = kn5_path.empty() ? std::nullopt : gt3r::read_host_file(kn5_path);
    if (!bytes) {
        std::fprintf(stderr, "no model at %s\n", path.c_str());
        return 1;
    }
    std::vector<std::string> notes;
    gt3r::scene::Model model;
    try {
        model = ac::kn5_model(ac::Kn5::parse(*bytes), {}, notes);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", kn5_path.c_str(), e.what());
        return 1;
    }
    for (const std::string& n : notes) std::printf("note: %s\n", n.c_str());
    const render::ModelStats st = render::model_stats(model);
    std::printf("%s: %zu meshes, %zu triangles, %zu textures\n", file_name(kn5_path).c_str(), st.meshes, st.triangles, st.textures);
    if (xr) {
        headset.shot = shot;
        headset.shot_frame = shot_frame;
        return openac::app::run_headset(model, headset);
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("open-ac", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    std::unique_ptr<render::GpuContext> gpu = render::GpuContext::create(window, render::GpuOptions{});
    if (!gpu) {
        std::fprintf(stderr, "no GPU device: %s\n", SDL_GetError());
        return 1;
    }
    int status = 0;
    {
        render::View3D view(*gpu);
        render::GpuModel gpu_model(*gpu, model);
        render::OrbitCamera camera;
        camera.frame(model.bounds_min, model.bounds_max);
        render::DrawOptions options;
        render::DrawItem item;
        item.model = &gpu_model;
        const std::vector<render::DrawItem> items{item};
        SDL_Renderer* r = gpu->renderer2d();
        Uint64 last = SDL_GetTicksNS();
        for (int frame = 0;; ++frame) {
            bool quit = false;
            for (SDL_Event e; SDL_PollEvent(&e);) {
                if (e.type == SDL_EVENT_QUIT) quit = true;
                else camera.handle_event(e);
            }
            if (quit) break;
            const Uint64 now = SDL_GetTicksNS();
            camera.update(gt3r::PadState{}, double(now - last) * 1e-9);
            last = now;
            int w = 0, h = 0;
            SDL_GetCurrentRenderOutputSize(r, &w, &h);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
            SDL_RenderClear(r);
            view.draw(r, SDL_FRect{0, 0, float(w), float(h)}, camera, items, options);
            SDL_RenderPresent(r);
            gpu->frame_presented();
            if (!shot.empty() && frame >= shot_frame) {
                std::vector<gt3r::u32> rgba;
                int pw = 0, ph = 0;
                if (!view.read_picture(rgba, pw, ph) ||
                    !gt3r::write_host_file(shot, gt3r::encode_png(gt3r::u32(pw), gt3r::u32(ph), rgba))) {
                    std::fprintf(stderr, "the picture cannot be written to %s\n", shot.c_str());
                    status = 1;
                }
                break;
            }
        }
    }
    gpu.reset();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
