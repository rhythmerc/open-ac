// open-ac: for now a viewer of Assetto Corsa models.
//
//   open-ac <model.kn5 | car folder>                     the model, turning; drag to orbit, wheel to zoom
//   open-ac <car folder> --unpack <out folder>           the car's data.acd unpacked into a folder
//   open-ac <model.kn5 | car folder> --nodes             the model's node tree, printed
//   open-ac --bank <file.bank> [--bank-values rpms=6000,throttle=1]
//                                                        an FMOD bank's samples and events (and what they play then)
//   open-ac --sound-from <telemetry.csv> <car folder> <out.wav> [--from-wall <s>] [--seconds <s>]
//            [--levels engine=0,tyres=0,...] [--hold-parameters air_pressure=1,...] [--sound-trace <csv>]
//                                                        the car's sounds over a recorded drive (sound_from.h)
//   open-ac --sound-sweep <car folder> <out.wav> [--sweep-rpm <top> | --sound-hold <rpm>,<throttle>]
//                                                        the car's sounds over a scripted run (or held at an rpm and
//                                                        throttle), from the seat and beside
//   options: --shot <out.png> --shot-frame <n>           the picture of frame n written, then quit
//            --shot-motion <out.png>                     (a track) and its space warp motion vectors (scene_view.h)
//   --warp-edges                                         space warp's motion steady at near things' edges (headset;
//                                                        --shot-motion)
//   --warp-margin <1..8>                                 how far past their outline, motion texels, at most (1)
//   --warp-reach <0..2>                                  texels past it for each texel a frame they and what is
//                                                        beside them move apart (0.4)
//   open-ac --track <track folder> [--layout <name>] [--car <car folder>] [--place AC_PIT_3 | <metres>]
//            [--glide <km/h>]                           (--place: a place the track names, or metres along its AI line;
//                                                  --glide: carried along that line at this speed;
//            [--follow <km/h>]                           --follow: driven along it by itself, at up to this speed)
//            [--cam x,y,z --look x,y,z]                  a track and a car (scene_view.h)
//            [--throttle 0..1 --steer -1..1]             inputs held (for checks)
//            [--report <seconds>] [--frame-rate <hz>]    drive that long without a window, printing the car's state
//                                                        (in frames of 1/hz s, as a screen or headset would)
//            [--sound-out <wav>]                         and with it, the car's sounds heard from the driver's eyes
//            [--sound-trace <csv>] [--levels engine=0,...]  and each event's gain each frame; the game's levels
//            [--feel-trace <csv>]                        and each wheel each step: its surface, travel and slips
//            [--cockpit]                                 start in the car (C: chase, in the car, free)
//            [--no-hud] [--hud-check]                    no HUD; the HUD check's package in place of the essentials
//                                                        (and in a headset: there the check alone draws the HUD;
//                                                        --no-debug-hud leaves out its debug numbers, apart from it)
//            [--weather 3_clear]                         the light and sky of content/weather/<name>
//            [--time 10:00 | --sun-angle -48]            the time of day (8:00 to 18:00), or race.ini's SUN_ANGLE
//            [--lighting display | linear]               lit as AC draws (display space), or in linear light
//   open-ac <model.kn5 | car folder> --xr                in a VR headset (GT3R_XR builds; headset.h): --views 1|2,
//            --msaa n, --frames n, --copies n, --gpu-time; --shot writes both eyes
//   open-ac --track <track folder> --car <car folder> --xr   the drive in a VR headset, from the driver's seat;
//            --no-hud, --no-debug-hud (the drive's numbers), --max-picture n (pictures halved until they fit), --refresh 72|80|90|120, --eye-scale 0.7..1.3,
//            --foveation 0..3, --space-warp (half the refresh, the headset making the frames between),
//            --wheel-degrees 90..900 (the motion wheel's turn lock to lock, default 360),
//            --no-lock-cue, --lock-strength 0..1 (the wheel's lock felt through the
//            controllers: on, 1), --no-steer-push, --steer-push 0..1 (the steering's force felt through them:
//            on, 0.35), --steer-push-hz 55..200 (its frequency, 80), --other-hand 0..1 (their share on the hand
//            away from the turn, 0.5), --no-tire-cues, --lockup-cue, --spin-cue, --slide-cue 0..1 (the tires at
//            their limits felt through them: on, 0.5 each), --no-road-feel, --bump-cue, --surface-cue 0..1 (the road
//            felt through them: on, 0.5 each), --no-impacts, --hit-cue, --scrape-cue 0..1 (the body's hits and
//            scrapes felt through them: on, 0.5 each),
//            the headset's options
//   --no-shadows                                         the sun casts no shadows (track scene and headset)
//   --reflection-size n                                  the reflection map's side (default 128; 0: the sky alone)
//   --mirror-size n                                      the mirrors' picture's width (default 512; 0: no mirrors)
//   --no-mirrors                                         the car's mirrors show no picture (headset; the panel's setting)
//   --mirror-perspective                                 each mirror its own reflection of the eyes' view, the car in it
//   --mirror-stereo                                      the mirrors' pictures drawn for each eye (headset)
//   --taa                                                temporal antialiasing, an experiment (render/temporal.h; track
//                                                        scene and headset; the panel's setting)
//   --taa-blend 0.01..1, --taa-clamp 0..10, --taa-soft   its new frame's share (0.3), how far the last frames' colors may
//                                                        be from the new one's (1.25 standard deviations), the last
//                                                        frames read bilinearly (cheaper, blurs)
//   --taa-spread 0..1, --taa-bias -2..1                  its jitter's reach, of a pixel (0.5; without MSAA 1); added to
//                                                        the mip levels of the world's pictures while it is on (0)
//   --taa-car, --no-mirror-taa                           the car too; not the mirrors' pictures
//   --render-scale 0.25..1.5                             what is drawn over the window's size or the headset's eyes', a side (1):
//                                                        below 1 --taa enlarges it again, the jitter then over all of a pixel
//                                                        and the world's pictures read sharper; above 1 it is supersampled
//   --sharpening 0|1                                     the headset's compositor sharpens the eyes, where it can (1)
//   --shot-count 4                                       the track scene's pictures of so many frames from --shot-frame on
//   --mirror-msaa 1|4                                    the mirrors' pictures' samples (1)
//   --msaa 1|2|4|8, --size 1600x900                      the track scene's samples (4) and window
//   --mute                                               no sound (track scene and headset)
//   --anisotropy 1|2|4|8|16                              anisotropic texture filtering (default 4)

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/acd.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/track.h"
#include "openac/formats/fmod/bank.h"
#include "openac/formats/fmod/events.h"
#include "openac/sim/car_spec.h"
#include "openac/sound/car_sound.h"

