#include "scene_view.h"

#include "openac/feel/drivetrain.h"
#include "openac/feel/haptics.h"
#include "openac/feel/impacts.h"
#include "openac/feel/road.h"
#include "openac/feel/steering_push.h"
#include "openac/feel/tire_cues.h"
#include "openac/render/temporal.h"
#include "openac/sound/car_sound.h"
#include "openac/base/user_data.h"
#include "openac/ui/hud_host.h"
#include "openac/ui/pause_view.h"

#include "drive.h"
#include "launched.h"
#include "drive_input.h"
#include "pause_roam.h"

#include "base/file.h"
#include "formats/png_writer.h"
#include "render/gpu_context.h"
#include "render/math3d.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace openac::app {

namespace {

float half_to_float(Uint16 h) {
    const Uint32 sign = Uint32(h >> 15) << 31, e = (h >> 10) & 31, m = h & 1023;
    Uint32 bits;
    if (e == 0) {
        if (m == 0) bits = sign;
        else { // subnormal
            int k = -1;
            Uint32 mm = m;
            do ++k, mm <<= 1; while (!(mm & 1024));
            bits = sign | Uint32(127 - 15 - k) << 23 | (mm & 1023) << 13;
        }
    } else if (e == 31) bits = sign | 0x7f800000u | m << 13;
    else bits = sign | (e + 112) << 23 | m << 13;
    float f;
    SDL_memcpy(&f, &bits, 4);
    return f;
}

// Space warp's motion vectors for `views` since `last` (one view), a quarter of w x h, drawn into `cmd`, which this
// submits and waits on; with `path`, written as a picture (SceneOptions::shot_motion) with their largest printed.
// (draw_motion keeps each mesh's place from its last call: called every frame, as the headset does.)
bool write_motion(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmd, render::ForwardRenderer& fr,
                  const std::vector<render::ForwardRenderer::Item>& items, const render::Views& views, const render::Views& last, int w,
                  int h, SDL_GPUTextureFormat depth_format, const render::ForwardRenderer::MotionEdges* edges,
                  const std::string& path) {
    const int mw = std::max(w / 4, 1), mh = std::max(h / 4, 1);
    const bool raw = path.ends_with(".f32"), own = raw && !edges; // own: the renderer's target, with the depth
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D;
    ci.width = Uint32(mw), ci.height = Uint32(mh), ci.layer_count_or_depth = 1, ci.num_levels = 1;
    ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    SDL_GPUTexture* motion = SDL_CreateGPUTexture(device, &ci);
    ci.format = depth_format;
    ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    SDL_GPUTexture* depth = SDL_CreateGPUTexture(device, &ci);
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    ti.size = Uint32(mw) * Uint32(mh) * 8;
    SDL_GPUTransferBuffer* down = SDL_CreateGPUTransferBuffer(device, &ti);
    bool ok = false;
    if (motion && depth && down) {
        SDL_GPUColorTargetInfo mt{};
        mt.texture = motion;
        mt.load_op = SDL_GPU_LOADOP_CLEAR;
        mt.clear_color = {0, 0, 0, 0};
        mt.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPUDepthStencilTargetInfo md{};
        md.texture = depth;
        md.clear_depth = 0;
        md.load_op = SDL_GPU_LOADOP_CLEAR;
        md.store_op = SDL_GPU_STOREOP_DONT_CARE;
        md.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        md.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        if (SDL_GPURenderPass* pass = edges || own ? fr.begin_motion_edges(cmd, mw, mh, 1, depth_format) : SDL_BeginGPURenderPass(cmd, &mt, 1, &md)) {
            fr.draw_motion(cmd, pass, items, views, last, gt3r::render::Mat4{}, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, depth_format, 1.0f);
            if (own) fr.end_motion(pass), ok = true;
            else if (!edges) SDL_EndGPURenderPass(pass), ok = true;
            else ok = fr.end_motion_edges(cmd, pass, motion, depth, *edges);
        }
        if (ok && !path.empty()) {
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTextureRegion src{};
            src.texture = own ? fr.motion_texture() : motion, src.w = Uint32(mw), src.h = Uint32(mh), src.d = 1;
            SDL_GPUTextureTransferInfo dst{};
            dst.transfer_buffer = down;
            SDL_DownloadFromGPUTexture(copy, &src, &dst);
            SDL_EndGPUCopyPass(copy);
        }
    }
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_WaitForGPUIdle(device);
    if (ok && !path.empty()) {
        ok = false;
        if (const Uint16* px = static_cast<const Uint16*>(SDL_MapGPUTransferBuffer(device, down, false))) {
            std::vector<gt3r::u32> out(size_t(mw) * size_t(mh));
            float most = 0;
            int at_x = 0, at_y = 0;
            for (int y = 0; y < mh; ++y)
                for (int x = 0; x < mw; ++x) {
                    const Uint16* t = px + (size_t(y) * size_t(mw) + size_t(x)) * 4;
                    // In the frame's pixels: NDC's 2 across is w (y up the picture).
                    const float dx = half_to_float(t[0]) * float(w) * 0.5f, dy = -half_to_float(t[1]) * float(h) * 0.5f;
                    const float len = std::sqrt(dx * dx + dy * dy);
                    if (len > most) most = len, at_x = x, at_y = y;
                    // Hue from the direction, brightness from the length.
                    const float hue = (std::atan2(dy, dx) / 6.2831853f + 0.5f) * 6.0f, v = std::min(len / 32.0f, 1.0f);
                    const int k = int(hue) % 6;
                    const float f = hue - std::floor(hue);
                    float r = 0, g = 0, b = 0;
                    switch (k) {
                    case 0: r = 1, g = f; break;
                    case 1: r = 1 - f, g = 1; break;
                    case 2: g = 1, b = f; break;
                    case 3: g = 1 - f, b = 1; break;
                    case 4: r = f, b = 1; break;
                    default: r = 1, b = 1 - f; break;
                    }
                    // Nothing drawn: black; drawn but still: dark grey.
                    const bool drawn = t[0] != 0 || t[1] != 0 || t[2] != 0;
                    const float base = drawn ? 0.15f : 0.0f;
                    auto byte = [&](float c) { return gt3r::u32(std::lround(std::clamp(base + (1 - base) * c * v, 0.0f, 1.0f) * 255)); };
                    out[size_t(y) * size_t(mw) + size_t(x)] = byte(r) | byte(g) << 8 | byte(b) << 16 | 0xff000000u;
                }
            if (raw) {
                std::vector<float> all(size_t(mw) * size_t(mh) * 4);
                for (size_t i = 0; i < all.size(); ++i) all[i] = half_to_float(px[i]);
                ok = gt3r::write_host_file(path, {reinterpret_cast<const gt3r::u8*>(all.data()), all.size() * 4});
            } else {
                ok = gt3r::write_host_file(path, gt3r::encode_png(gt3r::u32(mw), gt3r::u32(mh), out));
            }
            SDL_UnmapGPUTransferBuffer(device, down);
            std::printf("motion %dx%d written to %s: the most %.1f pixels a frame, at (%d, %d) of the frame\n", mw, mh, path.c_str(),
                        double(most), at_x * 4, at_y * 4);
        }
    }
    if (down) SDL_ReleaseGPUTransferBuffer(device, down);
    if (motion) SDL_ReleaseGPUTexture(device, motion);
    if (depth) SDL_ReleaseGPUTexture(device, depth);
    if (!ok) std::fprintf(stderr, "motion vectors: %s\n", SDL_GetError());
    return ok;
}

} // namespace