#include "drive.h"
#include "headset.h"
#include "headset_menu.h"
#include "scene_view.h"
#include "sound_from.h"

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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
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

#if defined(SDL_PLATFORM_ANDROID)
// The Quest app (android/README.md) has no command line: its arguments are args.txt's lines in the app's storage
// (/sdcard/Android/data/org.openac.app/files; a path there may be written from that folder), else the drive in the headset of the first car on the first track (by
// name) under assettocorsa/ there. `--env NAME=VALUE` there sets an environment variable. What it prints goes to
// open-ac.log there (the run before's to open-ac.prev.log).
std::vector<std::string> android_arguments() {
    const char* ext = SDL_GetAndroidExternalStoragePath();
    const std::string dir = ext ? ext : ".";
    std::rename((dir + "/open-ac.log").c_str(), (dir + "/open-ac.prev.log").c_str()); // the last run's kept
    std::freopen((dir + "/open-ac.log").c_str(), "w", stdout);
    std::freopen((dir + "/open-ac.log").c_str(), "a", stderr);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::vector<std::string> args{"open-ac"};
    if (const auto text = gt3r::read_host_file(dir + "/args.txt")) {
        std::string line;
        for (const gt3r::u8 c : *text) {
            if (c == '\n' || c == '\r') {
                if (!line.empty()) args.push_back(line);
                line.clear();
            } else {
                line += char(c);
            }
        }
        if (!line.empty()) args.push_back(line);
        // `--env NAME=VALUE`: an environment variable, set before anything reads it (the engine's diagnostics).
        for (size_t i = 1; i + 1 < args.size();) {
            const size_t eq = args[i + 1].find('=');
            if (args[i] != "--env" || eq == std::string::npos) {
                ++i;
                continue;
            }
            const std::string name = args[i + 1].substr(0, eq), value = args[i + 1].substr(eq + 1);
            SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name.c_str(), value.c_str(), true); // (what SDL_getenv reads)
            setenv(name.c_str(), value.c_str(), 1);
            args.erase(args.begin() + long(i), args.begin() + long(i) + 2);
        }
        // A path that is not absolute is in the app's storage.
        for (std::string& a : args)
            if (!a.empty() && a[0] != '-' && a[0] != '/' && gt3r::host_path_exists(dir + "/" + a)) a = dir + "/" + a;
        std::printf("arguments from %s/args.txt\n", dir.c_str());
        return args;
    }
    auto first = [](const std::string& folder) {
        std::vector<std::string> names;
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
            if (e.dir) names.push_back(e.name);
        std::sort(names.begin(), names.end());
        return names.empty() ? std::string() : folder + "/" + names.front();
    };
    const std::string root = dir + "/assettocorsa/content";
    const std::string car = first(root + "/cars"), track = first(root + "/tracks");
    if (car.empty() || track.empty()) {
        std::fprintf(stderr, "no car or no track under %s (android/README.md)\n", root.c_str());
        return {};
    }
    return {"open-ac", "--xr", "--track", track, "--car", car, "--max-picture", "2048"};
}

// The drive and settings the headset's settings panel left, into args.txt for the next start: its lines but those that
// choose them (each with its value), then the chosen ones.
static void remember_drive(const openac::app::DriveOptions& d, const openac::app::HeadsetOptions& h) {
    const char* ext = SDL_GetAndroidExternalStoragePath();
    const std::string file = std::string(ext ? ext : ".") + "/args.txt";
    std::vector<std::string> lines;
    if (const auto text = gt3r::read_host_file(file)) {
        std::string line;
        for (const gt3r::u8 c : *text) {
            if (c == '\n' || c == '\r') {
                if (!line.empty()) lines.push_back(line);
                line.clear();
            } else {
                line += char(c);
            }
        }
        if (!line.empty()) lines.push_back(line);
    } else {
        lines = {"--xr", "--max-picture", "2048"};
    }
    static const char* const valued[] = {"--track",   "--layout", "--car",     "--skin",   "--weather",       "--time",
                                         "--sun-angle", "--lighting", "--refresh", "--eye-scale", "--wheel-degrees",
                                         "--warp-margin", "--warp-reach", "--taa-blend", "--taa-clamp", "--taa-bias", "--render-scale", "--sharpening", "--msaa", "--mirror-msaa", "--lock-strength", "--lock-warning",
                                         "--steer-push", "--steer-push-hz", "--other-hand", "--lockup-cue",
                                         "--spin-cue", "--slide-cue", "--bump-cue", "--surface-cue", "--hit-cue",
                                         "--scrape-cue"};
    static const char* const flags[] = {"--space-warp", "--no-hud", "--no-debug-hud", "--no-mirrors", "--mirror-perspective", "--mirror-stereo",
                                        "--warp-edges", "--taa", "--taa-soft", "--taa-car", "--no-mirror-taa", "--no-lock-cue", "--no-steer-push", "--no-tire-cues",
                                        "--no-road-feel", "--no-impacts"};
    std::vector<std::string> out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (std::find(std::begin(valued), std::end(valued), lines[i]) != std::end(valued)) {
            ++i; // and its value
            continue;
        }
        if (std::find(std::begin(flags), std::end(flags), lines[i]) != std::end(flags)) continue;
        out.push_back(lines[i]);
    }
    auto add = [&](const char* key, const std::string& value) {
        if (!value.empty()) out.push_back(key), out.push_back(value);
    };
    add("--track", d.track), add("--layout", d.layout), add("--car", d.car), add("--skin", d.skin), add("--weather", d.weather);
    char angle[32];
    std::snprintf(angle, sizeof angle, "%g", double(d.sun_angle));
    add("--sun-angle", angle);
    if (d.linear_lighting) add("--lighting", "linear");
    add("--refresh", std::to_string(h.refresh_hz));
    char scale[32];
    std::snprintf(scale, sizeof scale, "%g", double(h.eye_scale));
    add("--eye-scale", scale);
    add("--wheel-degrees", std::to_string(h.wheel_degrees));
    if (h.space_warp) out.push_back("--space-warp");
    if (!h.hud) out.push_back("--no-hud");
    if (!h.debug_hud) out.push_back("--no-debug-hud");
    if (!h.mirrors) out.push_back("--no-mirrors");
    if (h.mirror_perspective) out.push_back("--mirror-perspective");
    if (h.mirror_stereo) out.push_back("--mirror-stereo");
    if (h.space_warp_edges) out.push_back("--warp-edges");
    add("--warp-margin", std::to_string(h.space_warp_margin));
    char reach[32];
    std::snprintf(reach, sizeof reach, "%g", double(h.space_warp_reach));
    add("--warp-reach", reach);
    if (h.taa) out.push_back("--taa");
    if (!h.taa_sharp) out.push_back("--taa-soft");
    std::snprintf(reach, sizeof reach, "%g", double(h.taa_blend));
    add("--taa-blend", reach);
    std::snprintf(reach, sizeof reach, "%g", double(h.taa_clamp));
    add("--taa-clamp", reach);
    std::snprintf(reach, sizeof reach, "%g", double(h.taa_bias));
    add("--taa-bias", reach);
    std::snprintf(reach, sizeof reach, "%g", double(h.render_scale));
    add("--render-scale", reach);
    add("--sharpening", h.sharpen ? "1" : "0");
    if (h.taa_car) out.push_back("--taa-car");
    if (!h.taa_mirrors) out.push_back("--no-mirror-taa");
    add("--msaa", std::to_string(h.msaa));
    add("--mirror-msaa", std::to_string(h.mirror_msaa));
    if (!h.lock_cue) out.push_back("--no-lock-cue");
    char lock[32];
    std::snprintf(lock, sizeof lock, "%g", double(h.lock_strength));
    add("--lock-strength", lock);
    if (!h.steer_push) out.push_back("--no-steer-push");
    std::snprintf(lock, sizeof lock, "%g", double(h.steer_push_strength));
    add("--steer-push", lock);
    std::snprintf(lock, sizeof lock, "%g", double(h.steer_push_hz));
    add("--steer-push-hz", lock);
    std::snprintf(lock, sizeof lock, "%g", double(h.other_hand));
    add("--other-hand", lock);
    if (!h.tire_cues) out.push_back("--no-tire-cues");
    std::snprintf(lock, sizeof lock, "%g", double(h.lockup_cue));
    add("--lockup-cue", lock);
    std::snprintf(lock, sizeof lock, "%g", double(h.spin_cue));
    add("--spin-cue", lock);
    std::snprintf(lock, sizeof lock, "%g", double(h.slide_cue));
    add("--slide-cue", lock);
    if (!h.road_feel) out.push_back("--no-road-feel");
    std::snprintf(lock, sizeof lock, "%g", double(h.bump_cue));
    add("--bump-cue", lock);
    std::snprintf(lock, sizeof lock, "%g", double(h.surface_cue));
    add("--surface-cue", lock);
    if (!h.impacts) out.push_back("--no-impacts");
    std::snprintf(lock, sizeof lock, "%g", double(h.hit_cue));
    add("--hit-cue", lock);
    std::snprintf(lock, sizeof lock, "%g", double(h.scrape_cue));
    add("--scrape-cue", lock);
    std::string text;
    for (const std::string& l : out) text += l + "\n";
    // A new file put in its place: args.txt pushed over adb is the shell's, not to be written by the app, but the
    // folder is.
    const std::string fresh = file + ".new";
    if (!gt3r::write_host_file(fresh, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size())) ||
        std::rename(fresh.c_str(), file.c_str()) != 0)
        std::fprintf(stderr, "%s cannot be written\n", file.c_str());
}
#endif