namespace gr = gt3r::render;

launcher::PlayerSettings player_settings(const SceneOptions& o) {
    using S = launcher::PlayerSettings;
    S s;
    s.in_car = o.cockpit, s.hud = o.hud;
    s.mirrors = !o.mirrors ? S::Mirrors::Off : o.mirror_perspective ? S::Mirrors::Perspective : S::Mirrors::Basic;
    s.msaa = S::msaa_of(o.msaa), s.taa = o.taa, s.reflections = S::reflections_of(o.reflection_size), s.grass = o.grass;
    s.enhanced_lighting = o.look.lighting_on(), s.filmic = o.look.filmic;
    s.manual = o.manual, s.aids = o.aids, s.stick_assist = o.stick_assist;
    return s;
}

void use_settings(SceneOptions& o, const launcher::PlayerSettings& s) {
    using S = launcher::PlayerSettings;
    const S now = player_settings(o);
    o.cockpit = s.in_car, o.hud = s.hud;
    if (s.mirrors != now.mirrors) o.mirrors = s.mirrors != S::Mirrors::Off, o.mirror_perspective = s.mirrors == S::Mirrors::Perspective;
    // Each as asked where it is not as it was (the arguments' own mixture kept): TAA takes in the car too when no MSAA
    // smooths its edges (PlayerSettings::taa_car).
    if (s.taa != now.taa) o.taa = s.taa;
    if (s.msaa != now.msaa) o.msaa = S::samples(s.msaa);
    if (s.taa != now.taa || s.msaa != now.msaa) o.taa_car = s.taa_car();
    if (s.reflections != now.reflections) o.reflection_size = S::texels(s.reflections);
    o.grass = s.grass;
    if (s.enhanced_lighting != now.enhanced_lighting) o.look.set_lighting(s.enhanced_lighting); // (a mixture kept until changed)
    o.look.filmic = s.filmic;
    o.manual = s.manual, o.aids = s.aids, o.stick_assist = s.stick_assist;
}