// --menu-shot: the headset's settings panel, open on the drive's choices, over grey into a PNG (the canvas's size).
static int menu_shot(const openac::app::DriveOptions& d, const std::string& out) {
    const int w = 1280, h = 720;
    SDL_Surface* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* r = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if (!r) {
        std::fprintf(stderr, "no software renderer: %s\n", SDL_GetError());
        return 1;
    }
    {
        openac::app::HeadsetMenu menu(r, d);
        openac::app::HeadsetMenu::Live live;
        live.refresh_hz = 72, live.refresh_rates = {72, 80, 90, 96, 100, 120, 144, 180, 200, 207}; // (a Quest 3's)
        live.eye_width = 1680, live.eye_height = 1760, live.car_wheel_degrees = 240; // (a Quest 3's eyes; a small lock)
        for (int i = 0; i < 3; ++i) { // (the first frames lay it out)
            SDL_SetRenderDrawColor(r, 90, 100, 110, 255);
            SDL_RenderClear(r);
            menu.draw(w, h, 1.0 / 72, {}, live, "", false);
            SDL_RenderPresent(r);
        }
    }
    SDL_DestroyRenderer(r);
    std::vector<gt3r::u32> px(size_t(w * h));
    for (int y = 0; y < h; ++y)
        std::memcpy(&px[size_t(y * w)], static_cast<const gt3r::u8*>(surface->pixels) + y * surface->pitch, size_t(w) * 4);
    SDL_DestroySurface(surface);
    if (!gt3r::write_host_file(out, gt3r::encode_png(gt3r::u32(w), gt3r::u32(h), px))) {
        std::fprintf(stderr, "%s cannot be written\n", out.c_str());
        return 1;
    }
    std::printf("the panel written to %s\n", out.c_str());
    return 0;
}

// --bank: the bank's samples, and the events GUIDs.txt names that the bank holds.
// Each event's parameters, its instruments along them and, given values ("rpms=6000,throttle=1"), what sounds.
static void list_events(const openac::fmod::Bank& bank, const std::vector<std::pair<openac::fmod::Guid, std::string>>& names,
                        const std::string& values) {
    using namespace openac::fmod;
    for (const Event& e : read_events(bank)) {
        std::string name = e.id.str();
        for (const auto& [g, n] : names)
            if (g == e.id) name = n;
        std::printf("%s\n", name.c_str());
        for (const Parameter& p : e.parameters) std::printf("    parameter %-12s %g..%g\n", p.name.c_str(), double(p.min), double(p.max));
        if (e.loop) std::printf("    loops %g..%g s\n", double((*e.loop)[0]), double((*e.loop)[1]));
        if (e.doppler > 0) std::printf("    doppler %g\n", double(e.doppler));
        for (const Event::Placement& pl : e.placements) {
            const Instrument& i = e.instruments[size_t(pl.instrument)];
            const std::string sample = i.samples.empty() ? "-" : bank.samples[size_t(i.samples.front())].name;
            std::printf("    %-28s %s %g..%g  %+.1f dB%s", sample.c_str(),
                        pl.parameter >= 0 ? e.parameters[size_t(pl.parameter)].name.c_str() : pl.parameter == kTimeline ? "time" : "?",
                        double(pl.start), double(pl.start + pl.length), double(i.volume_db), i.loops ? " loops" : "");
            if (i.autopitch >= 0) std::printf(" root %g", double(i.autopitch_root));
            if (i.samples.size() > 1) std::printf(" (%zu samples)", i.samples.size());
            if (i.attack > 0 || i.release > 0) std::printf(" attack %gs release %gs", double(i.attack), double(i.release));
            if (i.random_pitch > 0) std::printf(" pitch ±%g", double(i.random_pitch));
            for (const Automation& a : i.automations) std::printf(" [%d by %d]", a.property, a.parameter);
            std::printf("\n");
        }
        if (values.empty() || e.placements.empty()) continue;
        std::vector<float> v(e.parameters.size(), 0.0f);
        for (size_t at = 0; at < values.size();) {
            const size_t comma = std::min(values.find(',', at), values.size()), eq = values.find('=', at);
            if (eq < comma) {
                const int k = e.parameter(values.substr(at, eq - at));
                if (k >= 0) v[size_t(k)] = std::strtof(values.c_str() + eq + 1, nullptr);
            }
            at = comma + 1;
        }
        for (const Voice& voice : evaluate(e, v)) {
            const Instrument& i = e.instruments[size_t(voice.instrument)];
            std::printf("      sounds %-28s gain %.3f (%+.1f dB) rate %.3f\n", i.samples.empty() ? "-" : bank.samples[size_t(i.samples.front())].name.c_str(),
                        double(voice.gain), voice.gain > 0 ? 20 * std::log10(double(voice.gain)) : -99.0, double(voice.rate));
            for (const auto& f : voice.filters)
                if (f.kind == Effect::LowPass) std::printf("        low-pass %.0f Hz, resonance %g\n", double(f.values[0]), double(f.values[1]));
                else std::printf("        EQ %+g / %+g / %+g dB, crossovers %g and %g Hz\n", double(f.values[0]), double(f.values[1]),
                                 double(f.values[2]), double(f.values[3]), double(f.values[4]));
        }
    }
}