int run_scene(const SceneOptions& options) {
    SceneOptions opt = options; // (the pause screen's settings change some of it)
    DriveOptions dopt;
    dopt.track = opt.track, dopt.layout = opt.layout, dopt.pack = opt.pack, dopt.stream = opt.stream, dopt.cell_levels = opt.cell_levels, dopt.draw_limit = opt.draw_limit, dopt.blocks = opt.blocks, dopt.models = opt.models, dopt.car = opt.car, dopt.skin = opt.skin, dopt.place = opt.place, dopt.glide = opt.glide;
    dopt.follow = opt.follow, dopt.game = opt.game;
    dopt.weather = opt.weather, dopt.made = opt.made, dopt.fog_km = opt.fog_km, dopt.wind = opt.wind, dopt.wind_heading = opt.wind_heading, dopt.storm = opt.storm, dopt.storm_strike = opt.storm_strike;
    dopt.hours = opt.hours, dopt.time_speed = opt.time_speed, dopt.changes = opt.changes;
    dopt.cloud_seed = opt.cloud_seed, dopt.clouds = opt.clouds, dopt.rain = opt.rain, dopt.pad_steering = opt.pad_steering, dopt.stick_assist = opt.stick_assist;
    dopt.look = opt.look, dopt.light_levels = opt.light_levels;
    dopt.laps = opt.laps;
    if (opt.record_races) dopt.races = opt.races;
    dopt.traffic = opt.traffic, dopt.free_roam = opt.free_roam, dopt.manual = opt.manual, dopt.aids = opt.aids;
    dopt.race_laps = opt.race_laps, dopt.opponents = opt.opponents, dopt.other_cars = opt.other_cars, dopt.light_car = opt.light_car, dopt.field_threads = opt.field_threads, dopt.race_seed = opt.race_seed, dopt.grid_wait = opt.grid_wait, dopt.heard = opt.heard;
    dopt.multiplayer = opt.multiplayer;
    dopt.torque_levels = opt.report > 0; // (the report's steering push)
    tell_launcher("reading");
    std::unique_ptr<Drive> drive = Drive::load(dopt);
    if (!drive) return 1;
    drive->set_view_height(opt.height); // (the window's, until a frame is drawn)
    tell_launcher("starting");
    sim::CarSim* physics = drive->physics();

    // Held inputs over the keys and pad.
    auto held = [&](sim::Controls c) {
        c.throttle = std::max(c.throttle, opt.throttle);
        c.brake = std::max(c.brake, opt.brake);
        if (opt.steer != 0) c.steer = opt.steer;
        return c;
    };
    if (opt.report > 0) {
        if (!physics) {
            std::fprintf(stderr, "--report needs a car with physics on a track\n");
            return 1;
        }
        sim::Controls c = held({});
        // The sounds, a frame each 1/60 s of the drive, heard from the driver's eyes.
        const bool sounding = !opt.sound_out.empty() && drive->start_sound_offline();
        if (!opt.sound_out.empty() && !sounding) std::fprintf(stderr, "note: the car has no sounds to write\n");
        if (sounding && !opt.sound_levels.empty())
            for (size_t at = 0; at < opt.sound_levels.size();) {
                size_t end = opt.sound_levels.find(',', at);
                if (end == std::string::npos) end = opt.sound_levels.size();
                const std::string kv = opt.sound_levels.substr(at, end - at);
                if (const auto eq = kv.find('='); eq != std::string::npos)
                    drive->car_sound()->set_level(kv.substr(0, eq), float(std::atof(kv.c_str() + eq + 1)));
                at = end + 1;
            }
        std::FILE* trace = sounding && !opt.sound_trace.empty() ? std::fopen(opt.sound_trace.c_str(), "w") : nullptr;
        if (trace) std::fprintf(trace, "seconds,event,gain,started,doppler\n"), drive->trace_sound(trace);
        constexpr int kFps = 60;
        const int per_frame = std::max(1, int(std::lround(1.0 / (kFps * sim::CarSim::kStep))));
        std::vector<float> block(2 * size_t(48000 / kFps));
        std::vector<gt3r::s16> pcm;
        float peak = 0;
        size_t clipped = 0;
        // Paced by frames: each loop one frame of 1/frame_rate s (the physics' whole steps in it), heard each frame.
        const bool paced = opt.frame_rate > 0;
        const double frame_dt = paced ? 1.0 / opt.frame_rate : sim::CarSim::kStep;
        if (paced) block.assign(2 * size_t(std::lround(48000 * frame_dt)), 0.0f);
        // The tires' cues (feel::tire_cues, as the controllers would play them): the share of the time each is felt
        // on either hand, and past the grip (more than its warning).
        const feel::TireCueSettings cue_settings;
        double cue_on[3] = {}, cue_past[3] = {}, cue_frames = 0;
        // The road's (feel/road.h), each physics step: the bumps felt (past the felt floor, 0.03) and strong (0.1), and
        // the surfaces' textures felt.
        const feel::RoadSettings road_settings;
        feel::Bumps bumps[2];
        double bumps_felt = 0, bumps_strong = 0, surface_felt = 0;
        // The body's (feel/impacts.h): each hit felt, as it comes, and the share of the time a scrape is.
        const feel::ImpactSettings impact_settings;
        double scrape_felt = 0;
        int hits_felt = 0;
        // The drivetrain's (feel/drivetrain.h): each shift's kick, and the share of the time the ABS's pulse is felt.
        feel::ShiftWatch shifts;
        feel::AbsPulse abs_pulse;
        feel::RevLimit rev_limit;
        int kicks = 0;
        double abs_felt = 0, revs_felt = 0;
        // The steering's push (feel/steering_push.h, Motion's strength): what it is each half second, and the share of the
        // moving time it is at its top, at 8 N m for every car and at the car's level at its speed (feel/torque_levels.h).
        feel::SteeringPushSettings push_settings;
        push_settings.strength = feel::HapticProfile{}.steer_push_strength;
        const feel::TorqueLevels& torque_levels = drive->torque_levels();
        float push_now = 0, grip_used = 0, level_now = 0;
        double push_top[2] = {}, push_frames = 0;
        drive->keep_wheel_steps(true);
        std::FILE* feel = opt.feel_trace.empty() ? nullptr : std::fopen(opt.feel_trace.c_str(), "w");
        if (feel) {
            std::fprintf(feel, "seconds,speed");
            for (const char* w : {"lf", "rf", "lr", "rr"})
                std::fprintf(feel, ",%s_surface,%s_contact,%s_travel,%s_travel_speed,%s_load,%s_peak_x,%s_peak_y", w, w, w, w, w, w, w);
            std::fprintf(feel, ",lf_bumps,rf_bumps\n");
        }
        for (int i = 0, n = int(opt.report / frame_dt); i <= n; ++i) {
            {
                const sim::CarState& s = physics->state();
                std::array<feel::TireInput, 4> in;
                for (size_t k = 0; k < 4; ++k)
                    in[k].contact = s.wheels[k].contact, in[k].peak_x = s.wheels[k].peak_x, in[k].peak_y = s.wheels[k].peak_y;
                const feel::TireCues tc = feel::tire_cues(in, sim::length(s.velocity), cue_settings);
                const float most[3] = {cue_settings.lockup * cue_settings.lockup_most, cue_settings.spin * cue_settings.spin_most,
                                       cue_settings.slide * cue_settings.slide_most};
                const float* cues[3] = {tc.lockup, tc.spin, tc.slide};
                for (int k = 0; k < 3; ++k) {
                    const float v = std::max(cues[k][0], cues[k][1]);
                    cue_on[k] += v > 0, cue_past[k] += v > most[k] * cue_settings.warn_level * 1.001f;
                }
                cue_frames += 1;
                {
                    feel::FrontTire front[2];
                    for (size_t k = 0; k < 2; ++k) {
                        const sim::WheelState& w = s.wheels[k];
                        front[k].contact = w.contact, front[k].load = w.load, front[k].peak_x = w.peak_x, front[k].peak_y = w.peak_y;
                    }
                    grip_used = feel::front_grip_used(front[0], front[1]);
                    const float level = level_now = torque_levels.at(sim::length(s.velocity));
                    const float top = push_settings.most * push_settings.strength * 0.98f;
                    push_now = feel::steering_push(s.steering_torque, true, push_settings, level,
                                                   feel::push_lightness(grip_used, push_settings)).amplitude[s.steering_torque < 0 ? 1 : 0];
                    if (sim::length(s.velocity) > 5) {
                        push_frames += 1;
                        push_top[0] += feel::steering_push(s.steering_torque, true, push_settings).amplitude[s.steering_torque < 0 ? 1 : 0] >= top;
                        push_top[1] += feel::steering_push(s.steering_torque, true, push_settings, level).amplitude[s.steering_torque < 0 ? 1 : 0] >= top;
                    }
                }
                float bump[2] = {}, texture = 0;
                for (int k = 0; k < 2; ++k) {
                    const sim::WheelState& w = s.wheels[size_t(k)];
                    bump[k] = feel::bumps_amplitude(bumps[k].step(w.travel_speed, w.contact, 1 / frame_dt), road_settings);
                    if (w.contact && w.surface >= 0) {
                        const sim::Surface& surface = drive->ground()->surface(w.surface);
                        texture = std::max(texture, feel::surface_feel(surface.vibration_gain, surface.vibration_length,
                                                                       sim::length(s.velocity), road_settings).amplitude);
                    }
                }
                bumps_felt += std::max(bump[0], bump[1]) >= 0.03f, bumps_strong += std::max(bump[0], bump[1]) >= 0.1f;
                surface_felt += texture > 0;
                const std::vector<feel::WheelStep> steps = drive->take_wheel_steps();
                kicks += shifts.update(s.gear, drive->throttle(), s.shift_time, true, {}).amplitude > 0;
                int released = 0;
                for (const feel::WheelStep& w : steps) released += w.abs_release;
                abs_felt += abs_pulse.update(steps.empty() ? 0.0 : double(released) / double(steps.size()), frame_dt, true, {}) > 0;
                revs_felt += rev_limit.update(s.rpm(), drive->physics()->top_rpm(), drive->throttle(), frame_dt, true, {}) > 0;
                const Drive::Hit hit = drive->take_hit();
                const feel::HitFeel hf = feel::hit_feel(float(hit.speed), hit.side, impact_settings);
                if (hf.click[0] > 0 || hf.click[1] > 0) {
                    ++hits_felt;
                    std::printf("%5.2f s  hit at %.1f km/h, %s (%+.2f across): click %.2f/%.2f", s.time, hit.speed * 3.6,
                                hit.side > 0.5f ? "left" : hit.side < -0.5f ? "right" : "middle", double(hit.side),
                                double(hf.click[0]), double(hf.click[1]));
                    if (hf.thump_seconds > 0)
                        std::printf(", thump %.2f/%.2f over %.0f ms", double(hf.thump[0]), double(hf.thump[1]),
                                    double(hf.thump_seconds) * 1000);
                    std::printf("\n");
                }
                const feel::ScrapeFeel sf = feel::scrape_feel(s.body_touching, float(s.body_slide),
                                                              s.body_touching ? drive->side_of(s.body_point) : 0.0f, impact_settings);
                scrape_felt += std::max(sf.amplitude[0], sf.amplitude[1]) > 0;
                if (feel) {
                    std::fprintf(feel, "%.4f,%.3f", s.time, sim::length(s.velocity));
                    for (const sim::WheelState& w : s.wheels)
                        std::fprintf(feel, ",%s,%d,%.5f,%.4f,%.0f,%.3f,%.3f",
                                     w.contact && w.surface >= 0 ? drive->ground()->surface(w.surface).key.c_str() : "-",
                                     int(w.contact), w.travel, w.travel_speed, w.load, w.peak_x, w.peak_y);
                    std::fprintf(feel, ",%.4f,%.4f\n", bump[0], bump[1]);
                }
            }
            if (sounding && (paced || i % per_frame == 0)) {
                const gr::Mat4 eyes = drive->eyes();
                const gr::Vec3 e = eyes.transform_point({0, 0, 0});
                drive->update_sound({e, gr::normalize(e - eyes.transform_point({1, 0, 0})), gr::normalize(eyes.transform_point({0, 0, 1}) - e)}, true,
                                    paced ? frame_dt : per_frame * sim::CarSim::kStep);
                drive->mix_sound(block.data(), block.size() / 2);
                for (float x : block) {
                    peak = std::max(peak, std::fabs(x)), clipped += std::fabs(x) > 0.9f;
                    pcm.push_back(gt3r::s16(std::lround(std::clamp(x, -1.0f, 1.0f) * 32767)));
                }
            }
            if (i % std::max(1, int(std::lround(0.5 / frame_dt))) == 0) {
                const sim::CarState& s = physics->state();
                std::printf("%5.1f s  %s  at (%.1f, %.2f, %.1f)  loads", s.time, drive->status_line().c_str(), s.position.x, s.position.y,
                            s.position.z);
                for (const sim::WheelState& w : s.wheels) std::printf(" %5.0f%s", w.load, w.contact ? "" : "*");
                if (drive->along_line() >= 0) std::printf("  along %.0f m", double(drive->along_line()));
                std::printf("  surface %s", s.wheels[0].surface >= 0 ? drive->ground()->surface(s.wheels[0].surface).key.c_str() : "-");
                if (const std::string lap = drive->lap_line(); !lap.empty()) std::printf("  %s", lap.c_str());
                // The steering's feel: the torque at the wheel, the front tires' trails and slip angles.
                std::printf("  steering %5.2f N m, trail %2.0f/%2.0f mm, slip %4.1f/%4.1f deg", s.steering_torque,
                            s.wheels[0].trail * 1000, s.wheels[1].trail * 1000, s.wheels[0].slip_angle * 57.29578,
                            s.wheels[1].slip_angle * 57.29578);
                std::printf("  push %.3f (level %.1f N m, front grip %.2f)", double(push_now), double(level_now), double(grip_used));
                // Each tire's slips over the peak's, along and across (the tires' cues).
                std::printf("  of peak");
                for (const sim::WheelState& w : s.wheels) std::printf(" %+.2f/%+.2f", w.peak_x, w.peak_y);
                std::printf("\n");
            }
            // The cells a streamed track has near the car (asked for by drawing in a drive with a picture), or past them it
            // would drive where there is no ground yet.
            if (paced || i % per_frame == 0) drive->look_from(drive->eyes().transform_point({0, 0, 0}), render::lod_scale_for(opt.fov > 0 ? opt.fov : 57.3f)), drive->wait_for_ground();
            if (opt.steer_rate != 0) c.steer = std::clamp(opt.steer + opt.steer_rate * i * frame_dt, -1.0, 1.0); // (as a picture's run turns it)
            drive->advance(c, frame_dt, opt.steer == 0 && opt.steer_rate == 0);
        }
        if (trace) drive->trace_sound(nullptr), std::fclose(trace);
        if (feel) std::fclose(feel);
        const auto share = [&](double v) { return 100.0 * v / std::max(cue_frames, 1.0); };
        std::printf("tire cues felt (past the grip): lock-up %.1f%% (%.1f%%), wheelspin %.1f%% (%.1f%%), rear sliding %.1f%% (%.1f%%)\n",
                    share(cue_on[0]), share(cue_past[0]), share(cue_on[1]), share(cue_past[1]), share(cue_on[2]),
                    share(cue_past[2]));
        std::printf("road felt: bumps %.1f%% (strong %.1f%%), surfaces' textures %.1f%%\n", share(bumps_felt),
                    share(bumps_strong), share(surface_felt));
        std::printf("impacts felt: %d hits, scrapes %.1f%%\n", hits_felt, share(scrape_felt));
        std::printf("drivetrain felt: %d shift kicks, the ABS's pulse %.1f%%, the rev limiter %.1f%%\n", kicks, share(abs_felt), share(revs_felt));
        std::printf("steering push at its top: %.1f%% of the moving time at 8 N m, %.1f%% at the car's level\n",
                    100.0 * push_top[0] / std::max(push_frames, 1.0), 100.0 * push_top[1] / std::max(push_frames, 1.0));
        if (sounding) {
            std::printf("sound: peak %.2f, %.2f%% of samples over 0.9 (rounded off); started %s\n", double(peak),
                        100.0 * double(clipped) / double(std::max<size_t>(1, pcm.size())), drive->sound_report().c_str());
            if (!gt3r::write_host_file(opt.sound_out, gt3r::encode_wav(48000, 2, pcm))) {
                std::fprintf(stderr, "cannot write %s\n", opt.sound_out.c_str());
                return 1;
            }
            if (const size_t left = drive->sound_left_over()) std::printf("sound: %zu voices still playing 300 s after the sound stopped\n", left);
        }
        return 0;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (opt.sound && opt.shot.empty() && drive->has_car()) drive->start_sound();
    SDL_Window* window = SDL_CreateWindow("open-ac", opt.width, opt.height, SDL_WINDOW_RESIZABLE);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    gr::GpuOptions go;
    go.msaa = opt.msaa;
    go.anisotropy = opt.anisotropy;
    go.pipeline_cache = opt.shader_cache;
    std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(window, go);
    if (!gpu || gpu->gles()) {
        std::fprintf(stderr, "no SDL_GPU device: %s\n", SDL_GetError());
        return 1;
    }
    int status = 0;
    {
        SDL_GPUDevice* device = gpu->device();
        // The samples the device has, at most those asked for.
        const std::vector<int> levels = gpu->msaa_levels();
        const auto samples_of = [&](int msaa) {
            int n = 1;
            for (const int l : levels)
                if (l <= msaa) n = std::max(n, l);
            return n >= 8 ? SDL_GPU_SAMPLECOUNT_8 : n >= 4 ? SDL_GPU_SAMPLECOUNT_4 : n >= 2 ? SDL_GPU_SAMPLECOUNT_2 : SDL_GPU_SAMPLECOUNT_1;
        };
        SDL_GPUSampleCount samples = samples_of(opt.msaa);
        const SDL_GPUTextureFormat depth_format = gpu->depth_format();
        render::ShadowOptions shadows;
        if (!opt.shadows) shadows.size = 0;
        if (opt.shadow_reach[0] > 0) std::copy(opt.shadow_reach, opt.shadow_reach + 3, shadows.distance);
        if (opt.others_shadows >= 0) shadows.travelling = opt.others_shadows;
        shadows.skip_dark = !opt.dark_shadows, shadows.moon = opt.moon_shadows, shadows.light = opt.light_shadows;
        std::optional<render::ForwardRenderer> renderer;
        const auto make_renderer = [&] {
            renderer.emplace(*gpu, render::ForwardRenderer::Target{gr::GpuContext::kColorFormat, depth_format, samples, false, 1}, shadows,
                             render::ReflectionOptions{opt.reflection_size, opt.reflection_faces, opt.reflection_proxy}, render::MirrorOptions{opt.mirror_size},
                             &drive->lighting());
            renderer->set_lights_per_tile(opt.lights_per_tile);
            renderer->set_wet_lamps(opt.wet_lamps);
            renderer->set_lights_draw(opt.lights_draw);
            renderer->set_join_draws(opt.join_draws);
            renderer->set_grass(opt.grass);
        };
        make_renderer();
        render::ForwardRenderer& fr = *renderer; // (made again in the same place)
        if (!fr.valid() || !drive->upload(*gpu)) {
            std::fprintf(stderr, "the renderer cannot start: %s\n", SDL_GetError());
            drive->release_gpu(); // before the device goes
            return 1;
        }
        fr.set_clouds(drive->clouds());
        DriveInput input;
        input.set_manual(opt.manual);
        gr::Vec3 chase_eye{}, chase_look{};
        bool chase_set = false;
        SDL_Renderer* r = gpu->renderer2d();
        std::unique_ptr<ui::HudHost> hud; // the HUD (docs/HUD.md)
        bool hud_tried = false;
        SDL_Texture* frame_tex = nullptr;
        SDL_GPUTexture *color_ms = nullptr, *depth = nullptr;
        render::FrameSize made; // the targets'
        auto release_targets = [&] {
            if (frame_tex) SDL_DestroyTexture(frame_tex);
            if (color_ms) SDL_ReleaseGPUTexture(device, color_ms);
            if (depth) SDL_ReleaseGPUTexture(device, depth);
            frame_tex = nullptr, color_ms = depth = nullptr;
        };

        // Cameras: chase, in the car, free.
        enum Camera { Chase, InCar, Free };
        Camera camera = opt.camera || !drive->has_car() ? Free : opt.cockpit ? InCar : Chase;
        const gr::Vec3 car_pos = drive->car_position(), car_fwd = drive->car_heading();
        gr::Vec3 cam = opt.camera ? gr::Vec3{(*opt.camera)[0], (*opt.camera)[1], (*opt.camera)[2]} : car_pos - car_fwd * 7.0f + gr::Vec3{0, 2.5f, 0};
        const gr::Vec3 target = opt.look_at ? gr::Vec3{(*opt.look_at)[0], (*opt.look_at)[1], (*opt.look_at)[2]} : car_pos + gr::Vec3{0, 0.8f, 0};
        const gr::Vec3 d0 = gr::normalize(target - cam);
        float yaw = std::atan2(d0.x, d0.z), pitch = std::asin(std::clamp(d0.y, -1.0f, 1.0f));
        bool looking = false;
        struct View {
            std::string name;
            gr::Vec3 at;
            float yaw, pitch;
        };
        std::vector<View> sweep;
        constexpr int kSweepFrames = 8; // drawn at each, so what is drawn over several frames (the reflection) is there
        if (!opt.sweep.empty()) {
            std::ifstream in(opt.sweep);
            for (View v; in >> v.name >> v.at.x >> v.at.y >> v.at.z >> v.yaw >> v.pitch;) sweep.push_back(v);
            if (sweep.empty()) std::fprintf(stderr, "no views in %s\n", opt.sweep.c_str()), status = 1;
            camera = Free;
        }
        Uint64 last = SDL_GetTicksNS();
        double fps_time = 0;
        int fps_frames = 0;

        render::Views last_views;
        gr::Mat4 last_car; // the driver's eyes then (or the camera's frame, out of the car)
        bool have_last_views = false;
        std::unique_ptr<render::TemporalAA> taa;
        const auto make_taa = [&] {
            taa.reset();
            if (opt.taa && opt.shot_motion.empty()) taa = std::make_unique<render::TemporalAA>(*gpu, gr::GpuContext::kColorFormat, false, 1);
            if (taa && !taa->valid()) taa.reset();
        };
        make_taa();
        int resets_seen = drive->resets();
        Camera last_camera = camera;
        // The pause screen (docs/PAUSE.md), made when it first shows. What it asks for is done between frames.
        std::unique_ptr<ui::PauseView> pause;
        bool paused = false, quit = false, resample = false, reflect_again = false;
        bool ended = false;    // a race's results over black, the drive stopped (with no launcher to go to)
        int results_for = -1;  // the drive's resets() when they were shown (once a race)
        const auto keep_settings = [&] {
            if (opt.settings.empty()) return;
            gt3r::host_make_dir(user_data_folder());
            if (!launcher::write_settings(opt.settings, player_settings(opt))) std::fprintf(stderr, "%s cannot be written\n", opt.settings.c_str());
        };
        const auto resume = [&] { paused = ended = false, drive->pause_sound(false); };
        const auto open_pause = [&](bool over = false) { // over: a race's results
            if (!pause) {
                ui::PauseView::Actions a;
                a.resume = resume;
                a.to_start = [&] { drive->reset(), input.forward(), resume(); };
                a.restart = [&] { drive->new_session(), input.forward(), resume(); };
                a.exit = [&] { quit = true; };
                a.change = [&](const launcher::PlayerSettings& to) {
                    const launcher::PlayerSettings from = player_settings(opt);
                    use_settings(opt, to);
                    if (to.in_car != from.in_car || camera == Free) camera = to.in_car ? InCar : Chase;
                    if (to.msaa != from.msaa || to.taa != from.taa) resample = true;
                    if (to.reflections != from.reflections) reflect_again = true;
                    if (to.enhanced_lighting != from.enhanced_lighting || to.filmic != from.filmic) { // (the drive's beams as they are now)
                        light::Look look = drive->look();
                        if (to.enhanced_lighting != from.enhanced_lighting) look.set_lighting(to.enhanced_lighting);
                        look.filmic = to.filmic;
                        drive->set_look(look), opt.look = look;
                    }
                    input.set_manual(opt.manual), drive->set_aids(opt.aids); // (from now: a gear the player chose is kept)
                    if (to.stick_assist != from.stick_assist) drive->set_stick_assist(to.stick_assist);
                    keep_settings();
                };
                // Free roam's Weather and Traffic tabs: the drive's from the next frame (this drive's alone: the launcher's
                // session has its own, and its Vanilla | Enhanced, which is not offered here).
                a.rain = [&](float intensity) { drive->set_made_rain(intensity); };
                a.clouds = [&](float cover) { drive->set_made_cover(cover); };
                a.fog_km = [&](float km) { drive->set_fog_km(km); };
                a.wind = [&](float kmh) { drive->set_wind(kmh); };
                a.storm = [&](float strength) { drive->set_storm(strength); };
                a.hours = [&](float hours) { drive->set_hours(hours); };
                a.time_speed = [&](int speed) { drive->set_time_speed(speed); };
                a.density = [&](const std::string& density) { drive->set_traffic_density(density); };
                pause = ui::PauseView::create(r, {false, false, drive->session().car, drive->session().track, drive->session().kind == "race",
                                                  roam_weather(*drive), roam_traffic(*drive), pause_online(*drive)}, std::move(a));
            }
            if (!pause) {
                quit = true; // (Esc still leaves)
                return;
            }
            looking = false;
            if (const auto w = roam_weather(*drive)) pause->weather(*w); // (the clock moved on since)
            if (const auto o = pause_online(*drive)) pause->online(*o);
            pause->open(drive->timer(), player_settings(opt));
            paused = true, ended = over;
            drive->pause_sound(true);
            if (over) pause->race(drive->race_final()), pause->show(ui::PauseView::Screen::Results);
        };
        for (int frame = 0; status == 0; ++frame) {
            for (SDL_Event e; SDL_PollEvent(&e);) {
                const bool start = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_START;
                if (e.type == SDL_EVENT_QUIT) quit = true;
                else if (paused && e.type != SDL_EVENT_GAMEPAD_ADDED && e.type != SDL_EVENT_GAMEPAD_REMOVED) {
                    int ww = 0, pw = 0;
                    SDL_GetWindowSize(window, &ww, nullptr), SDL_GetCurrentRenderOutputSize(r, &pw, nullptr);
                    if (start && pause->screen() != ui::PauseView::Screen::Results) resume();
                    else pause->event(e, ww > 0 ? float(pw) / float(ww) : 1.0f);
                    continue;
                } else if (start || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !e.key.repeat)) {
                    if (physics) open_pause();
                    else if (!start) quit = true;
                    continue;
                } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_C && drive->has_car()) {
                    camera = camera == Chase ? InCar : camera == InCar ? Free : Chase;
                    if (camera != Free) opt.cockpit = camera == InCar, keep_settings();
                }
                else if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_LEFTBRACKET || e.key.key == SDLK_RIGHTBRACKET)) {
                    // The time of day half an hour back or on (the light follows).
                    drive->set_hours(drive->hours() + (e.key.key == SDLK_RIGHTBRACKET ? 0.5 : -0.5));
                    std::printf("time %d:%02d\n", int(drive->hours()), int(std::fmod(drive->hours(), 1.0) * 60));
                } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_BACKSLASH && !e.key.repeat) {
                    // The clock's pace: still, 60x, 600x, 3600x and still again.
                    const double s = drive->time_speed();
                    drive->set_time_speed(s <= 0 ? 60 : s < 600 ? 600 : s < 3600 ? 3600 : 0);
                    std::printf("the clock at %gx\n", drive->time_speed());
                }
                else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) looking = true;
                else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) looking = false;
                else if (e.type == SDL_EVENT_MOUSE_MOTION && looking) {
                    yaw -= e.motion.xrel * 0.004f;
                    pitch = std::clamp(pitch - e.motion.yrel * 0.004f, -1.5f, 1.5f);
                }
                if (const DriveInput::Action a = input.event(e); a == DriveInput::Reset) drive->reset();
                else if (a == DriveInput::Headlamps) std::printf("headlamps %s\n", light::Look::name_of(drive->switch_headlamps()));
                else if (a == DriveInput::Wipers) drive->set_wipers(light::next_wipers(drive->wipers())), std::printf("wipers %s\n", light::name_of(drive->wipers()));
            }
            if (quit) break;
            const Uint64 now = SDL_GetTicksNS();
            const float dt = float(double(now - last) * 1e-9);
            last = now;
            fps_time += dt, ++fps_frames;
            if (fps_time > 2.0) {
                std::printf("%.1f fps\n", fps_frames / fps_time);
                if (const TrackStream* ts = drive->stream()) {
                    const TrackStream::Stats st = ts->stats();
                    std::printf("stream: %zu cells (%zu drawn, %zu reading, %zu near still to draw), %zu pictures (%zu on the GPU), %.0f MB\n",
                                st.cells, st.drawn, st.reading, st.near_missing, st.pictures, st.pictures_held, st.gpu_mb);
                }
                fps_time = 0, fps_frames = 0;
            }
            if (!sweep.empty()) {
                const View& v = sweep[size_t(frame / kSweepFrames)];
                cam = v.at, yaw = v.yaw, pitch = v.pitch;
                if (frame % kSweepFrames == 0) drive->settle_at(cam, render::lod_scale_for(opt.fov > 0 ? opt.fov : 54.4f));
            }
            if (camera == Free && opt.camera_to) {
                const gr::Vec3 to{(*opt.camera_to)[0], (*opt.camera_to)[1], (*opt.camera_to)[2]}, way = to - cam;
                const float left = gr::length(way), step = opt.camera_speed * (opt.shot.empty() ? dt : 1.0f / 60.0f);
                if (left > 1e-3f) {
                    cam = left <= step ? to : cam + way * (step / left);
                    yaw = std::atan2(way.x, way.z) - opt.head_yaw * 3.14159265f / 180.0f, pitch = -0.08f;
                }
            }
            const gr::Vec3 fwd{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
            if (camera == Free && !paused) {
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
            // The car: the inputs (the arrows drive unless the camera is free), the physics over this frame's time
            // (a fixed frame for shots).
            if (!opt.pause.empty() && frame == std::max(opt.shot_frame - 4, 0) && physics) {
                open_pause();
                if (pause && opt.pause == "results") pause->show(ui::PauseView::Screen::Results);
                else if (pause && (opt.pause == "weather" || opt.pause == "traffic")) pause->show(ui::PauseView::Screen::Session, opt.pause);
                else if (pause && opt.pause != "session") pause->show(ui::PauseView::Screen::Settings, opt.pause);
            }
            // A race over (the player past the flag a while, the view faded): its results in the launcher's window, the
            // drive left; without a launcher, over black.
            if (physics && !paused && drive->race_over() && results_for != drive->resets()) {
                results_for = drive->resets();
                if (launched()) {
                    if (!keep_race_results({drive->session().car, drive->session().track, drive->race_final()}))
                        std::fprintf(stderr, "the race's results cannot be kept for the launcher\n");
                    break;
                }
                open_pause(true);
            }
            // Online the world goes on under the menu (the others drive, the links must be kept): ours coasts to a stop.
            if (drive->back_to_lobby()) break; // (the host ended the drive: back to the launcher's lobby)
            if (physics && (!paused || drive->online())) {
                sim::Controls c = held(input.controls(dt, camera != Free));
                if (paused) c = {}, c.brake = 0.5;
                if (opt.steer_rate != 0) c.steer = std::clamp(opt.steer + opt.steer_rate * frame / 60.0, -1.0, 1.0);
                // (a picture's drive by frames of 1/60 s, unless in a multiplayer session, whose cars go by its clock)
                const bool by_clock = opt.shot.empty() || opt.multiplayer.on();
                drive->advance(c, by_clock ? std::min(double(dt), 0.1) : 1.0 / 60, opt.steer == 0 && opt.steer_rate == 0);
                if (frame % 30 == 0) SDL_SetWindowTitle(window, ("open-ac  " + drive->status_line() + "  " + drive->lap_line()).c_str());
            }
            // The chase camera: behind and above the car, eased toward its place.
            {
                const gr::Vec3 body_pos = drive->car_position(), body_fwd = drive->car_heading();
                const gr::Vec3 want_eye = body_pos - body_fwd * 6.0f + gr::Vec3{0, 2.0f, 0};
                const gr::Vec3 want_look = body_pos + gr::Vec3{0, 0.6f, 0};
                const float step = opt.shot.empty() ? dt : 1.0f / 60; // (a shot's frames each 1/60 s, as its physics)
                const float ease = chase_set ? std::min(1.0f, step * 6.0f) : 1.0f;
                chase_eye = chase_eye + (want_eye - chase_eye) * ease;
                chase_look = chase_look + (want_look - chase_look) * ease;
                chase_set = true;
            }

            int out_w = 0, out_h = 0; // the window; w x h: the frame drawn
            SDL_GetCurrentRenderOutputSize(r, &out_w, &out_h);
            if (out_w <= 0 || out_h <= 0) continue;
            // Another antialiasing from the pause screen: the targets again, and the renderer for other samples.
            if (resample) {
                resample = false;
                SDL_WaitForGPUIdle(device);
                release_targets(), made = {};
                make_taa();
                if (const SDL_GPUSampleCount wanted = samples_of(opt.msaa); wanted != samples) {
                    samples = wanted;
                    make_renderer();
                    if (!fr.valid()) {
                        std::fprintf(stderr, "the renderer with %d samples: %s\n", opt.msaa, SDL_GetError());
                        status = 1;
                        break;
                    }
                    fr.set_clouds(drive->clouds());
                }
                have_last_views = false;
            }
            if (reflect_again) reflect_again = false, fr.set_reflection({opt.reflection_size, opt.reflection_faces, opt.reflection_proxy});
            fr.set_grass(opt.grass);
            const render::FrameSize size = render::frame_size(out_w, out_h, opt.render_scale, taa != nullptr, 16384, 16384);
            const int w = size.w, h = size.h;
            if (size != made) {
                release_targets();
                frame_tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, size.shown_w, size.shown_h);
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
                made = size;
            }
            SDL_GPUTexture* resolve = static_cast<SDL_GPUTexture*>(
                SDL_GetPointerProperty(SDL_GetTextureProperties(frame_tex), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
            if (!resolve || !depth) {
                std::fprintf(stderr, "no frame targets: %s\n", SDL_GetError());
                status = 1;
                break;
            }
            render::Views views;
            gr::Mat4 carrier = drive->eyes(); // what carries the eyes (space warp's motion: what moves with them)
            const float aspect = float(out_w) / float(out_h); // (the drawn size is rounded)
            const float near_plane = camera == InCar ? 0.03f : 0.1f;
            if (camera == InCar) {
                // The driver's eyes, looking ahead along the car, tipped by the car's on-board pitch.
                const gr::Mat4 eyes = drive->eyes() * gr::rotate_y(-opt.head_yaw * 3.14159265f / 180.0f) * gr::rotate_x(-drive->onboard_pitch());
                const gr::Vec3 e = eyes.transform_point({0, 0, 0});
                const gr::Vec3 ahead = eyes.transform_point({0, 0, 1}), up = eyes.transform_point({0, 1, 0}) - e;
                const float fov = opt.fov > 0 ? opt.fov * 3.14159265f / 180.0f : 1.0f;
                views.view_proj[0] = gr::perspective(fov, aspect, near_plane, render::kFarPlane) * gr::look_at(e, ahead, up);
                views.eye[0] = e;
                views.lod_scale = render::lod_scale_for(fov * 180.0f / 3.14159265f), views.lod_nearest = opt.draw_nearest && !drive->stream();
                // Heard from the eyes (their x is the car's left).
                drive->update_sound({e, gr::normalize(e - eyes.transform_point({1, 0, 0})), gr::normalize(ahead - e)}, true);
                drive->set_view_ahead(gr::normalize(ahead - e));
            } else {
                const gr::Vec3 eye = camera == Chase ? chase_eye : cam;
                const gr::Vec3 look = camera == Chase ? chase_look : cam + fwd;
                const float fov = opt.fov > 0 ? opt.fov * 3.14159265f / 180.0f : 0.95f;
                views.view_proj[0] = gr::perspective(fov, aspect, near_plane, render::kFarPlane) * gr::look_at(eye, look, {0, 1, 0});
                views.eye[0] = eye;
                views.lod_scale = render::lod_scale_for(fov * 180.0f / 3.14159265f), views.lod_nearest = opt.draw_nearest && !drive->stream();
                carrier = gr::inverse(gr::look_at(eye, look, {0, 1, 0}));
                drive->update_sound({eye, gr::normalize(gr::cross(look - eye, {0, 1, 0})), gr::normalize(look - eye)}, false);
                drive->set_view_ahead(gr::normalize(look - eye));
            }
            drive->set_view_height(out_h);
            drive->look_from(views.eye[0], views.lod_scale);
            drive->draw_cover(fr);
            if (gr::Vec3 lo, hi; drive->take_world_change(lo, hi)) fr.world_changed(lo, hi);
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            render::ForwardRenderer::Stats stats;
            fr.upload_lights(cmd, drive->lighting(), views);
            fr.update_clouds(cmd, drive->lighting(), views);
            fr.draw_shadows(cmd, drive->items(), views, drive->lighting(), &stats);
            fr.draw_puddles(cmd, drive->items(), views, drive->lighting());
            fr.draw_reflection(cmd, drive->items(), views, drive->lighting(), &stats);
            render::Mirror mirror = drive->mirror();
            mirror.perspective = opt.mirror_perspective;
            const render::TemporalOptions taa_options{opt.taa_blend, opt.taa_clamp, opt.taa_spread >= 0 ? opt.taa_spread : color_ms && !size.enlarged() ? 0.5f : 1.0f,
                                                      render::enlarged_bias(opt.texture_bias, size.w, size.shown_w), opt.taa_sharp, opt.taa_car, opt.taa_mirrors};
            render::TemporalOptions mirror_taa = taa_options; // (their pictures' size is their own)
            mirror_taa.texture_bias = opt.texture_bias;
            mirror.samples = opt.mirror_msaa;
            mirror.temporal = taa && opt.taa_mirrors ? &mirror_taa : nullptr;
            fr.draw_mirror(cmd, drive->items(), drive->has_car() && opt.mirrors ? &mirror : nullptr, views, drive->lighting(), &stats);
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
            // Temporal antialiasing: drawn a part of a pixel off into its own texture, then blended into the last frames.
            SDL_GPUTexture* temporal = taa ? taa->color(w, h, size.shown_w, size.shown_h) : nullptr;
            if (temporal) fr.mark_moving(views, taa_options.texture_bias, taa_options.moving);
            else fr.mark_moving_off();
            if (temporal) (color_ms ? ct.resolve_texture : ct.texture) = temporal;
            SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &depth_target);
            if (pass) {
                fr.draw(cmd, pass, drive->items(), temporal ? taa->jittered(views, w, h, taa_options) : views, drive->lighting(), &stats);
                SDL_EndGPURenderPass(pass);
                fr.meter_eye(cmd, temporal ? temporal : resolve, w, h, views, drive->lighting());
            }
            if (temporal) {
                if (drive->resets() != resets_seen || camera != last_camera) taa->restart();
                resets_seen = drive->resets(), last_camera = camera;
                SDL_GPUTexture* motion = nullptr;
                if (!taa->has_history()) {
                    fr.restart_motion(drive->items());
                } else if (SDL_GPURenderPass* mp = fr.begin_motion_edges(cmd, (size.shown_w + 4) / 5, (size.shown_h + 4) / 5, 1, depth_format)) {
                    fr.draw_motion(cmd, mp, drive->items(), views, last_views, gr::Mat4{}, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT,
                                   depth_format, 1.0f);
                    fr.end_motion(mp);
                    motion = fr.motion_texture();
                }
                if (!taa->resolve(cmd, motion, views, last_views, resolve, taa_options))
                    std::fprintf(stderr, "temporal antialiasing: %s\n", SDL_GetError());
            }
            if (opt.shot_motion.empty() || !have_last_views) SDL_SubmitGPUCommandBuffer(cmd);
            else {
                render::ForwardRenderer::MotionEdges edges{opt.motion_margin, opt.motion_reach, near_plane, opt.motion_limit, views, last_views,
                                                           last_car * gr::inverse(carrier), 1.0f, opt.shot_motion.ends_with(".f32")};
                edges.slower = !opt.motion_near_only;
                if (!write_motion(device, cmd, fr, drive->items(), views, last_views, w, h, depth_format, opt.motion_edges ? &edges : nullptr,
                                  !opt.shot.empty() && frame >= opt.shot_frame ? opt.shot_motion : std::string()))
                    status = 1;
            }
            last_views = views, have_last_views = true, last_car = carrier;
            if (frame == 0 || (!opt.shot.empty() && frame == opt.shot_frame))
                std::printf("frame %d: %d meshes, %d draws, %d culled, %.3fM triangles; shadows %d draws, %d culled, %.3fM triangles; "
                            "mirrors %d draws, %.3fM triangles\n",
                            frame, stats.meshes, stats.draws, stats.culled, stats.triangles / 1e6, stats.shadow_draws, stats.shadow_culled,
                            stats.shadow_triangles / 1e6, stats.mirror_draws, stats.mirror_triangles / 1e6);

            SDL_SetRenderTarget(r, nullptr);
            SDL_RenderTexture(r, frame_tex, nullptr, nullptr);
            if (ended) { // (black under them)
                SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
                SDL_RenderClear(r);
            }
            if (paused) {
                pause->render(out_w, out_h);
            } else if (opt.hud) {
                int ow = 0, oh = 0;
                SDL_GetCurrentRenderOutputSize(r, &ow, &oh);
                if (!hud_tried)
                    hud_tried = true, hud = ui::HudHost::for_player(r, hud::Target::Desktop, user_data_folder() + "/hud",
                                                                    opt.hud_check ? "openac.check" : "openac.essentials");
                if (hud) hud->update(drive->hud_values()), hud->render(ow, oh);
            }
            if (const float fade = drive->race_fade(); fade > 0 && !paused) { // a race's end, over all of it
                SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(r, 0, 0, 0, Uint8(std::lround(255 * fade)));
                SDL_RenderFillRect(r, nullptr);
                SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
            }
            const bool swept = !sweep.empty() && frame % kSweepFrames == kSweepFrames - 1;
            if (swept || (sweep.empty() && !opt.shot.empty() && frame == opt.shot_frame)) {
                const auto m = [](long long t) { return double(t) / 1e6; };
                std::printf("%s: %.3fM triangles in %d draws; by distance (300 m, 1 km, 3 km, farther) %.3f %.3f %.3f %.3fM; "
                            "by size (0.1, 0.4, 1.6 degrees, more) %.3f %.3f %.3f %.3fM\n",
                            swept ? sweep[size_t(frame / kSweepFrames)].name.c_str() : "shot", m(stats.triangles), stats.draws,
                            m(stats.by_distance[0]), m(stats.by_distance[1]), m(stats.by_distance[2]), m(stats.by_distance[3]),
                            m(stats.by_size[0]), m(stats.by_size[1]), m(stats.by_size[2]), m(stats.by_size[3]));
                if (const light::Exposure& e = drive->exposure(); e.met())
                    std::printf("exposure at the picture: the light %s %.2f, its darker half %.2f, %+.2f stops (%+.2f by that half)\n", drive->exposure_by_eyes() ? "the eyes see" : "ahead",
                                double(e.light()), double(e.shade()), double(e.stops()), double(e.shade_stops()));
            }
            if (sweep.empty() ? !opt.shot.empty() && frame >= opt.shot_frame : swept) {
                std::string path = swept ? opt.shot + "/" + sweep[size_t(frame / kSweepFrames)].name + ".png" : opt.shot;
                SDL_Surface* s = SDL_RenderReadPixels(r, nullptr);
                SDL_Surface* rgba = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888) : nullptr;
                bool ok = false;
                if (rgba) {
                    std::vector<gt3r::u32> px(size_t(rgba->w) * size_t(rgba->h));
                    for (int y = 0; y < rgba->h; ++y)
                        SDL_memcpy(px.data() + size_t(y) * size_t(rgba->w), static_cast<const Uint8*>(rgba->pixels) + size_t(y) * size_t(rgba->pitch),
                                   size_t(rgba->w) * 4);
                    // Opaque, as the window shows it: the target's alpha holds alpha-tested edges' cover, which a
                    // picture viewer would show over its own background.
                    for (gt3r::u32& p : px) p |= 0xFF000000u;
                    if (opt.shot_count > 1 && !swept) {
                        const size_t dot = opt.shot.rfind('.');
                        path = opt.shot.substr(0, dot) + "_" + std::to_string(frame) + (dot == std::string::npos ? "" : opt.shot.substr(dot));
                    }
                    ok = gt3r::write_host_file(path, gt3r::encode_png(gt3r::u32(rgba->w), gt3r::u32(rgba->h), px));
                }
                if (s) SDL_DestroySurface(s);
                if (rgba) SDL_DestroySurface(rgba);
                std::printf(ok ? "written %s\n" : "cannot write %s\n", path.c_str());
                status = ok ? 0 : 1;
                if (!ok || (swept ? size_t(frame / kSweepFrames) + 1 == sweep.size() : frame >= opt.shot_frame + opt.shot_count - 1)) {
                    SDL_RenderPresent(r);
                    break;
                }
            }
            SDL_RenderPresent(r);
            if (frame == 0) tell_launcher("ready");
            gpu->frame_presented();
        }
        SDL_WaitForGPUIdle(device);
        pause.reset(), hud.reset();
        if (physics) std::printf("%s  %s\n", drive->status_line().c_str(), drive->lap_line().c_str());
        release_targets();
        drive->release_gpu();
    }
    gpu.reset();
    drive->stop_sound();
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}

} // namespace openac::app