// The car's sounds over a scripted run into a WAV (16-bit stereo): the rpm from idle to `top` (the limiter when 0) at
// full throttle over 5 s,
// held 1 s, then off the throttle falling back over 3 s (or with `hold_rpm` > 0, that rpm and throttle all along), up a
// gear at 2 s and down one at 7.5 s, the horn from 8 to 8.8 s;
// heard from the seat, then again from 8 m to the car's side.
static int sound_sweep(const std::string& car, const std::string& out_path, float top, float hold_rpm, float hold_throttle) {
    namespace gr = gt3r::render;
    openac::sound::Mixer mixer(48000);
    auto sound = openac::sound::CarSound::load(car, mixer);
    if (!sound) return 1;
    // From the car's idle to its limiter (engine.ini [ENGINE_DATA] MINIMUM, LIMITER) unless given.
    float idle = 1000;
    if (const auto files = openac::sim::car_data_files(car)) {
        if (const auto it = files->find("engine.ini"); it != files->end()) {
            const ac::AcIni ini = ac::AcIni::parse(it->second);
            idle = ini.number("ENGINE_DATA", "MINIMUM", idle);
            if (top <= 0) top = ini.number("ENGINE_DATA", "LIMITER", 0);
        }
    }
    if (top <= idle) top = 8000;
    std::printf("sweep %.0f to %.0f rpm\n", double(idle), double(top));
    std::vector<gt3r::s16> pcm;
    const int fps = 60;
    const size_t block = size_t(mixer.rate() / fps);
    std::vector<float> buffer(2 * block);
    for (int pass = 0; pass < 2; ++pass) {
        const bool inside = pass == 0;
        float peak = 0;
        double sum = 0;
        size_t n = 0;
        for (int f = 0; f < 9 * fps; ++f) {
            const double t = double(f) / fps;
            openac::sound::CarSoundState st;
            st.rpm = t < 5 ? idle + (top - idle) * t / 5 : t < 6 ? top : top - (top - idle) * std::min(1.0, (t - 6) / 3);
            st.throttle = t < 6 ? 1 : 0;
            if (hold_rpm > 0) st.rpm = hold_rpm, st.throttle = hold_throttle;
            st.gear = hold_rpm > 0 ? 3 : t < 2 ? 2 : t < 7.5 ? 3 : 2; // up a gear at 2 s, down at 7.5 s
            st.horn = hold_rpm <= 0 && t >= 8 && t < 8.8;
            st.limiter_rpm = top;
            for (size_t w = 0; w < 4; ++w) {
                st.wheels[w].hub = {w % 2 ? -0.8f : 0.8f, 0.3f, w < 2 ? 1.5f : -1.2f};
                st.wheels[w].contact = true, st.wheels[w].load_share = 1;
            }
            st.speed_kmh = st.drivetrain_kmh = st.rpm / top * 200;
            st.center = {0, 0.5f, 0}, st.front_axle = {0, 0.3f, 1.5f}, st.rear_axle = {0, 0.3f, -1.2f}, st.forward = {0, 0, 1};
            st.inside = inside;
            // The seat: the driver's eyes; outside: 8 m off the car's left, facing it (its right ear toward the car's rear).
            const openac::sound::Listener ear = inside ? openac::sound::Listener{{0, 1.0f, -0.3f}, {-1, 0, 0}}
                                                       : openac::sound::Listener{{8, 1.2f, 0}, {0, 0, -1}};
            sound->update(st, ear, 1.0 / fps);
            mixer.mix(buffer.data(), block);
            for (float x : buffer) {
                peak = std::max(peak, std::fabs(x)), sum += double(x) * x, ++n;
                pcm.push_back(gt3r::s16(std::lround(x * 32767)));
            }
        }
        std::printf("%s: peak %.2f, rms %.1f dB; started: %s\n", inside ? "inside" : "outside", double(peak),
                    10 * std::log10(sum / double(n) + 1e-12), sound->report().c_str());
        sound->silence();
        mixer.mix(buffer.data(), block);
    }
    gt3r::Bytes wav;
    auto put32 = [&](gt3r::u32 v) { for (int i = 0; i < 4; ++i) wav.push_back(gt3r::u8(v >> (8 * i))); };
    auto put16 = [&](unsigned v) { wav.push_back(gt3r::u8(v)), wav.push_back(gt3r::u8(v >> 8)); };
    auto tag = [&](const char* t) { wav.insert(wav.end(), t, t + 4); };
    const gt3r::u32 bytes = gt3r::u32(pcm.size() * 2);
    tag("RIFF"), put32(36 + bytes), tag("WAVE"), tag("fmt "), put32(16), put16(1), put16(2), put32(gt3r::u32(mixer.rate()));
    put32(gt3r::u32(mixer.rate() * 4)), put16(4), put16(16), tag("data"), put32(bytes);
    const auto* b = reinterpret_cast<const gt3r::u8*>(pcm.data());
    wav.insert(wav.end(), b, b + bytes);
    if (!gt3r::write_host_file(out_path, wav)) {
        std::fprintf(stderr, "cannot write %s\n", out_path.c_str());
        return 1;
    }
    return 0;
}

static int list_bank(const std::string& path, const std::string& values) {
    std::string error;
    const auto bank = openac::fmod::read_bank(path, &error);
    if (!bank) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
        return 1;
    }
    std::printf("%s: codec %d, %zu samples, %zu audio files\n", path.c_str(), bank->codec, bank->samples.size(), bank->audio_files.size());
    for (const openac::fmod::Sample& s : bank->samples) {
        std::printf("  %-32s %5d Hz %d ch %8.3f s", s.name.c_str(), s.rate, s.channels, s.rate ? double(s.frames) / s.rate : 0.0);
        if (s.loop) std::printf("  loop %u..%u", (*s.loop)[0], (*s.loop)[1]);
        std::printf("\n");
    }
    // GUIDs.txt beside the bank (a mod's), else the game's (content/sfx, from content/cars/<car>/sfx).
    const size_t slash = path.find_last_of('/');
    const std::string folder = slash == std::string::npos ? std::string(".") : path.substr(0, slash);
    auto text = gt3r::read_host_file(folder + "/GUIDs.txt");
    if (!text) text = gt3r::read_host_file(folder + "/../../../sfx/GUIDs.txt");
    std::vector<std::pair<openac::fmod::Guid, std::string>> names;
    if (text) names = openac::fmod::parse_guids(std::string(text->begin(), text->end()));
    list_events(*bank, names, values);
    return 0;
}

int main(int argc, char** argv) {
    gt3r::set_app_identity({"open-ac", OPENAC_VERSION, "open-ac"});
#if defined(SDL_PLATFORM_ANDROID)
    const std::vector<std::string> android_args = android_arguments();
    if (android_args.empty()) return 1;
    std::vector<char*> android_argv;
    for (const std::string& a : android_args) android_argv.push_back(const_cast<char*>(a.c_str()));
    argc = int(android_argv.size());
    argv = android_argv.data();
    for (int i = 1; i < argc; ++i) std::printf("%s%s", argv[i], i + 1 < argc ? " " : "\n");
#endif
    std::string path, shot, unpack_to, menu_shot_out;
    int shot_frame = 60;
    bool xr = false, nodes = false;
    std::string bank_path, bank_values, sweep_car, sweep_out;
    openac::app::SoundFromOptions from;
    float sweep_top = 0, hold_rpm = 0, hold_throttle = 0;
    int max_picture = 4096;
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
        else if (a == "--weather" && i + 1 < argc) scene.weather = argv[++i];
        else if (a == "--time" && i + 1 < argc) {
            int hh = 0, mm = 0;
            std::sscanf(argv[++i], "%d:%d", &hh, &mm);
            scene.sun_angle = openac::ac::sun_angle_at(float(hh) + float(mm) / 60.0f);
        } else if (a == "--sun-angle" && i + 1 < argc) scene.sun_angle = float(std::atof(argv[++i]));
        else if (a == "--lighting" && i + 1 < argc) scene.linear_lighting = std::string(argv[++i]) == "linear";
        else if (a == "--cloud-seed" && i + 1 < argc) scene.cloud_seed = unsigned(std::strtoul(argv[++i], nullptr, 10));
        else if (a == "--throttle" && i + 1 < argc) scene.throttle = std::atof(argv[++i]);
        else if (a == "--steer" && i + 1 < argc) scene.steer = std::atof(argv[++i]);
        else if (a == "--report" && i + 1 < argc) scene.report = std::atof(argv[++i]);
        else if (a == "--place" && i + 1 < argc) scene.place = argv[++i];
        else if (a == "--glide" && i + 1 < argc) scene.glide = float(std::atof(argv[++i]));
        else if (a == "--follow" && i + 1 < argc) scene.follow = float(std::atof(argv[++i]));
        else if (a == "--sound-out" && i + 1 < argc) scene.sound_out = argv[++i];
        else if (a == "--sound-trace" && i + 1 < argc) scene.sound_trace = argv[++i];
        else if (a == "--feel-trace" && i + 1 < argc) scene.feel_trace = argv[++i];
        else if (a == "--frame-rate" && i + 1 < argc) scene.frame_rate = std::atof(argv[++i]);
        else if (a == "--cam" && i + 1 < argc) scene.camera = vec3(argv[++i]);
        else if (a == "--look" && i + 1 < argc) scene.look_at = vec3(argv[++i]);
        else if (a == "--views" && i + 1 < argc) headset.views = std::atoi(argv[++i]);
        else if (a == "--msaa" && i + 1 < argc) scene.msaa = headset.msaa = std::atoi(argv[++i]);
        else if (a == "--size" && i + 1 < argc) std::sscanf(argv[++i], "%dx%d", &scene.width, &scene.height);
        else if (a == "--taa") scene.taa = headset.taa = true;
        else if (a == "--taa-car") scene.taa_car = headset.taa_car = true;
        else if (a == "--no-mirror-taa") scene.taa_mirrors = headset.taa_mirrors = false;
        else if (a == "--mirror-msaa" && i + 1 < argc) scene.mirror_msaa = headset.mirror_msaa = std::atoi(argv[++i]) > 1 ? 4 : 1;
        else if (a == "--render-scale" && i + 1 < argc) scene.render_scale = headset.render_scale = std::clamp(float(std::atof(argv[++i])), 0.25f, 1.5f);
        else if (a == "--sharpening" && i + 1 < argc) headset.sharpen = std::atoi(argv[++i]) != 0;
        else if (a == "--shot-count" && i + 1 < argc) scene.shot_count = std::max(std::atoi(argv[++i]), 1);
        else if (a == "--taa-soft") scene.taa_sharp = headset.taa_sharp = false;
        else if (a == "--taa-blend" && i + 1 < argc)
            scene.taa_blend = headset.taa_blend = std::clamp(float(std::atof(argv[++i])), 0.01f, 1.0f);
        else if (a == "--taa-spread" && i + 1 < argc)
            scene.taa_spread = headset.taa_spread = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--taa-bias" && i + 1 < argc)
            scene.taa_bias = headset.taa_bias = std::clamp(float(std::atof(argv[++i])), -2.0f, 1.0f);
        else if (a == "--taa-clamp" && i + 1 < argc)
            scene.taa_clamp = headset.taa_clamp = std::clamp(float(std::atof(argv[++i])), 0.0f, 10.0f);
        else if (a == "--anisotropy" && i + 1 < argc) scene.anisotropy = headset.anisotropy = std::atoi(argv[++i]);
        else if (a == "--foveation" && i + 1 < argc) headset.foveation = std::atoi(argv[++i]);
        else if (a == "--space-warp") headset.space_warp = true;
        else if (a == "--frames" && i + 1 < argc) headset.frames = std::atoi(argv[++i]);
        else if (a == "--copies" && i + 1 < argc) headset.copies = std::atoi(argv[++i]);
        else if (a == "--gpu-time") headset.gpu_time = true;
        else if (a == "--no-shadows") scene.shadows = headset.shadows = false;
        else if (a == "--reflection-size" && i + 1 < argc) scene.reflection_size = headset.reflection_size = std::clamp(std::atoi(argv[++i]), 0, 1024);
        else if (a == "--mirror-size" && i + 1 < argc) scene.mirror_size = headset.mirror_size = std::clamp(std::atoi(argv[++i]), 0, 4096);
        else if (a == "--no-mirrors") headset.mirrors = false;
        else if (a == "--no-lock-cue") headset.lock_cue = false;
        else if (a == "--lock-strength" && i + 1 < argc) headset.lock_strength = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--lock-warning" && i + 1 < argc) ++i; // (a setting no longer offered: a saved one let go)
        else if (a == "--no-steer-push") headset.steer_push = false;
        else if (a == "--no-tire-cues") headset.tire_cues = false;
        else if (a == "--no-road-feel") headset.road_feel = false;
        else if (a == "--no-impacts") headset.impacts = false;
        else if (a == "--hit-cue" && i + 1 < argc) headset.hit_cue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--scrape-cue" && i + 1 < argc) headset.scrape_cue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--bump-cue" && i + 1 < argc) headset.bump_cue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--surface-cue" && i + 1 < argc) headset.surface_cue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--lockup-cue" && i + 1 < argc) headset.lockup_cue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--spin-cue" && i + 1 < argc) headset.spin_cue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--slide-cue" && i + 1 < argc) headset.slide_cue = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--other-hand" && i + 1 < argc) headset.other_hand = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--steer-push-hz" && i + 1 < argc) headset.steer_push_hz = std::clamp(float(std::atof(argv[++i])), 55.0f, 200.0f);
        else if (a == "--steer-push" && i + 1 < argc) headset.steer_push_strength = std::clamp(float(std::atof(argv[++i])), 0.0f, 1.0f);
        else if (a == "--mirror-perspective") scene.mirror_perspective = headset.mirror_perspective = true;
        else if (a == "--mirror-stereo") headset.mirror_stereo = true;
        else if (a == "--warp-edges") scene.motion_edges = headset.space_warp_edges = true;
        else if (a == "--warp-margin" && i + 1 < argc) scene.motion_margin = headset.space_warp_margin = std::clamp(std::atoi(argv[++i]), 1, 8);
        else if (a == "--warp-reach" && i + 1 < argc)
            scene.motion_reach = headset.space_warp_reach = std::clamp(float(std::atof(argv[++i])), 0.0f, 2.0f);
        else if (a == "--shot" && i + 1 < argc) shot = argv[++i];
        else if (a == "--menu-shot" && i + 1 < argc) menu_shot_out = argv[++i];
        else if (a == "--shot-frame" && i + 1 < argc) shot_frame = std::atoi(argv[++i]);
        else if (a == "--shot-motion" && i + 1 < argc) scene.shot_motion = argv[++i];
        else if (a == "--unpack" && i + 1 < argc) unpack_to = argv[++i];
        else if (a == "--nodes") nodes = true;
        else if (a == "--bank" && i + 1 < argc) bank_path = argv[++i];
        else if (a == "--bank-values" && i + 1 < argc) bank_values = argv[++i];
        else if (a == "--mute") scene.sound = false, headset.sound = false;
        else if (a == "--sound-sweep" && i + 2 < argc) sweep_car = argv[++i], sweep_out = argv[++i];
        else if (a == "--sound-from" && i + 3 < argc) from.telemetry = argv[++i], from.car = argv[++i], from.out = argv[++i];
        else if (a == "--from-wall" && i + 1 < argc) from.start = std::atof(argv[++i]);
        else if (a == "--seconds" && i + 1 < argc) from.seconds = std::atof(argv[++i]);
        else if (a == "--levels" && i + 1 < argc) from.levels = scene.sound_levels = argv[++i];
        else if (a == "--hold-parameters" && i + 1 < argc) from.held = argv[++i];
        else if (a == "--sweep-rpm" && i + 1 < argc) sweep_top = std::strtof(argv[++i], nullptr);
        else if (a == "--sound-hold" && i + 1 < argc) std::sscanf(argv[++i], "%f,%f", &hold_rpm, &hold_throttle);
        else if (a == "--cockpit") scene.cockpit = true;
        else if (a == "--fov" && i + 1 < argc) scene.fov = float(std::atof(argv[++i]));
        else if (a == "--no-hud") headset.hud = false, scene.hud = false;
        else if (a == "--no-debug-hud") headset.debug_hud = false;
        else if (a == "--hud-check") scene.hud_check = headset.hud_check = true;
        else if (a == "--refresh" && i + 1 < argc) headset.refresh_hz = std::atoi(argv[++i]);
        else if (a == "--eye-scale" && i + 1 < argc) headset.eye_scale = float(std::atof(argv[++i]));
        else if (a == "--wheel-degrees" && i + 1 < argc) headset.wheel_degrees = std::clamp(std::atoi(argv[++i]), 90, 900);
        else if (a == "--max-picture" && i + 1 < argc) max_picture = std::atoi(argv[++i]);
        else if (path.empty()) path = a;
    }
    if (!scene.track.empty()) {
        scene.shot = shot;
        scene.shot_frame = shot_frame;
        if (!scene.car.empty() || !path.empty()) scene.car = scene.car.empty() ? path : scene.car;
        openac::app::DriveOptions d;
        d.track = scene.track, d.layout = scene.layout, d.car = scene.car, d.skin = scene.skin, d.place = scene.place, d.glide = scene.glide;
        d.weather = scene.weather, d.sun_angle = scene.sun_angle, d.linear_lighting = scene.linear_lighting;
        d.cloud_seed = scene.cloud_seed;
        d.max_picture = max_picture;
        if (!menu_shot_out.empty()) return menu_shot(d, menu_shot_out);
        if (!xr) return openac::app::run_scene(scene);
        std::unique_ptr<openac::app::Drive> drive = openac::app::Drive::load(d);
        if (!drive) return 1;
        headset.shot = shot;
        headset.shot_frame = shot_frame;
        headset.throttle = scene.throttle, headset.steer = scene.steer;
#if defined(SDL_PLATFORM_ANDROID)
        headset.remember = remember_drive;
#endif
        return openac::app::run_headset_drive(std::move(drive), d, headset);
    }
    if (!bank_path.empty()) return list_bank(bank_path, bank_values);
    if (!from.telemetry.empty()) {
        from.trace = scene.sound_trace;
        return openac::app::sound_from(from);
    }
    if (!sweep_car.empty()) return sound_sweep(sweep_car, sweep_out, sweep_top, hold_rpm, hold_throttle);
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
    if (nodes) {
        try {
            const ac::Kn5 kn5 = ac::Kn5::parse(*bytes, false);
            std::vector<int> depth(kn5.nodes.size(), 0);
            for (size_t i = 0; i < kn5.nodes.size(); ++i) {
                const ac::Kn5::Node& n = kn5.nodes[i];
                if (n.parent >= 0) depth[i] = depth[size_t(n.parent)] + 1;
                const std::array<float, 16> w = kn5.world(int(i));
                std::printf("%*s%s%s%s", depth[i] * 2, "", n.name.c_str(), n.active ? "" : " (inactive)",
                            n.kind == ac::Kn5::Node::Transform ? "" : n.kind == ac::Kn5::Node::Mesh ? " [mesh]" : " [skinned]");
                if (n.kind == ac::Kn5::Node::Transform)
                    std::printf("  at (%.3f, %.3f, %.3f) x axis (%.2f, %.2f, %.2f) z axis (%.2f, %.2f, %.2f)", double(w[12]), double(w[13]),
                                double(w[14]), double(w[0]), double(w[1]), double(w[2]), double(w[8]), double(w[9]), double(w[10]));
                else if (n.material < kn5.materials.size()) {
                    const ac::Kn5::Material& mt = kn5.materials[n.material];
                    std::printf("  %zu triangles, %s (%s, blend %d%s)", n.indices.size() / 3, mt.name.c_str(), mt.shader.c_str(), int(mt.blend),
                                mt.alpha_tested ? ", alpha tested" : "");
                    if (const auto t = mt.textures.find("txDiffuse"); t != mt.textures.end()) std::printf(" %s", t->second.c_str());
                    if (n.lod_in != 0 || n.lod_out != 0) std::printf(", drawn %.0f..%.0f m", double(n.lod_in), double(n.lod_out));
                    if (!n.visible) std::printf(", not visible");
                    if (!n.renderable) std::printf(", not renderable");
                    if (n.layer != 0) std::printf(", layer %u", n.layer);
                }
                std::printf("\n");
            }
            std::printf("materials:\n");
            for (const ac::Kn5::Material& mt : kn5.materials) {
                std::printf("  %s (%s, blend %d%s):", mt.name.c_str(), mt.shader.c_str(), int(mt.blend), mt.alpha_tested ? ", alpha tested" : "");
                for (const auto& [k, v] : mt.values) std::printf(" %s=%g", k.c_str(), double(v[0]));
                for (const auto& [slot, tex] : mt.textures) std::printf(" %s:%s", slot.c_str(), tex.c_str());
                std::printf("\n");
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: %s\n", kn5_path.c_str(), e.what());
            return 1;
        }
        return 0;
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
