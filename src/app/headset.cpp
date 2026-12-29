#include "headset.h"
#include "openac/launcher/session.h"

#include "openac/sound/car_sound.h"
#include "openac/base/user_data.h"
#include "openac/ui/hud_host.h"
#include "openac/ui/pause_view.h"
#include "openac/ui/rml.h"
#include "openac/formats/ac/picture.h"

#if GT3R_XR

#include "args_file.h"
#include "drive.h"
#include "launched.h"
#include "drive_input.h"
#include "headset_menu.h"
#include "loading_screen.h"
#include "pause_roam.h"
#include "controller_feel.h"
#include "controls_hints.h"
#include "session_picture.h"
#include "vibration.h"
#include "openac/render/dynamic_resolution.h"
#include "openac/render/gpu_timer.h"
#include "openac/render/forward.h"
#include "openac/render/surface.h"
#include "openac/render/temporal.h"

#include "base/file.h"
#include "base/log.h"
#include "formats/png_writer.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "render/math3d.h"
#include "xr/xr_session.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <exception>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

namespace openac::app {

namespace gr = gt3r::render;

namespace {

// An eye's render::Views::lod_scale by its vertical FOV (render::headset_lod_scale).
float eyes_lod_scale(const gt3r::xr::Eye& eye, bool streamed) {
    return render::headset_lod_scale((std::atan(eye.tan_up) - std::atan(eye.tan_down)) * 180.0f / 3.14159265f, streamed);
}

// The GPU's clock for the log, where the system lets an app read it (a Quest's); else empty.
std::string gpu_clock() {
    long hz = 0;
#if defined(SDL_PLATFORM_ANDROID)
    for (const char* path : {"/sys/class/kgsl/kgsl-3d0/gpuclk", "/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq"})
        if (std::FILE* f = hz > 0 ? nullptr : std::fopen(path, "r")) {
            if (std::fscanf(f, "%ld", &hz) != 1) hz = 0;
            std::fclose(f);
        }
#endif
    return hz > 0 ? ", at " + std::to_string(hz / 1000000) + " MHz" : "";
}

SDL_GPUSampleCount sample_count(int msaa) {
    return msaa >= 8 ? SDL_GPU_SAMPLECOUNT_8 : msaa >= 4 ? SDL_GPU_SAMPLECOUNT_4 : msaa >= 2 ? SDL_GPU_SAMPLECOUNT_2 : SDL_GPU_SAMPLECOUNT_1;
}

SDL_GPUTexture* array_texture(SDL_GPUDevice* device, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage,
                              SDL_GPUSampleCount samples, int w, int h) {
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ci.format = format;
    ci.usage = usage;
    ci.width = Uint32(w);
    ci.height = Uint32(h);
    ci.layer_count_or_depth = 2;
    ci.num_levels = 1;
    ci.sample_count = samples;
    return SDL_CreateGPUTexture(device, &ci);
}

// Both layers of `t` (w x h, 8-bit RGBA or BGRA) side by side as one PNG.
bool write_eyes(SDL_GPUDevice* device, SDL_GPUTexture* t, SDL_GPUTextureFormat format, int w, int h, const std::string& path) {
    SDL_GPUTransferBufferCreateInfo tb{};
    tb.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tb.size = Uint32(2 * w * h * 4);
    SDL_GPUTransferBuffer* buf = SDL_CreateGPUTransferBuffer(device, &tb);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    for (Uint32 layer = 0; layer < 2; ++layer) {
        SDL_GPUTextureRegion src{};
        src.texture = t;
        src.layer = layer;
        src.w = Uint32(w), src.h = Uint32(h), src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = buf;
        dst.offset = layer * Uint32(w * h * 4);
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
    }
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(device, true, &fence, 1);
    SDL_ReleaseGPUFence(device, fence);
    const auto* px = static_cast<const gt3r::u32*>(SDL_MapGPUTransferBuffer(device, buf, false));
    bool ok = px != nullptr;
    if (ok) {
        const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
        std::vector<gt3r::u32> out(size_t(2 * w * h));
        for (int layer = 0; layer < 2; ++layer)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    gt3r::u32 c = px[size_t(layer * w * h + y * w + x)];
                    if (bgra) c = (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16);
                    out[size_t(y * 2 * w + layer * w + x)] = c | 0xFF000000u;
                }
        SDL_UnmapGPUTransferBuffer(device, buf);
        ok = gt3r::write_host_file(path, gt3r::encode_png(gt3r::u32(2 * w), gt3r::u32(h), out));
    }
    SDL_ReleaseGPUTransferBuffer(device, buf);
    return ok;
}

// The 2D renderer's target as a PNG.
bool write_target(SDL_Renderer* r, const std::string& path) {
    SDL_Surface* read = SDL_RenderReadPixels(r, nullptr);
    SDL_Surface* rgba = read ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_ABGR8888) : nullptr;
    bool ok = false;
    if (rgba) {
        const size_t w = size_t(rgba->w), h = size_t(rgba->h);
        std::vector<gt3r::u32> px(w * h);
        for (size_t y = 0; y < h; ++y) SDL_memcpy(px.data() + y * w, static_cast<const Uint8*>(rgba->pixels) + y * size_t(rgba->pitch), w * 4);
        ok = gt3r::write_host_file(path, gt3r::encode_png(gt3r::u32(w), gt3r::u32(h), px));
    }
    SDL_DestroySurface(read), SDL_DestroySurface(rgba);
    return ok;
}

// The controls' hints' pictures (assets/hints, tools/controller-art.py), each a layer of the session's.
struct HintPictures {
    enum Name { LeftGrip, RightGrip, LeftTrigger, RightTrigger, RightShift, SteerWords, BrakeWords, ThrottleWords, ShiftWords, kCount };
    // Their size in the car: a controller about as wide as one (10 cm), the words as much smaller (the art's scale).
    static constexpr float kPixelsAMillimetre = 3.8f;
    std::array<int, kCount> id{};
    std::array<float, kCount> width{}, height{}; // each one's, m
    bool tried = false, ok = false;

    // Read and given to the session, once.
    bool load(gt3r::xr::Session& session) {
        if (tried) return ok;
        tried = true;
        static const char* files[kCount] = {"left-grip", "right-grip", "left-trigger", "right-trigger", "right-shift", "steer", "brake", "throttle", "shift"};
        for (int i = 0; i < kCount; ++i) {
            const SessionPicture p = session_picture(session, std::string("hints/") + files[i] + ".png");
            id[size_t(i)] = p.id;
            width[size_t(i)] = float(p.width) / kPixelsAMillimetre / 1000, height[size_t(i)] = float(p.height) / kPixelsAMillimetre / 1000;
            if (id[size_t(i)] < 0) return ok = false;
        }
        return ok = true;
    }
};

// A pose at `at` in the seated space whose picture (its +z) faces the eyes' middle, upright.
gt3r::xr::Pose facing_eyes(const gr::Vec3& at) {
    const gr::Vec3 z = gr::normalize(gr::Vec3{0, 0, 0} - at);
    gr::Vec3 x = gr::cross(gr::Vec3{0, 1, 0}, z);
    x = gr::length(x) > 1e-4f ? gr::normalize(x) : gr::Vec3{1, 0, 0};
    const gr::Vec3 y = gr::cross(z, x);
    // The rotation's quaternion from its columns x, y, z.
    gt3r::xr::Pose p;
    p.pos = at;
    const float t = x.x + y.y + z.z;
    if (t > 0) {
        const float s = std::sqrt(t + 1) * 2;
        p.qw = 0.25f * s, p.qx = (y.z - z.y) / s, p.qy = (z.x - x.z) / s, p.qz = (x.y - y.x) / s;
    } else if (x.x > y.y && x.x > z.z) {
        const float s = std::sqrt(1 + x.x - y.y - z.z) * 2;
        p.qw = (y.z - z.y) / s, p.qx = 0.25f * s, p.qy = (y.x + x.y) / s, p.qz = (z.x + x.z) / s;
    } else if (y.y > z.z) {
        const float s = std::sqrt(1 + y.y - x.x - z.z) * 2;
        p.qw = (z.x - x.z) / s, p.qx = (y.x + x.y) / s, p.qy = 0.25f * s, p.qz = (z.y + y.z) / s;
    } else {
        const float s = std::sqrt(1 + z.z - x.x - y.y) * 2;
        p.qw = (x.y - y.x) / s, p.qx = (z.x + x.z) / s, p.qy = (z.y + y.z) / s, p.qz = 0.25f * s;
    }
    return p;
}

// What a headset shows: the items each frame, lit, from a seated space placed in the world.
struct HeadsetScene {
    virtual ~HeadsetScene() = default;
    virtual bool upload(gr::GpuContext& gpu) = 0;
    virtual void release() = 0; // before the device goes
    virtual void event(const SDL_Event&, gt3r::xr::Session&) {}
    // Before the frame is drawn: `dt` seconds since the last.
    virtual void update(double dt, const gt3r::xr::Session& session) = 0;
    virtual const std::vector<render::ForwardRenderer::Item>& items() const = 0;
    virtual const render::Lighting& lighting() const = 0;
    virtual const render::Lighting& clouds_lighting() const { return lighting(); } // without its fades, which hide the clouds
    virtual const render::Clouds* clouds() const { return nullptr; }
    // Where the track's items changed since the last take (Drive::take_world_change).
    virtual bool take_world_change(gr::Vec3& /*lo*/, gr::Vec3& /*hi*/) { return false; }
    // Each frame, before the scene is drawn: what it draws with the renderer for itself (a drive's rain shelter).
    virtual void draw_own(render::ForwardRenderer&) {}
    // The mirrors' view this frame (render::ForwardRenderer::draw_mirror); none: the mirrors show no picture.
    virtual std::optional<render::Mirror> mirror() const { return std::nullopt; }
    virtual gr::Mat4 world_from_seated() const = 0;
    virtual float near_plane() const { return 0.05f; }
    virtual bool streamed() const { return false; } // its track is (render::headset_lod_scale)
    // Space warp's motion steady at near things' edges (render::ForwardRenderer::begin_motion_edges), this many
    // motion texels past their outline (0: not).
    virtual int steady_edges() const { return 0; }
    // Their reach: texels past the outline for each texel a frame of motion apart.
    virtual float edge_reach() const { return 0.4f; }
    // The farthest the scenery is moved past the car, motion texels a frame (0: any).
    virtual float edge_limit() const { return 0; }
    // Only near things' edges steady (HeadsetOptions::space_warp_near_only).
    virtual bool edge_near_only() const { return false; }
    // Space warp's vectors zero, its depth kept: the head's motion alone (HeadsetOptions::warp_head_only).
    virtual bool head_only_motion() const { return false; }
    // Temporal antialiasing's settings this frame (none: off); `taa_available`: run() says whether it can be drawn.
    virtual std::optional<render::TemporalOptions> temporal() const { return std::nullopt; }
    bool taa_available = false;
    bool gpu_anisotropy = true; // the GPU filters anisotropically (run() says)
    // How closed the fog it comes into view through still is as the loading screen leaves, 1..0: the hints wait for it.
    float opening = 0;
    // The eyes' samples from the next frame on (0: as the run began).
    virtual int msaa() const { return 0; }
    // TAA Auto: with TAA chosen, dynamic resolution may draw with 2x MSAA in its place (render/dynamic_resolution.h);
    // run() says whether it does now.
    virtual bool taa_auto() const { return false; }
    bool taa_auto_off = false;
    // The compositor's sharpening in TAA's place (HeadsetOptions::compositor_sharpen), only while the eyes are drawn smaller?
    virtual int compositor_sharpen() const { return 0; }
    virtual bool sharpen_by_size() const { return true; }
    // The reflection map's size and how often it is drawn (none: HeadsetOptions').
    virtual std::optional<render::ReflectionOptions> reflection() const { return std::nullopt; }
    // Its track drawn by our own draw distances (render::Views::lod_nearest)?
    virtual bool draw_nearest() const { return false; }
    // A track's grass and bushes drawn (render::ForwardRenderer::set_grass; none: HeadsetOptions').
    virtual std::optional<bool> grass() const { return std::nullopt; }
    // The moon's shadows by night (render::ShadowOptions::moon; none: HeadsetOptions').
    virtual std::optional<bool> moon_shadows() const { return std::nullopt; }
    virtual std::optional<bool> light_shadows() const { return std::nullopt; }
    // The world's pictures' anisotropic filtering, 1 (off) to 16 (gr::GpuContext::set_anisotropy; none: HeadsetOptions').
    virtual std::optional<int> anisotropy() const { return std::nullopt; }
    // The eyes drawn at so many times the session's size, a side.
    virtual float render_scale() const { return 1; }
    // Dynamic resolution, up to that size (render/dynamic_resolution.h); run() says whether it can be had, and the size drawn
    // now, of the headset's own.
    virtual bool dynamic_resolution() const { return false; }
    // With it and TAA: only the eyes' drawn part smaller, TAA enlarging it to the size chosen (render::part_of's upscale).
    virtual bool dynamic_upscale() const { return false; }
    virtual int dynamic_least() const { return 50; } // the least it goes to, percent of the size chosen
    virtual int dynamic_hold() const { return 0; } // above 0: held at so many percent of the size chosen, a side
                                                   // (for comparisons)
    bool dynamic_available = false;
    float dynamic_size = 0;
    // The eyes were put somewhere else at once since the last call (the car put back on its place): a camera cut.
    virtual bool cut() { return false; }
    // RmlUi's time on the panel since the last call (its Update and Render, CPU), for the log: "" when none.
    virtual std::string ui_timing() { return ""; }
    // For the lights' log line: the listing of the lights this frame (CPU, ms), and the look's switches.
    virtual double lights_ms() const { return 0; }
    virtual std::string look() const { return ""; }
    virtual std::string cars_shown() const { return ""; } // Drive::cars_shown
    virtual int lights_per_tile() const { return render::LightGrid::kPerTile; }
    virtual bool lights_low() const { return true; }
    virtual std::optional<bool> low_forms() const { return std::nullopt; } // (HeadsetOptions::low_forms; none: opt's)
    virtual std::optional<bool> specialized() const { return std::nullopt; } // (HeadsetOptions::specialized; none: opt's)
    virtual float lights_scale() const { return 1; }
    // The lights on the ground (HeadsetOptions::ground_lights, ground_show): the debug panel's choice.
    virtual bool ground_lights(bool given) const { return given; }
    virtual bool ground_show(bool given) const { return given; }
    // The lights at low resolution's finer grid (HeadsetOptions::lights_low_fine): the debug panel's choice.
    virtual void lights_fine(int (&grid)[2]) const { (void)grid; }
    // The player's car's placement, whose own lights move with it (render/forward.h set_lights_low_car): none, false.
    virtual bool car_placement(gt3r::render::Mat4&) const { return false; }
    std::string low_detail() const { // (for the log)
        char t[48];
        std::snprintf(t, sizeof t, ", at low resolution x%g", double(lights_scale()));
        return t;
    }
    // The panel over the eyes (the 2D renderer's target is the canvas, cleared; `frame` the frame's times, as last
    // measured; `dt` seconds since the last frame); false leaves it clear.
    virtual bool hud(SDL_Renderer*, int, int, const hud::FrameValues&, gt3r::xr::Session&, double) { return false; }
    // The right controller points at the panel (its trigger clicks there instead of driving).
    virtual bool pointing() const { return false; }
    // A new scene is ready to take this one's place: swap() then releases this one's GPU work and uploads the new
    // one's (the GPU idle; false when it cannot be).
    virtual bool swap_ready() { return false; }
    virtual bool swap(gr::GpuContext&) { return true; }
    // The headset's session is to start again (run() then returns kStartAgain).
    virtual bool start_again() const { return false; }
    virtual bool leave() const { return false; } // the drive is left: run() ends
};

constexpr int kStartAgain = 3;

// The model viewer: standing off the model's front corner, eyes 1.25 m up, facing its middle; copies in a grid behind.
struct ModelScene : HeadsetScene {
    const gt3r::scene::Model& model;
    int copies;
    std::unique_ptr<gr::GpuModel> gm;
    std::vector<render::ForwardRenderer::Item> list;
    render::Lighting light;
    gr::Mat4 seat;
    ModelScene(const gt3r::scene::Model& m, int n) : model(m), copies(std::max(n, 1)) {
        const gr::Vec3 lo{model.bounds_min[0], model.bounds_min[1], model.bounds_min[2]};
        const gr::Vec3 hi{model.bounds_max[0], model.bounds_max[1], model.bounds_max[2]};
        const gr::Vec3 mid = (lo + hi) * 0.5f;
        const gr::Vec3 stand{mid.x + 2.4f, lo.y + 1.25f, mid.z + 2.8f};
        seat = gr::translate(stand) * gr::rotate_y(std::atan2(-(mid.x - stand.x), -(mid.z - stand.z)));
    }
    bool upload(gr::GpuContext& gpu) override {
        gm = std::make_unique<gr::GpuModel>(gpu, model, gr::GpuModel::Layout::Joined);
        // Copies: a grid behind the first, 2.6 m apart sideways and 5.5 m back.
        for (int i = 0; i < copies; ++i)
            list.push_back({gm.get(), gr::translate({float(i % 5 - (i % 5 > 2 ? 5 : 0)) * 2.6f, 0, -float(i / 5) * 5.5f})});
        return gm->valid();
    }
    void release() override { list.clear(), gm.reset(); }
    void update(double, const gt3r::xr::Session&) override {}
    const std::vector<render::ForwardRenderer::Item>& items() const override { return list; }
    const render::Lighting& lighting() const override { return light; }
    gr::Mat4 world_from_seated() const override { return seat; }
};

// The HUD panel's middle below the eyes, m (xr::Settings::hud_drop): negative, above them. It is 0.84 m high, 1.3 m ahead:
// the HUD's top set (the lap's time) about 16 degrees above where they look ahead, clear of the road. The settings panel
// shows there too.
constexpr float kHudDrop = -0.03f;

#if defined(OPENAC_DEBUG_PANEL)
constexpr bool kDebugPanel = true;
#else
constexpr bool kDebugPanel = false;
#endif

// The drive from the driver's seat, and what pauses it: the pause screen (the left controller's menu button), and the debug
// panel opened from it.
struct DriveScene : HeadsetScene {
    std::unique_ptr<Drive> drive;
    DriveOptions current;
    const HeadsetOptions& opt;
    HeadsetOptions chosen; // the settings as the panel leaves them (HUD, debug HUD, mirrors, space warp, wheel, refresh, resolution)
    float eye_scale_now;   // the running session's
    DriveInput input;
    std::unique_ptr<ui::PauseView> pause; // made at its first showing, as the debug panel
    launcher::PlayerSettings shown;       // the settings as it has them
    bool pause_new = false;               // paused since the last frame: to open with what the lap is now
    bool recenter = false, settle = false; // asked for on it: done where the session is at hand
    std::unique_ptr<HeadsetMenu> menu; // made at its first showing (it needs the 2D renderer)
    std::unique_ptr<ui::HudHost> hud_host; // the HUD on the panel: the player's layout, else openac.essentials' (docs/HUD.md)
    bool hud_tried = false;
    std::unique_ptr<ui::HudHost> debug_host; // the debug HUD: openac.debug's numbers on the panel
    bool debug_tried = false;
    bool menu_open = false, debug_open = false; // paused; and by the debug panel, not the pause screen
    bool ended = false;    // the menu is a race's results over black, the drive stopped (with no launcher to go to)
    int results_for = -1;  // the drive's resets() when they were shown (once a race)
    bool again = false, leaving = false;
    double driven_for = 0; // HeadsetOptions::exit_after's
    // The debug panel's Play: the fades shown over the drive as it stays paused, s since (below 0: not), then the panel again.
    double playing = -1;
    bool play_exit = false, play_entrance = false;
    bool fading() const { return exiting >= 0 || playing >= 0; }
    bool panel_hidden() const { return fading() || opening > 0; } // the pause screen and the debug panel: until all is clear
    double exiting = -1; // s since the exit was asked for (below 0: not): the view fades to black, then the drive is left
    std::string status;
    // The drive the panel's Restart chose, read on its own thread while this one shows.
    std::thread loader;
    std::atomic<bool> loaded{false};
    std::unique_ptr<Drive> next;
    DriveOptions next_options;
    // The panel's vibration test: its settings, and the signal playing.
    HeadsetMenu::Live::Vibration vibration_settings;
    VibrationTest vibration;
    ControllerFeel controller_feel; // what the hands feel while driving (quiet while the vibration test plays)
    bool feel_quiet = false;
    feel::Steering steering = feel::Steering::Motion; // how the car is steered (the haptics' profile): the last driven with
    // The controls' hints beside the wheel (controls_hints.h): every drive with Always show controls tutorial, else until
    // seen through once; the gears' as well with a manual gearbox, until seen once with one.
    ControlsHints hints{opt.tutorial_always || !opt.tutorial_seen, current.manual && (opt.tutorial_always || !opt.shift_tutorial_seen)};
    HintPictures hint_pictures;
    bool hints_told = false;

    DriveScene(std::unique_ptr<Drive> d, const DriveOptions& o, const HeadsetOptions& h)
        : drive(std::move(d)), current(o), opt(h), chosen(h), eye_scale_now(h.eye_scale) {
#if defined(SDL_PLATFORM_ANDROID)
        const auto saved = read_lines(user_data_folder() + "/debug-vibration.txt");
        if (!saved.empty()) {
            auto v = vibration_settings; int struck = 0;
            if (std::sscanf(saved.front().c_str(), "%d,%d,%f,%f,%f,%f,%f,%d,%f,%d,%f",
                    &v.signal,&v.hands,&v.hz,&v.to_hz,&v.amplitude,&v.seconds,&v.cycles,&v.way,&v.sharpness,&struck,&v.ahead_ms)==11) {
                v.struck=bool(struck); vibration_settings=v;
            }
        }
#endif
        if (!opt.pause.empty()) open_pause();
    }
    ~DriveScene() override {
        if (loader.joinable()) loader.join();
    }
    bool loading() const { return loader.joinable(); }
    int resets_seen = 0;
    double ui_sum = 0, ui_max = 0;
    int ui_frames = 0;
    double lights_ms() const override { return drive->lights_ms(); }
    void draw_own(render::ForwardRenderer& fr) override { drive->draw_cover(fr); }
    int lights_per_tile() const override { return chosen.lights_per_tile; }
    bool lights_low() const override { return chosen.lights_low; }
    std::optional<bool> low_forms() const override { return chosen.low_forms; }
    std::optional<bool> specialized() const override { return chosen.specialized; }
    float lights_scale() const override { return chosen.lights_scale; }
    bool car_placement(gt3r::render::Mat4& at) const override { return at = drive->car_placement(), true; }
    bool ground_lights(bool) const override { return chosen.ground_lights; }
    bool ground_show(bool) const override { return chosen.ground_show; }
    void lights_fine(int (&grid)[2]) const override { grid[0] = chosen.lights_low_fine[0], grid[1] = chosen.lights_low_fine[1]; }
    std::string cars_shown() const override { return drive->cars_shown(); }
    std::string look() const override {
        const light::Look& l = drive->look();
        return std::string(l.name()) + (l.linear ? " linear" : "") + (l.csp_configs ? " csp" : "") + (l.headlamps == light::Look::Headlamps::Off ? "" : l.headlamps == light::Look::Headlamps::High ? " high-beams" : " headlamps");
    }
    std::string ui_timing() override {
        if (!ui_frames) return "";
        char line[96];
        std::snprintf(line, sizeof line, "HUD modules %.3f ms a frame (most %.3f)", ui_sum / ui_frames, ui_max);
        ui_sum = ui_max = 0, ui_frames = 0;
        return line;
    }
    bool cut() override {
        const bool c = drive->resets() != resets_seen;
        resets_seen = drive->resets();
        return c;
    }
    bool upload(gr::GpuContext& gpu) override {
        return drive->upload(gpu);
    }
    void release() override {
        drive->release_gpu();
        drive->stop_sound(), sound_started = false; // started again by the next update
        menu.reset(), pause.reset();
        hud_host.reset(), hud_tried = false, debug_host.reset(), debug_tried = false;
    }
    void event(const SDL_Event& e, gt3r::xr::Session& s) override {
        if (fading()) return;
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_START) {
            if (!menu_open) open_pause();
            else if (debug_open || !pause || pause->screen() != ui::PauseView::Screen::Results) close_menu();
            return;
        }
        // The screen's own inputs while it shows (pads still come and go).
        if (menu_open && e.type != SDL_EVENT_GAMEPAD_ADDED && e.type != SDL_EVENT_GAMEPAD_REMOVED) {
            if (pause && !debug_open && !pause_new && !panel_hidden()) pause->event(e), after_pause(s);
            return;
        }
        const DriveInput::Action a = input.event(e);
        if (a == DriveInput::Reset) drive->reset();
        if (a == DriveInput::Wipers) {
            drive->set_wipers(light::next_wipers(drive->wipers()));
            std::printf("wipers %s\n", light::name_of(drive->wipers()));
        }
        if (a == DriveInput::Headlamps) {
            const light::Look::Headlamps h = drive->switch_headlamps();
            current.look = drive->look(); // (kept for the next drive: the beams, not the lights switched off)
            std::printf("headlamps %s\n", light::Look::name_of(h));
        }
    }
    double field_told = 0; // s since the other cars' times were logged
    void update(double dt, const gt3r::xr::Session& session) override {
        // A race over (the player past the flag a while, the view faded): its results in the launcher's panel, out of
        // the headset's world; without a launcher, on the panel over black.
        if (!menu_open && !loading() && drive->race_over() && results_for != drive->resets()) {
            results_for = drive->resets();
            if (launched()) {
                if (!keep_race_results({drive->session().car, drive->session().track, drive->race_final()}))
                    SDL_Log("headset: the race's results cannot be kept for the launcher");
                leave_drive();
                return;
            }
            menu_open = pause_new = ended = true, debug_open = false;
        }
        // Online the host ended the drive: back to the launcher's lobby.
        if (!loading() && drive->back_to_lobby()) leave_drive();
        if (opt.exit_after >= 0 && exiting < 0 && opening <= 0 && (driven_for += dt) >= opt.exit_after) leave_drive();
        if (exiting >= 0 && (exiting += dt) >= Drive::kFadeTime + 0.05) left_drive(); // (black shown a frame or more)
        if (leaving) return;
        // Paused while the panel shows or a drive is read; online the world goes on under the menu (the others drive, the
        // links must be kept): ours coasts to a stop.
        if ((!menu_open || drive->online()) && !loading()) {
            // The controllers steer by the wheel, else by the left stick (through sim::PadSteering: docs/DRIVING.md).
            input.set_manual(current.manual);
            sim::Controls c = input.controls(dt, true);
            if (menu_open) c = {}, c.brake = 0.5;
            c.throttle = std::max(c.throttle, opt.throttle);
            if (opt.steer != 0) c.steer = opt.steer;
            // The hands on the motion wheel (or a held check's steering): the angle as it is.
            drive->advance(c, std::min(dt, 0.1), opt.steer == 0 && !session.wheel_held());
            ControlsHints::Input in; // (not under the menu: its brake is not the player's)
            if (!menu_open) in.grip[0] = session.grip(0), in.grip[1] = session.grip(1), in.wheel_held = session.wheel_held();
            if (!menu_open) in.brake = c.brake, in.throttle = c.throttle, in.shifted = c.shift != 0;
            if (opening <= 0 && exiting < 0) hints.update(in, dt);
            const bool seen = hints.basics_done() && !chosen.tutorial_seen, shift_seen = current.manual && hints.shift_done() && !chosen.shift_tutorial_seen;
            if (seen || shift_seen) { // (kept for the next drive)
                chosen.tutorial_seen |= seen, chosen.shift_tutorial_seen |= shift_seen;
                if (opt.remember) opt.remember(current, chosen);
            }
            if (field_told += dt; field_told >= 5 && drive->field_size() > 0) {
                const Drive::FieldTimes t = drive->take_field_times();
                SDL_Log("headset: %zu other cars: %.2f ms of physics a frame over all threads, %.2f ms waited for", drive->field_size(), t.work, t.waited);
                field_told = 0;
            }
        }
        float open = opening, close = exiting < 0 ? 0.0f : float(exiting / Drive::kFadeTime);
        if (playing >= 0) {
            // The panel gone a moment, then closed and held so, then (the entrance) held closed and opened; all clear a while
            // before the panel is back.
            constexpr double kBefore = 0.5, kHeld = 0.4, kAfter = 1.2;
            const double out = play_exit ? Drive::kFadeTime + kHeld : 0, all = out + (play_entrance ? kHeld + LoadingScreen::kOpen : 0);
            playing += dt;
            const double t = playing - kBefore;
            if (t >= all + kAfter) playing = -1;
            else if (t >= 0 && t < out) close = float(t / Drive::kFadeTime);
            else if (t >= 0 && t < all) open = 1 - float(std::max(t - out - kHeld, 0.0) / LoadingScreen::kOpen);
        }
        drive->set_fade_sky(chosen.fade_sky);
        drive->set_record_races(chosen.record_races);
        drive->set_fades(open, LoadingScreen::kFog, LoadingScreen::blue(open), close);
        // Seen and heard from between the eyes, the seated space's x to the right.
        const gr::Mat4 seat = world_from_seated();
        gr::Vec3 at = seat.transform_point({0, 0, 0}), right = seat.transform_point({1, 0, 0}) - at, ahead = seat.transform_point({0, 0, -1}) - at;
        if (session.eyes_valid()) {
            const gr::Mat4 l = seat * session.eye(0).pose.matrix(), r = seat * session.eye(1).pose.matrix();
            at = (l.transform_point({0, 0, 0}) + r.transform_point({0, 0, 0})) * 0.5f;
            right = l.transform_point({1, 0, 0}) - l.transform_point({0, 0, 0});
            ahead = l.transform_point({0, 0, -1}) - l.transform_point({0, 0, 0}); // (a view's ahead its -z)
        }
        drive->set_view_ahead(gr::normalize(ahead));
        if (session.eyes_valid()) drive->set_view_height(session.eye(0).height);
        drive->look_from(at, session.eyes_valid() ? eyes_lod_scale(session.eye(0), streamed()) : 1.0f);
        if (!opt.sound) return;
        if (!sound_started) sound_started = true, drive->start_sound();
        drive->pause_sound(menu_open || loading());
        drive->update_sound({at, gr::normalize(right), gr::normalize(ahead)}, true);
    }
    // The right controller's beam while the panel shows, over it (a layer of its own): to where it meets the panel, with a
    // dot there, else 2 m.
    void show_beam(gt3r::xr::Session& session) {
        if (!menu_open) return;
        gt3r::xr::Pose aim;
        const bool tracked = session.aim(1, aim);
        float u = 0, v = 0;
        bool pressed = false, on = tracked && session.pointer(u, v, pressed);
        if (opt.point) aim.pos = {0.2f, -0.35f, -0.35f}, u = (*opt.point)[0], v = (*opt.point)[1], on = true;
        else if (!tracked) return;
        gr::Vec3 to = aim.matrix().transform_point({0, 0, -2});
        if (on) {
            // Where it meets the panel (xr::Session's panel: `hud_drop` below the eyes, `hud_distance` ahead, tilted
            // to face them).
            const gt3r::xr::Settings& s = session.settings();
            const float w = s.hud_width, h = w * float(session.canvas_height()) / float(session.canvas_width());
            const float tilt = -std::atan2(s.hud_drop, s.hud_distance);
            to = gr::Vec3{0, -s.hud_drop, -s.hud_distance} + gr::Vec3{1, 0, 0} * ((u - 0.5f) * w) +
                 gr::Vec3{0, std::cos(tilt), std::sin(tilt)} * ((0.5f - v) * h);
        }
        session.show_pointer(aim.pos, to, on, {0.93f, 0.95f, 0.98f});
    }
    // The controls' hints, beside the car's steering wheel (its 10 and 2 o'clock): the controllers just outside its rim,
    // the line over it, each pedal's word over its controller's outer top (m from its middle: x to the right, y up, in
    // the wheel's own plane).
    void show_hints(gt3r::xr::Session& session) {
        if (opening > 0 || exiting >= 0 || !hints.showing() || !drive->has_car() || loading() || !hint_pictures.load(session)) return;
        gr::Vec3 centre{0, -0.3f, -0.45f}, ahead{0, 0, -1}; // (a car without a steering wheel: where one would be)
        float radius = 0.18f;
        if (const auto wheel = drive->steering_wheel()) {
            const gr::Mat4 seat_from_car = gr::inverse(world_from_seated()) * drive->car_placement();
            centre = seat_from_car.transform_point(wheel->centre);
            ahead = gr::normalize(seat_from_car.transform_point(wheel->centre + wheel->axis) - centre);
            radius = wheel->radius;
        }
        if (!hints_told) {
            hints_told = true;
            SDL_Log("headset: the controls' hints beside the wheel, %.0f cm across, its middle at %.2f, %.2f, %.2f m from the eyes%s",
                    double(radius) * 200, double(centre.x), double(centre.y), double(centre.z), drive->steering_wheel() ? "" : " (the car has none)");
        }
        gr::Vec3 up = gr::Vec3{0, 1, 0} - ahead * ahead.y; // (12 o'clock, in the wheel's plane)
        up = gr::length(up) > 1e-3f ? gr::normalize(up) : gr::Vec3{0, 1, 0};
        const gr::Vec3 right = gr::cross(ahead, up);
        const auto at = [&](float x, float y) { return centre + right * x + up * y - ahead * 0.03f; };
        const auto& w = hint_pictures.width;
        const auto& h = hint_pictures.height;
        const auto show = [&](HintPictures::Name n, float x, float y, float alpha) {
            if (alpha > 0) session.show_picture(hint_pictures.id[n], facing_eyes(at(x, y)), w[n], alpha);
        };
        const ControlsHints::Shown& s = hints.shown();
        const float cw = w[HintPictures::LeftGrip], ch = h[HintPictures::LeftGrip];
        const float cx = 0.91f * radius + 0.008f + cw / 2, cy = 0.42f * radius; // (outside the rim where 2 o'clock's hand is)
        show(HintPictures::SteerWords, 0, radius + 0.02f + h[HintPictures::SteerWords] / 2, s.steer_line);
        show(HintPictures::LeftGrip, -cx, cy, s.steer[0]);
        show(HintPictures::RightGrip, cx, cy, s.steer[1]);
        show(HintPictures::LeftTrigger, -cx, cy, s.pedal[0]);
        show(HintPictures::RightTrigger, cx, cy, s.pedal[1]);
        // The words at the controllers' tops, outward ("from the open face": over the trigger's side).
        const float wy = cy + ch * 0.44f, wx = cx + cw * 0.11f;
        show(HintPictures::BrakeWords, -wx - w[HintPictures::BrakeWords] / 2, wy, s.pedal[0]);
        show(HintPictures::ThrottleWords, wx + w[HintPictures::ThrottleWords] / 2, wy, s.pedal[1]);
        // The gears' (manual): the right controller, B and A lit, the words over its outer top as Throttle, a little
        // further out (two lines: they reach down past its ring).
        show(HintPictures::RightShift, cx, cy, s.shift);
        show(HintPictures::ShiftWords, cx + cw * 0.34f + w[HintPictures::ShiftWords] / 2, wy, s.shift);
    }
    bool sound_started = false;
    const std::vector<render::ForwardRenderer::Item>& items() const override { return ended ? nothing : drive->items(); }
    const std::vector<render::ForwardRenderer::Item> nothing; // (a race's end: black)
    const render::Lighting& lighting() const override { return drive->lighting(); }
    const render::Lighting& clouds_lighting() const override { return drive->clouds_lighting(); }
    const render::Clouds* clouds() const override { return &drive->clouds(); }
    bool take_world_change(gr::Vec3& lo, gr::Vec3& hi) override { return drive->take_world_change(lo, hi); }
    std::optional<render::Mirror> mirror() const override {
        if (!chosen.mirrors || !drive->has_car() || ended) return std::nullopt;
        render::Mirror m = drive->mirror();
        m.perspective = chosen.mirror_perspective, m.stereo = chosen.mirror_stereo, m.samples = chosen.mirror_msaa;
        return m;
    }
    // The seated space (-z ahead, x right) at the eyes (z ahead, x to the car's left): turned half a turn.
    gr::Mat4 world_from_seated() const override { return drive->eyes() * gr::rotate_y(3.14159265f * (1 - opt.head_yaw / 180)); }
    float near_plane() const override { return 0.02f; }
    bool streamed() const override { return drive->stream() != nullptr; }
    int steady_edges() const override { return chosen.space_warp_edges ? std::clamp(chosen.space_warp_margin, 1, 8) : 0; }
    float edge_reach() const override { return chosen.space_warp_reach; }
    float edge_limit() const override { return chosen.space_warp_edges ? chosen.space_warp_limit : 0.0f; }
    bool head_only_motion() const override { return chosen.warp_head_only; }
    bool edge_near_only() const override { return chosen.space_warp_near_only; }
    std::optional<render::TemporalOptions> temporal() const override {
        if (!chosen.taa) return std::nullopt;
        return render::TemporalOptions{chosen.taa_blend, chosen.taa_clamp, chosen.taa_spread, chosen.texture_bias, chosen.taa_sharp, chosen.taa_car, chosen.taa_mirrors,
                                      chosen.taa_share_speed, chosen.taa_box_falloff, chosen.taa_clip,
                                      chosen.compositor_sharpen > 0 ? 0.0f : chosen.taa_sharpen, chosen.taa_sharpen_by_size};
    }
    int compositor_sharpen() const override { return chosen.compositor_sharpen; }
    bool sharpen_by_size() const override { return chosen.taa_sharpen_by_size; }
    int msaa() const override { return chosen.msaa; }
    bool taa_auto() const override { return chosen.taa && chosen.taa_auto; }
    std::optional<bool> grass() const override { return chosen.grass; }
    bool draw_nearest() const override { return chosen.draw_nearest && !streamed(); }
    std::optional<bool> moon_shadows() const override { return chosen.moon_shadows; }
    std::optional<bool> light_shadows() const override { return chosen.light_shadows; }
    std::optional<int> anisotropy() const override { return chosen.anisotropy; }
    std::optional<render::ReflectionOptions> reflection() const override {
        return render::ReflectionOptions{chosen.reflection_size, chosen.reflection_faces, chosen.reflection_proxy};
    }
    float render_scale() const override { return chosen.render_scale; }
    bool dynamic_resolution() const override { return chosen.dynamic_resolution; }
    bool dynamic_upscale() const override { return chosen.dynamic_upscale; }
    int dynamic_hold() const override { return chosen.dynamic_hold; }
    int dynamic_least() const override { return chosen.dynamic_least; }
    // Both grips held turn the controllers like the car's own wheel: `wheel_degrees` lock to lock is the car's full
    // lock, and the wheel in the car turns as far as the hands do.
    // At most the car's own turn (twice its STEER_LOCK): the hands' range is the car's.
    int wheel_turn() const {
        const int car = int(std::lround(2.0f * drive->steer_lock()));
        return car > 0 ? std::min(chosen.wheel_degrees, car) : chosen.wheel_degrees;
    }
    bool pointing() const override { return menu_open && !panel_hidden(); }
    bool start_again() const override { return again; }
    bool leave() const override { return leaving; }
    void open_pause() { menu_open = pause_new = true, debug_open = false; }
    void close_menu() {
        menu_open = debug_open = ended = false;
        if (opt.remember) opt.remember(current, chosen);
    }

    // Out of the drive, the view fading to black first unless it is (a race's end). From the pause menu the drive stays
    // paused under the fade.
    void leave_drive() {
        if (exiting >= 0) return;
        if (ended || drive->fade() >= 1) left_drive();
        else exiting = 0;
    }
    void left_drive() {
        close_menu();
        leaving = true;
        if (opt.leave) opt.leave();
    }
    void make_pause(SDL_Renderer* r) {
        ui::PauseView::Actions a;
        a.resume = [this] { close_menu(); };
        a.to_start = [this] { drive->reset(), input.forward(), close_menu(); };
        a.restart = [this] { drive->new_session(), input.forward(), close_menu(); };
        a.recenter = [this] { recenter = true; };
        a.debug = [this] { debug_open = true; };
        a.exit = [this] { leave_drive(); };
        a.reset_settings = [this](const std::string& key, const launcher::PlayerSettings& before) {
            if (key == "reset_assists") {
                current.aids = {}; current.manual = false; current.stick_assist = 50;
                current.custom_pad_steering = false; current.pad_steering = {};
                drive->set_aids(current.aids); drive->set_pad_steering({});
#if defined(SDL_PLATFORM_ANDROID)
                auto prefs = launcher::read_preferences(launcher::preferences_file());
                prefs.pad_by_car.erase(current.car.substr(current.car.find_last_of('/') + 1));
                launcher::write_preferences(launcher::preferences_file(), prefs);
#endif
                auto to = before; launcher::apply_assists(to, {});
                shown = to;
                if (opt.remember) opt.remember(current, chosen);
                return to;
            }
            reset_quest_section(chosen, key);
            auto to = player_settings(chosen);
            launcher::apply_assists(to, launcher::assists_of(before));
            if (key == "reset_view") {
                auto look = drive->look();
                const auto defaults = DriveOptions{}.look;
                look.set_lighting(defaults.lighting_on()); look.filmic = defaults.filmic;
                drive->set_look(look); current.look = look;
                auto levels = drive->light_levels();
                levels.exposure.curve = levels.exposure.night.curve = light::ExposureTuning::Curve::Set;
                drive->set_light_levels(levels); current.light_levels = levels;
            }
            to.enhanced_lighting = current.look.lighting_on(); to.filmic = current.look.filmic;
            shown = to; settle = true;
            if (opt.remember) opt.remember(current, chosen);
            return to;
        };
        a.change = [this](const launcher::PlayerSettings& to) {
            use_settings(chosen, shown, to);
            current.manual = to.manual, current.aids = to.aids, drive->set_aids(to.aids); // (kept with the drive's: remember)
            if (to.stick_assist != current.stick_assist) {
                current.stick_assist = to.stick_assist; current.custom_pad_steering = false; current.pad_steering = {};
                drive->set_pad_steering(sim::PadSteeringOptions::from_strength(to.stick_assist / 100.0, {}));
#if defined(SDL_PLATFORM_ANDROID)
                auto prefs = launcher::read_preferences(launcher::preferences_file());
                prefs.pad_by_car.erase(current.car.substr(current.car.find_last_of('/') + 1));
                launcher::write_preferences(launcher::preferences_file(), prefs);
#endif
            }
            if (to.enhanced_lighting != shown.enhanced_lighting || to.filmic != shown.filmic) { // (at once, and the next drive's: args.txt)
                light::Look look = drive->look();
                if (to.enhanced_lighting != shown.enhanced_lighting) look.set_lighting(to.enhanced_lighting);
                if (to.filmic != shown.filmic) { // (over a curve chosen in the debug panel)
                    look.filmic = to.filmic;
                    light::LightLevels levels = drive->light_levels();
                    levels.exposure.curve = levels.exposure.night.curve = light::ExposureTuning::Curve::Set;
                    drive->set_light_levels(levels), current.light_levels = levels;
                }
                drive->set_look(look), current.look = look;
            }
            shown = to, settle = true;
            if (opt.remember) opt.remember(current, chosen); // persist immediately, even if the app is force-closed
        };
        // The Weather tab: the drive's from the next frame, and kept for the next drive (args.txt, which the launcher reads
        // back): a rain as the launcher starts one (the road wet already), the cover as the sky has it (overcast in rain).
        const auto keep_sky = [this] {
            const float rain = drive->made_rain();
            if (rain > 0) current.rain.forced = light::RainState{rain, 1, rain};
            else current.rain.forced.reset();
            current.look.rain = drive->look().rain;
            const float cover = light::cover_with_rain(drive->made_cover(), rain);
            if (current.made) current.made->cover = cover;
            current.clouds.weather.coverage = cover;
        };
        a.rain = [this, keep_sky](float intensity) { drive->set_made_rain(intensity), keep_sky(); };
        a.clouds = [this, keep_sky](float cover) { drive->set_made_cover(cover), keep_sky(); };
        a.fog_km = [this](float km) { drive->set_fog_km(km), current.fog_km = km; };
        a.wind = [this](float kmh) { drive->set_wind(kmh), current.wind = kmh; };
        a.storm = [this](float strength) { drive->set_storm(strength), current.storm = strength; };
        a.hours = [this](float hours) { drive->set_hours(hours), current.hours = float(drive->hours()); };
        a.time_speed = [this](int speed) { drive->set_time_speed(speed), current.time_speed = float(speed); };
        // Vanilla | Enhanced: for the next drive alone (this one keeps its own): the game's weather by name with nothing
        // set over it, as the launcher starts one; or the Enhanced weather at this drive's settings (its defaults when this
        // drive has the game's).
        a.look = [this, keep_sky](const std::string& look) {
            current.rain.forced.reset(), current.fog_km.reset(), current.wind.reset(), current.storm.reset(), current.clouds.weather.coverage.reset();
            if (look == "vanilla") {
                use_weather_look(light::WeatherLook::Vanilla, current.look, current.clouds, current.rain, current.made);
                return;
            }
            if (drive->has_made_weather()) {
                keep_sky();
                current.fog_km = drive->fog_km(), current.wind = drive->wind(), current.storm = drive->storm();
            }
            use_weather_look(light::WeatherLook::Enhanced, current.look, current.clouds, current.rain, current.made);
        };
        // Reset the pending weather atomically from the official launcher defaults.
        // A Vanilla drive cannot update procedural rain/cover; never read its
        // zero defaults back into the next (Enhanced) drive.
        a.reset_weather = [this] {
            const launcher::Session d;
            if (drive->has_made_weather()) {
                drive->set_made_rain(d.rain);
                drive->set_made_cover(d.clouds);
                drive->set_fog_km(d.fog_km);
                drive->set_storm(d.storm);
                drive->set_wind(d.wind);
            }
            drive->set_hours(float(d.time) / 60);
            drive->set_time_speed(d.time_speed);
            reset_pause_weather(current);
            if (opt.remember) opt.remember(current, chosen);
        };
        // The traffic's density: the drive's from now on (as far as its slots go), and the next drive's (off: none).
        a.density = [this, cars = current.traffic.cars](const std::string& density) {
            drive->set_traffic_density(density);
            current.traffic.density = density == "off" ? "normal" : density;
            current.traffic.cars = density == "off" ? 0 : cars;
        };
        // Weather and traffic controls must survive OS force-close too.
        const auto keep = [this] { if (opt.remember) opt.remember(current, chosen); };
        const auto wrap = [keep](auto call) { return [keep, call](auto value) { if (call) call(value); keep(); }; };
        a.rain = wrap(a.rain); a.clouds = wrap(a.clouds); a.fog_km = wrap(a.fog_km); a.wind = wrap(a.wind); a.storm = wrap(a.storm); a.hours = wrap(a.hours); a.time_speed = wrap(a.time_speed); a.look = wrap(a.look); a.density = wrap(a.density);
        pause = ui::PauseView::create(r, {true, kDebugPanel, drive->session().car, drive->session().track, drive->session().kind == "race",
                                          roam_weather(*drive), roam_traffic(*drive), pause_online(*drive)}, std::move(a));
    }
    // What the pause screen asked for, where the session is at hand.
    void after_pause(gt3r::xr::Session& session) {
        if (recenter) session.recenter();
        if (settle) use_in_session(session);
        recenter = settle = false;
    }
    // The chosen settings that are the session's own.
    void use_in_session(gt3r::xr::Session& session) {
        gt3r::xr::Settings s = session.settings();
        s.wheel_degrees = wheel_turn(), s.refresh_hz = chosen.refresh_hz, s.space_warp = chosen.space_warp, s.half_rate = chosen.half_rate;
        session.set_settings(s);
        drive->set_wheel_lock(0.5f * float(wheel_turn()));
    }
    void draw_pause(SDL_Renderer* r, int w, int h, gt3r::xr::Session& session) {
        if (!pause) make_pause(r), pause_new = true;
        if (!pause) { // (said why: the drive goes on)
            close_menu();
            return;
        }
        if (pause_new) {
            pause_new = false;
            shown = player_settings(chosen);
            shown.manual = current.manual, shown.aids = current.aids, shown.stick_assist = current.stick_assist, shown.enhanced_lighting = drive->look().lighting_on(), shown.filmic = drive->look().filmic;
            if (const auto w = roam_weather(*drive)) pause->weather(*w); // (the clock moved on since)
            if (const auto o = pause_online(*drive)) pause->online(*o);
            pause->open(drive->timer(), shown, steering == feel::Steering::Stick);
            if (ended) pause->race(drive->race_final()), pause->show(ui::PauseView::Screen::Results);
            if (!opt.pause.empty() && !pause_checked) {
                pause_checked = true;
                if (opt.pause == "results") pause->show(ui::PauseView::Screen::Results);
                else if (opt.pause == "debug" && kDebugPanel) debug_open = true; // (none in a release)
                else if (opt.pause == "weather" || opt.pause == "traffic") pause->show(ui::PauseView::Screen::Session, opt.pause); // (free roam's)
                else if (opt.pause != "session") pause->show(ui::PauseView::Screen::Settings, opt.pause);
            }
        }
        float u = 0, v = 0;
        bool pressed = false;
        const bool on = session.pointer(u, v, pressed);
        pause->pointer(on, u, v, pressed);
        after_pause(session);
        if (menu_open && !debug_open) pause->render(w, h), after_pause(session);
    }
    bool pause_checked = false; // HeadsetOptions::pause shown

    DriveOptions debug_next(const DriveOptions& selection) {
        DriveOptions d = selection;
        // The currently edited global debug rendering options always survive restart.
        d.light_levels = current.light_levels; d.rain.splash = current.rain.splash;
        d.rain.splash_reach = current.rain.splash_reach; d.other_cars.full_grid = current.other_cars.full_grid;
        if (d.car == current.car) {
            d.aids = current.aids; d.manual = current.manual; d.stick_assist = current.stick_assist;
            d.pad_steering = current.pad_steering; d.custom_pad_steering = current.custom_pad_steering;
        } else {
            const auto prefs = launcher::read_preferences(launcher::preferences_file());
            const auto id = d.car.substr(d.car.find_last_of('/') + 1);
            const auto a = launcher::car_assists(prefs, id);
            d.aids.traction_control=a.tc; d.aids.tc_level=a.tc_level; d.aids.stability=a.stability;
            d.aids.abs=a.abs; d.manual=a.manual; d.stick_assist=a.stick_assist;
            d.pad_steering={}; d.custom_pad_steering=false;
            if (const auto it=prefs.pad_by_car.find(id); it!=prefs.pad_by_car.end())
                d.custom_pad_steering=sim::read_pad_steering(it->second, d.pad_steering);
        }
        return d;
    }
    void start_loading(const DriveOptions& o) {
        next_options = debug_next(o);
        loaded = false;
        status = "Loading...";
        loader = std::thread([this] {
            try {
                next = Drive::load(next_options);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "the drive cannot be read: %s\n", e.what());
                next.reset();
            }
            loaded = true;
        });
    }
    bool swap_ready() override {
        if (!loader.joinable() || !loaded) return false;
        loader.join();
        if (next) return true;
        status = "That drive cannot be read (open-ac.log says why)";
        return false;
    }
    bool swap(gr::GpuContext& gpu) override {
        drive->release_gpu();
        drive->stop_sound(), sound_started = false;
        drive = std::move(next);
        current = next_options;
        drive->set_wheel_lock(0.5f * float(wheel_turn()));
        if (menu) menu->set_current(current);
        pause.reset(); // (it names the car and the track)
        status.clear();
        close_menu();
        return drive->upload(gpu);
    }

    bool hud(SDL_Renderer* r, int w, int h, const hud::FrameValues& frame, gt3r::xr::Session& session, double dt) override {
        vibration.update(session);
        if (vibration.playing()) {
            if (!feel_quiet) controller_feel.stop(session), feel_quiet = true;
        } else {
            feel_quiet = false;
            // The profile by how the car is steered: Motion's while the grips hold the wheel, Stick's otherwise (the
            // stick steers then); under the menu, the last driven with.
            const bool driving = !menu_open && !loading();
            if (driving) steering = session.wheel_held() ? feel::Steering::Motion : feel::Steering::Stick;
            const feel::HapticProfile& hp = chosen.haptics[steering];
            const bool held = session.wheel_held() && driving; // (the lock and the push: the motion wheel's alone)
            feel::WheelLockSettings lock;
            lock.strength = hp.lock_strength, lock.other_hand = chosen.other_hand;
            feel::SteeringPushSettings push;
            push.strength = hp.steer_push_strength, push.hz = chosen.steer_push_hz, push.other_hand = chosen.other_hand;
            push.car_level = hp.push_car_level, push.light = hp.push_light ? hp.push_light_strength : 0.0f;
            feel::TireCueSettings tires;
            tires.lockup = hp.lockup_cue, tires.spin = hp.spin_cue, tires.slide = hp.slide_cue;
            const sim::CarSim* car = drive ? drive->physics() : nullptr;
            ControllerFeel::Road road;
            ControllerFeel::Impacts impacts;
            if (car) {
                if (!drive->keeping_wheel_steps()) drive->keep_wheel_steps(true);
                road.steps = drive->take_wheel_steps(), road.step_rate = 1 / sim::CarSim::kStep;
                for (int i = 0; i < 2; ++i) {
                    const sim::WheelState& w = car->state().wheels[size_t(i)];
                    if (!w.contact || w.surface < 0 || !drive->ground()) continue;
                    const sim::Surface& surface = drive->ground()->surface(w.surface);
                    road.surface_gain[i] = surface.vibration_gain, road.surface_length[i] = surface.vibration_length;
                }
                const Drive::Hit hit = drive->take_hit();
                impacts.hit = float(hit.speed), impacts.hit_side = hit.side;
                const sim::CarState& s = car->state();
                impacts.touching = s.body_touching, impacts.scrape = float(s.body_slide);
                impacts.scrape_side = s.body_touching ? drive->side_of(s.body_point) : 0.0f;
            }
            impacts.settings.hits = hp.hit_cue, impacts.settings.scrapes = hp.scrape_cue;
            impacts.on = driving && hp.impacts;
            road.settings.bumps = hp.bump_cue, road.settings.surfaces = hp.surface_cue;
            road.on = driving && hp.road_feel;
            ControllerFeel::Drivetrain drivetrain;
            if (car) drivetrain.gear = car->state().gear, drivetrain.throttle = drive->throttle();
            drivetrain.shift.strength = hp.shift_cue, drivetrain.abs.strength = hp.abs_cue;
            drivetrain.shift_on = driving && hp.shift_kick, drivetrain.abs_on = driving && hp.abs_pulse;
            static const feel::TorqueLevels kNoLevels;
            controller_feel.update(session, session.wheel_turn(), 0.5f * float(wheel_turn()), car ? &car->state() : nullptr,
                                   drive ? drive->torque_levels() : kNoLevels, held && hp.lock_cue, held && hp.steer_push, driving && hp.tire_cues, lock, push, tires,
                                   road, impacts, drivetrain);
        }
        if (menu_open && panel_hidden()) return session.set_a_clicks(false), false; // (the fade alone)
        session.set_a_clicks(menu_open);
        if (menu_open && !debug_open) draw_pause(r, w, h, session);
        show_beam(session);
        if (!menu_open) show_hints(session);
        if (menu_open && !debug_open) return true;
        hud::Snapshot values;
        if (chosen.hud || chosen.debug_hud) values = drive->hud_values(), values.frame = frame;
        if (chosen.hud) {
            if (!hud_tried)
                hud_tried = true, hud_host = ui::HudHost::for_player(r, hud::Target::Headset, user_data_folder() + "/hud",
                                                                     opt.hud_check ? "openac.check" : "openac.essentials");
            if (hud_host) {
                const Uint64 t0 = SDL_GetTicksNS();
                hud_host->update(values), hud_host->render(w, h);
                const double ms = double(SDL_GetTicksNS() - t0) / 1e6;
                ui_sum += ms, ui_max = std::max(ui_max, ms), ++ui_frames;
            }
        }
        if (chosen.debug_hud) {
            if (!debug_tried) {
                debug_tried = true, debug_host = std::make_unique<ui::HudHost>(r, hud::Target::Headset);
                if (!debug_host->require("openac.debug") || !debug_host->use_default_layout("openac.debug")) {
                    for (const std::string& why : debug_host->problems()) SDL_Log("debug HUD: %s", why.c_str());
                    debug_host.reset();
                }
            }
            if (debug_host) debug_host->update(values), debug_host->render(w, h);
        }
        // Fading out, or not yet come into view: the panel's colour and alpha both by what is left (a layer seen through).
        if (const float fade = std::max(drive->fade(), std::min(3 * opening, 1.0f)); fade > 0 && (chosen.hud || chosen.debug_hud)) {
            static const SDL_BlendMode scale = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                                                          SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
            if (!SDL_SetRenderDrawBlendMode(r, scale)) return fade < 0.5f && (chosen.hud || chosen.debug_hud); // (gone halfway)
            SDL_SetRenderDrawColor(r, 0, 0, 0, Uint8(std::lround(255 * fade)));
            SDL_RenderFillRect(r, nullptr);
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        }
        if (!menu_open) return chosen.hud || chosen.debug_hud;
        if (!menu) menu = std::make_unique<HeadsetMenu>(r, current);
        HeadsetMenu::Pointer p;
        p.on = session.pointer(p.u, p.v, p.pressed);
        HeadsetMenu::Live live;
        live.hud = chosen.hud, live.numbers = chosen.debug_hud, live.mirrors = chosen.mirrors, live.wheel_degrees = chosen.wheel_degrees;
        live.haptics = chosen.haptics, live.steer_push_hz = chosen.steer_push_hz, live.other_hand = chosen.other_hand;
        live.steering = steering;
        live.fade_sky = chosen.fade_sky, live.record_races = chosen.record_races;
        live.mirror_perspective = chosen.mirror_perspective, live.mirror_stereo = chosen.mirror_stereo;
        live.car_wheel_degrees = int(std::lround(2.0f * drive->steer_lock()));
        live.space_warp = chosen.space_warp, live.space_warp_running = session.space_warp();
        live.half_rate = chosen.half_rate, live.warp_head_only = chosen.warp_head_only;
        live.space_warp_edges = chosen.space_warp_edges, live.space_warp_margin = chosen.space_warp_margin;
        live.space_warp_reach = chosen.space_warp_reach, live.space_warp_near_only = chosen.space_warp_near_only;
        live.space_warp_limit = chosen.space_warp_limit;
        live.taa = chosen.taa, live.taa_blend = chosen.taa_blend, live.taa_clamp = chosen.taa_clamp;
        live.taa_auto = chosen.taa_auto, live.taa_auto_off = taa_auto_off;
        live.taa_sharp = chosen.taa_sharp, live.taa_available = taa_available;
        live.taa_share_speed = chosen.taa_share_speed, live.taa_box_falloff = chosen.taa_box_falloff, live.taa_clip = chosen.taa_clip;
        live.taa_sharpen = chosen.taa_sharpen, live.taa_sharpen_by_size = chosen.taa_sharpen_by_size;
        live.compositor_sharpen = chosen.compositor_sharpen, live.can_sharpen = session.can_sharpen();
        live.texture_bias = chosen.texture_bias, live.taa_car = chosen.taa_car, live.taa_mirrors = chosen.taa_mirrors;
        live.grass = chosen.grass, live.draw_nearest = chosen.draw_nearest, live.draw_choice = !streamed();
        live.grid_lod = drive->full_grid() < 1;
        live.moon_shadows = chosen.moon_shadows, live.light_shadows = chosen.light_shadows;
        live.anisotropy = chosen.anisotropy, live.can_anisotropy = gpu_anisotropy;
        live.msaa = chosen.msaa, live.mirror_msaa = chosen.mirror_msaa > 1;
        live.reflection_size = chosen.reflection_size, live.reflection_faces = chosen.reflection_faces;
        live.render_scale = chosen.render_scale;
        live.hours = float(drive->hours()), live.time_speed = float(drive->time_speed());
        const float rain_force = drive->rain_forced() ? drive->rain().intensity : -1.0f;
        live.rain_force = rain_force;
        live.rain_sound = drive->rain_sound();
        live.wipers = int(drive->wipers());
        live.wiper_sound = drive->wiper_sound();
        live.drawn_shelter = drive->drawn_shelter();
        live.light_levels = drive->light_levels();
        live.exposure_light = drive->exposure().light(), live.exposure_stops = drive->exposure().stops(), live.exposure_met = drive->exposure().met(), live.exposure_by_eyes = drive->exposure_by_eyes(), live.night = drive->night();
        live.splash = drive->splash_tuning(), live.splash_reach = drive->splash_reach();
        live.pad_steering = drive->pad_steering();
        live.look = drive->look(), live.has_csp_config = drive->has_csp_config(), live.lights_per_tile = chosen.lights_per_tile, live.lights_low = chosen.lights_low;
        live.low_forms = chosen.low_forms, live.specialized = chosen.specialized;
        live.ground_lights = chosen.ground_lights, live.ground_show = chosen.ground_show;
        live.lights_fine = chosen.lights_low_fine[1] > 1 || chosen.lights_low_fine[0] > 1;
        live.lights_scale = chosen.lights_scale;
        live.refresh_hz = session.settings().refresh_hz;
        live.refresh_rates = session.refresh_rates();
        live.dynamic_resolution = chosen.dynamic_resolution, live.dynamic_upscale = chosen.dynamic_upscale;
        live.dynamic_hold = chosen.dynamic_hold, live.dynamic_least = chosen.dynamic_least;
        live.dynamic_available = dynamic_available, live.dynamic_size = dynamic_size;
        live.eye_scale = chosen.eye_scale, live.eye_scale_now = eye_scale_now;
        live.eye_width = session.eye(0).width, live.eye_height = session.eye(0).height;
        live.vibration = vibration_settings;
        live.vibration.playing = vibration.playing(), live.vibration.taken = vibration.taken();
        for (int hand = 0; hand < 2; ++hand) {
            live.vibration.rate[hand] = vibration.rate(hand);
            const gt3r::xr::Session::HapticParametric& p = vibration.parametric(hand);
            live.vibration.parametric[hand] = {p.available, vibration.refused(hand), p.min_hz, p.max_hz,
                                               float(p.ideal_frame * 1000), float(p.first_frame * 1000)};
        }
        const auto debug_args = [&] {
            return with_headset(with_debug_drive(with_drive({}, current, false), current), chosen);
        };
        const auto saved_before = debug_args();
        const auto selection_before = menu->chosen();
        const HeadsetMenu::Action a = menu->draw(w, h, dt, p, live, status, loading());
        if (live.vibration.stop) vibration.stop(session);
        if (live.vibration.play) {
            const HeadsetMenu::Live::Vibration& v = live.vibration;
            feel::TestSignal signal;
            signal.kind = v.signal == 1 ? feel::TestSignal::Kind::Sweep : v.signal == 2 ? feel::TestSignal::Kind::Clicks : feel::TestSignal::Kind::Tone;
            signal.hz = v.hz, signal.to_hz = v.to_hz, signal.amplitude = v.amplitude, signal.seconds = v.seconds;
            signal.click_cycles = v.cycles, signal.click_struck = v.struck;
            if (vibration.playing()) vibration.stop(session);
            vibration.start(signal, v.hands, VibrationTest::Way(std::clamp(v.way, 0, 2)), v.sharpness, v.ahead_ms / 1000.0);
        }
#if defined(SDL_PLATFORM_ANDROID)
        auto vibration_line = [](const HeadsetMenu::Live::Vibration& v) {
            char text[256];
            std::snprintf(text,sizeof text,"%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%d,%.9g,%d,%.9g",
                v.signal,v.hands,double(v.hz),double(v.to_hz),double(v.amplitude),double(v.seconds),double(v.cycles),
                v.way,double(v.sharpness),int(v.struck),double(v.ahead_ms));
            return std::string(text);
        };
        if (vibration_line(live.vibration)!=vibration_line(vibration_settings))
            replace_user_file(user_data_folder()+"/debug-vibration.txt", vibration_line(live.vibration)+"\n");
#endif
        vibration_settings = live.vibration;
        vibration_settings.play = vibration_settings.stop = false;
        if (live.time_moved) { drive->set_hours(live.hours); current.hours = live.hours; }
        if (live.time_speed != drive->time_speed()) { drive->set_time_speed(live.time_speed); current.time_speed = live.time_speed; }
        // (Kept with the drive's options too: what close_menu saves, and what the drive starts again with.)
        if (live.look != drive->look()) drive->set_look(live.look), current.look = live.look;
        if (live.rain_sound != drive->rain_sound()) drive->set_rain_sound(live.rain_sound), current.rain.sound = live.rain_sound;
        if (const auto w = light::RainOptions::Wipers(live.wipers); w != drive->wipers()) drive->set_wipers(w), current.rain.wipers = w;
        if (live.wiper_sound != drive->wiper_sound()) drive->set_wiper_sound(live.wiper_sound), current.rain.wiper_sound = live.wiper_sound;
        if (live.drawn_shelter != drive->drawn_shelter()) drive->set_drawn_shelter(live.drawn_shelter), current.rain.drawn_shelter = live.drawn_shelter;
        // (Kept by a restart, never saved: args_file writes neither.)
        if (live.grid_lod != (drive->full_grid() < 1)) drive->set_full_grid(live.grid_lod ? 0.5f : 1.0f), current.other_cars.full_grid = drive->full_grid();
        if (live.light_levels != drive->light_levels()) drive->set_light_levels(live.light_levels), current.light_levels = live.light_levels;
        if (live.splash != drive->splash_tuning()) drive->set_splash_tuning(live.splash), current.rain.splash = live.splash;
        if (!(live.pad_steering == drive->pad_steering())) {
            drive->set_pad_steering(live.pad_steering); current.pad_steering = live.pad_steering; current.custom_pad_steering = true;
#if defined(SDL_PLATFORM_ANDROID)
            const auto file = launcher::preferences_file(); auto prefs = launcher::read_preferences(file);
            const auto car = current.car.substr(current.car.find_last_of('/') + 1);
            prefs.pad_by_car[car] = sim::pad_steering_text(live.pad_steering);
            launcher::write_preferences(file, prefs);
#endif
        }
        if (live.splash_reach != drive->splash_reach()) drive->set_splash_reach(live.splash_reach), current.rain.splash_reach = live.splash_reach;
        if (live.rain_force != rain_force) {
            current.rain.forced = live.rain_force < 0 ? std::nullopt : light::rain_named(std::to_string(live.rain_force).c_str());
            drive->force_rain(current.rain.forced);
        }
        chosen.hud = live.hud, chosen.debug_hud = live.numbers, chosen.mirrors = live.mirrors, chosen.eye_scale = live.eye_scale;
        chosen.mirror_perspective = live.mirror_perspective, chosen.mirror_stereo = live.mirror_stereo;
        chosen.space_warp_edges = live.space_warp_edges, chosen.space_warp_margin = live.space_warp_margin;
        chosen.space_warp_reach = live.space_warp_reach, chosen.warp_head_only = live.warp_head_only;
        chosen.space_warp_limit = live.space_warp_limit, chosen.space_warp_near_only = live.space_warp_near_only;
        chosen.taa = live.taa, chosen.taa_blend = live.taa_blend, chosen.taa_clamp = live.taa_clamp;
        chosen.taa_auto = live.taa_auto;
        chosen.taa_sharp = live.taa_sharp;
        chosen.taa_share_speed = live.taa_share_speed, chosen.taa_box_falloff = live.taa_box_falloff, chosen.taa_clip = live.taa_clip;
        chosen.taa_sharpen = live.taa_sharpen, chosen.taa_sharpen_by_size = live.taa_sharpen_by_size;
        chosen.compositor_sharpen = live.compositor_sharpen;
        chosen.texture_bias = live.texture_bias, chosen.lights_per_tile = live.lights_per_tile, chosen.lights_low = live.lights_low;
        chosen.low_forms = live.low_forms, chosen.specialized = live.specialized;
        chosen.ground_lights = live.ground_lights, chosen.ground_show = live.ground_show;
        if (live.lights_fine != (chosen.lights_low_fine[1] > 1 || chosen.lights_low_fine[0] > 1))
            chosen.lights_low_fine[0] = 1, chosen.lights_low_fine[1] = live.lights_fine ? 2 : 1;
        chosen.lights_scale = live.lights_scale, chosen.fade_sky = live.fade_sky, chosen.record_races = live.record_races;
        chosen.taa_car = live.taa_car, chosen.taa_mirrors = live.taa_mirrors, chosen.grass = live.grass, chosen.draw_nearest = live.draw_nearest;
        chosen.moon_shadows = live.moon_shadows, chosen.light_shadows = live.light_shadows, chosen.anisotropy = live.anisotropy;
        chosen.msaa = live.msaa, chosen.mirror_msaa = live.mirror_msaa ? 2 : 1;
        chosen.reflection_size = live.reflection_size, chosen.reflection_faces = live.reflection_faces;
        chosen.render_scale = live.render_scale, chosen.dynamic_resolution = live.dynamic_resolution;
        chosen.dynamic_upscale = live.dynamic_upscale, chosen.dynamic_hold = live.dynamic_hold;
        chosen.dynamic_least = live.dynamic_least;
        chosen.haptics = live.haptics, chosen.steer_push_hz = live.steer_push_hz, chosen.other_hand = live.other_hand;
        if (live.wheel_degrees != chosen.wheel_degrees || live.refresh_hz != session.settings().refresh_hz ||
            live.space_warp != chosen.space_warp || live.half_rate != chosen.half_rate) {
            chosen.wheel_degrees = live.wheel_degrees, chosen.refresh_hz = live.refresh_hz, chosen.space_warp = live.space_warp;
            chosen.half_rate = live.half_rate;
            use_in_session(session);
        }
        const auto& selected = menu->chosen();
        if (live.reset_all_requested) {
            // The weather selection needs a Restart to draw, but its default must
            // already be saved and must not be overwritten on leaving the menu.
            current.weather = selected.weather; current.made = selected.made;
            current.fog_km = selected.fog_km; current.wind = selected.wind;
            current.storm = selected.storm; current.clouds.weather.coverage = selected.clouds.weather.coverage;
        }
        if (opt.remember && (live.reset_all_requested || saved_before != debug_args())) opt.remember(current, chosen);
        if (live.reset_all_requested || selection_before.car != selected.car || selection_before.skin != selected.skin ||
            selection_before.track != selected.track || selection_before.layout != selected.layout ||
            selection_before.weather != selected.weather || selection_before.hours != selected.hours || selection_before.made != selected.made)
            remember_debug_selection(selected);
        if (a == HeadsetMenu::Action::Back) open_pause();
        // A new resolution: the session starts again, with the chosen drive (read then).
        if (a == HeadsetMenu::Action::Restart && !loading() && std::fabs(chosen.eye_scale - eye_scale_now) > 1e-3f) {
            next_options = debug_next(menu->chosen());
            current = next_options;
            close_menu();
            again = true;
        } else if (a == HeadsetMenu::Action::Restart && !loading()) {
            start_loading(menu->chosen());
        }
        if (a == HeadsetMenu::Action::ResetCar) drive->reset(), close_menu();
        if (a == HeadsetMenu::Action::Recenter) session.recenter();
        if (a == HeadsetMenu::Action::PlayExit || a == HeadsetMenu::Action::PlayEntrance || a == HeadsetMenu::Action::PlayBoth)
            playing = 0, play_exit = a != HeadsetMenu::Action::PlayEntrance, play_entrance = a != HeadsetMenu::Action::PlayExit;
        if (a == HeadsetMenu::Action::Leave && !loading()) {
            leave_drive();
        }
        return true;
    }
};

// The headset's device and session.
struct Headset {
    std::unique_ptr<gr::GpuContext> gpu;
    std::unique_ptr<gt3r::xr::Session> session; // (goes before the device)
};

// Started (SDL first, its own last: SDL_Quit); none: said why. `drive`: for a drive (the motion wheel, the HUD's place).
std::optional<Headset> open_headset(const HeadsetOptions& opt, bool drive) {
    gr::GpuOptions go;
    go.xr = true;
    go.xr_multiview = true; // both modes on the same device: only the passes differ
    go.msaa = opt.msaa;
    go.anisotropy = opt.anisotropy;
    go.pipeline_cache = opt.shader_cache;
    Headset h;
    h.gpu = gr::GpuContext::create(nullptr, go);
    if (!h.gpu || !h.gpu->xr()) {
        std::fprintf(stderr, "no headset (%s)\n", SDL_GetError());
        return std::nullopt;
    }
    gt3r::xr::Settings settings;
    settings.refresh_hz = opt.refresh_hz;
    settings.eye_scale = opt.eye_scale;
    settings.foveation = opt.foveation;
    settings.space_warp = opt.space_warp, settings.half_rate = opt.half_rate;
    settings.sharpening = 0; // (TAA sharpens, TemporalOptions::sharpen; the compositor where asked, each frame below)
    if (drive) settings.wheel = true, settings.wheel_degrees = opt.wheel_degrees, settings.hud_drop = kHudDrop;
    h.session = gt3r::xr::Session::create(h.gpu->device(), h.gpu->renderer2d(), h.gpu->xr_request(), settings);
    if (!h.session) {
        std::fprintf(stderr, "no VR session\n");
        return std::nullopt;
    }
    return h;
}

bool start_sdl() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return true;
    std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return false;
}

// `loading`: what the headset shows until the scene is on the GPU, its frames drawn between the uploads; then it clears off
// the scene's own (not in a run that takes pictures: gone at once).
int run(Headset& headset, HeadsetScene& scene, const HeadsetOptions& opt, std::unique_ptr<LoadingScreen> loading = nullptr) {
    gr::GpuContext* const gpu = headset.gpu.get();
    gt3r::xr::Session* const session = headset.session.get();
    if (loading) gpu->set_meanwhile([&loading] { loading->due_frame(); });
    const int views = opt.views == 2 && session->multiview() ? 2 : 1;
    if (opt.views == 2 && views == 1) std::printf("the device has no multiview: a pass per eye\n");
    SDL_GPUDevice* device = gpu->device();
    // What the eyes are drawn at and shown at (both may change: HeadsetScene::render_scale).
    auto size_now = [&](bool temporal) {
        return render::frame_size(session->eye(0).width, session->eye(0).height, scene.render_scale(), temporal, session->most_eye_width(),
                                  session->most_eye_height());
    };
    render::FrameSize size = size_now(false);
    int w = size.w, h = size.h;
    const SDL_GPUTextureFormat format = session->eye_format();
    const bool srgb = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    int msaa_now = opt.msaa;    // (the setting may change: HeadsetScene::msaa; TAA Auto's 2x in place of TAA)
    int msaa_chosen = opt.msaa;
    SDL_GPUSampleCount samples = sample_count(msaa_now);
    bool msaa = samples != SDL_GPU_SAMPLECOUNT_1;
    const SDL_GPUTextureFormat depth_format = gpu->depth_format();
    SDL_GPUTexture* color_ms = msaa ? array_texture(device, format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, samples, w, h) : nullptr;
    SDL_GPUTexture* depth = array_texture(device, depth_format, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, samples, w, h);
    SDL_GPUTexture* shot_target = nullptr; // (made for its frame)
    int status = 0;
    {
        render::ShadowOptions shadows;
        if (!opt.shadows) shadows.size = 0;
        if (opt.shadow_reach[0] > 0) std::copy(opt.shadow_reach, opt.shadow_reach + 3, shadows.distance);
        if (opt.others_shadows >= 0) shadows.travelling = opt.others_shadows;
        shadows.skip_dark = !opt.dark_shadows, shadows.moon = opt.moon_shadows, shadows.light = opt.light_shadows;
        // Foveation: the eye passes with the eye image's density map (multiview; not the run's picture, drawn elsewhere).
        const bool foveated = session->foveated() && views == 2 && opt.shot.empty();
        const bool space_warp_ok = views == 2 && opt.shot.empty(); // (the setting may change: Session::space_warp)
        const bool space_warp = space_warp_ok && session->space_warp();
        if (opt.foveation > 0 && !foveated) std::printf("no foveation (the headset, the device or a pass per eye)\n");
        if (opt.space_warp && !space_warp) std::printf("no space warp (the headset or a pass per eye)\n");
        // Motion vectors: y up the image, as the clip space is (the runtime's convention; GT3R_SPACE_WARP_Y_DOWN=1 flips
        // it). They hold the head's and the seat's own movement too (the last frame's eyes), unless
        // GT3R_SPACE_WARP_SCENE_ONLY=1: then only the scene's against the seat, seen from this frame's eyes. (The
        // variables are checks of those conventions.)
        const char* y_down = SDL_getenv("GT3R_SPACE_WARP_Y_DOWN");
        const float motion_y = y_down && *y_down == '1' ? -1.0f : 1.0f;
        const char* scene_only_env = SDL_getenv("GT3R_SPACE_WARP_SCENE_ONLY");
        const bool scene_only = scene_only_env && *scene_only_env == '1';
        render::Views last_views;
        bool have_last_views = false;
        std::optional<render::ForwardRenderer> renderer;
        auto make_renderer = [&] {
            renderer.emplace(*gpu, render::ForwardRenderer::Target{format, depth_format, samples, srgb, Uint32(views), foveated}, shadows,
                             scene.reflection().value_or(render::ReflectionOptions{opt.reflection_size, opt.reflection_faces, opt.reflection_proxy}),
                             render::MirrorOptions{opt.mirror_size}, &scene.lighting());
            renderer->set_specialized(opt.specialized);
            renderer->set_lights_low_share(opt.lights_low_share);
            renderer->set_wet_lamps(opt.wet_lamps);
            renderer->set_ground_rows(opt.ground_rows);
            renderer->set_lights_low_top(opt.lights_low_top);
        };
        make_renderer();
        render::ForwardRenderer& fr = *renderer; // (made again in the same place)
        // Temporal antialiasing (made when first turned on): both eyes in one pass, the motion as space warp has it by
        // default.
        scene.taa_available = views == 2 && !foveated && !scene_only && motion_y > 0;
        scene.gpu_anisotropy = gpu->anisotropy_supported();
        if (scene.temporal() && !scene.taa_available) std::printf("no temporal antialiasing (foveation or a pass per eye)\n");
        std::unique_ptr<render::TemporalAA> taa;
        // Dynamic resolution: a part of the eyes' targets drawn (not with foveation, whose maps are the whole image's).
#ifdef SDL_GPU_RENDER_PASS_AREA
        scene.dynamic_available = !foveated;
#endif
        if (scene.dynamic_resolution() && !scene.dynamic_available) std::printf("no dynamic resolution (foveation, or this build's SDL)\n");
        render::DynamicResolution dynamic;
        int dynamic_shown_as = -1; // space warp (1), half rate (2)
        int taa_changes_seen = 0, taa_measures_seen = 0;
        // TAA Auto's other number of samples: the eyes' targets for it made ahead, and the renderer's pipelines
        // (ForwardRenderer::prepare_samples), so that a change between TAA and 2x MSAA makes nothing and waits for nothing.
        struct Spare {
            int msaa = 0; // (0: none)
            SDL_GPUTexture* color_ms = nullptr;
            SDL_GPUTexture* depth = nullptr;
            int w = 0, h = 0;
            bool failed = false;
        } spare;
        const auto drop_spare = [&] {
            for (SDL_GPUTexture** t : {&spare.color_ms, &spare.depth})
                if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
            spare.msaa = 0;
        };
        render::GpuTimer gpu_timer;
        double last_cpu_ms = 0;
        gr::Mat4 last_seated = scene.world_from_seated();
        gr::Mat4 held_seat = last_seated; // (--still-world)
        int asked_left = 0;              // frames still to write for a `shot-now`
        const bool ready = fr.valid() && scene.upload(*gpu) && depth && (!msaa || color_ms);
        gpu->set_meanwhile({});
        // The seat where the player has settled meanwhile, if they look ahead (else it would face what they look at).
        const bool recentered = loading && loading->looked_at();
        if (recentered) session->recenter();
        if (loading) std::printf("the loading screen: %d frames in all, the longest %.0f ms\n", loading->frames(), loading->longest_ms());
        if (!opt.shot.empty() || !opt.shot_panel.empty()) loading.reset();
        if (loading) loading->leave(recentered);
        if (!ready) {
            std::fprintf(stderr, "the renderer cannot start: %s\n", SDL_GetError());
            scene.release();
            return 1;
        }
        if (const render::Clouds* c = scene.clouds()) fr.set_clouds(*c);
        std::printf("eyes %dx%d, %d samples, %s, format %d, %.0f Hz, %s%s%s\n", w, h, int(1 << int(samples)),
                    views == 2 ? "multiview (one pass)" : "a pass per eye", int(format), 1.0 / session->frame_interval(),
                    opt.shadows ? "shadows" : "no shadows", foveated ? ", foveated" : "", space_warp ? ", space warp" : "");

        // Timings: over the whole run (printed at the end) and over the last 5 seconds (logged, and on the panel).
        double cpu_ms = 0, gpu_ms = 0;
        int cpu_frames = 0, gpu_frames = 0, drawn = 0, draws = 0, reflection_draws = 0;
        struct Window {
            double update = 0, record = 0, frame = 0, moved = 0; // moved: the scene's time
            double hud = 0, hud_most = 0;                        // the panel: drawn and its 2D drawing submitted
            double triangles = 0, shadow_triangles = 0;          // summed over the frames drawn
            long long shadow_cascades = 0;                       // the track's shadow maps drawn again
            double gpu = 0, compositor = 0, busy = 0, size = 0;  // the GPU's load as the runtime has it; the eyes' size
            int loads = 0;
            std::vector<float> gpu_times; // the frames' own, ms
            std::array<std::vector<float>, 8> parts; // --gpu-parts: each part's, ms (kParts)
            // The lights (ForwardRenderer::light_stats), summed over the frames drawn but `most` and `full`.
            double listed = 0, in_grid = 0, near_mean = 0, grid_ms = 0, list_ms = 0;
            double unlit_draws = 0, lit_draws = 0; // (set_lights_cull_draws: the last frame's, added up)
            int most = 0, full = 0;
            int frames = 0, late = 0, drawn = 0;
        } win;
        static constexpr const char* kParts[] = {"shadows", "reflection", "mirrors", "motion", "lights", "eyes", "antialiasing", "clouds"};
        hud::FrameValues frame_values; // the frame times of the last window, for the debug HUD
        Uint64 last_frame = 0, window_start = SDL_GetTicksNS(), last_hud = 0;
        gt3r::s64 last_shown = 0;
        SDL_Renderer* r = gpu->renderer2d();
        for (int frame = 0;; ++frame) {
            // Closed by the system (the Quest's Quit, a window closed): SDL's quit, its sound let go again. The runtime
            // need not end the session, so the drive ends here, else it went on unseen, heard until stopped by force.
            bool closed = false;
            for (SDL_Event e; SDL_PollEvent(&e);) {
                closed |= e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_TERMINATING;
                scene.event(e, *session);
            }
            if (closed) {
                std::printf("the drive closed by the system\n");
                break;
            }
            session->poll();
            if (session->exit_requested()) break;
            // A new drive read: in place of this one, between frames.
            if (scene.swap_ready()) {
                SDL_WaitForGPUIdle(device);
                if (!scene.swap(*gpu)) {
                    std::fprintf(stderr, "the new drive cannot be uploaded: %s\n", SDL_GetError());
                    status = 1;
                    break;
                }
                const render::Clouds* c = scene.clouds();
                fr.set_clouds(c ? *c : render::Clouds{});
                last_seated = scene.world_from_seated(), have_last_views = false;
                if (taa) taa->restart();
                last_frame = 0, last_shown = 0; // (the upload's time is not the scene's)
            }
            // TAA Auto: this frame with TAA, or with 2x MSAA in its place (at least; render/dynamic_resolution.h), as the
            // frames before had dynamic resolution choose.
            const bool taa_checked = opt.taa_auto_check && scene.taa_available && scene.temporal().has_value();
            const bool taa_auto = taa_checked || (scene.taa_auto() && scene.taa_available && scene.dynamic_available && scene.dynamic_resolution() && !opt.dynamic_check &&
                                             scene.dynamic_hold() == 0);
            dynamic.set_taa_auto(taa_auto && !taa_checked);
            const bool taa_now = scene.temporal().has_value() && (taa_checked ? frame / 60 % 2 == 0 : dynamic.taa());
            scene.taa_auto_off = taa_auto && !taa_now;
            if (scene.msaa() > 0) msaa_chosen = scene.msaa();
            const int auto_msaa = std::max(msaa_chosen, 2);
            const int wanted = scene.taa_auto_off ? auto_msaa : msaa_chosen;
            // Another size for the eyes, or other samples: their targets (and for the samples the renderer's pipelines) again,
            // between frames; TAA Auto's change takes those made ahead.
            size = size_now(scene.taa_available && taa_now);
            const bool resized = size.w != w || size.h != h;
            if (wanted != msaa_now && !resized && spare.msaa == wanted && spare.w == w && spare.h == h) {
                const Uint64 t0 = SDL_GetTicksNS();
                std::swap(color_ms, spare.color_ms), std::swap(depth, spare.depth);
                spare.msaa = msaa_now;
                msaa_now = wanted, samples = sample_count(wanted), msaa = samples != SDL_GPU_SAMPLECOUNT_1;
                if (!fr.use_samples(samples)) {
                    std::fprintf(stderr, "the eyes with %d samples: %s\n", wanted, SDL_GetError());
                    status = 1;
                    break;
                }
                std::printf("the eyes with %d samples, their targets made ahead (%.3f ms)\n", wanted, double(SDL_GetTicksNS() - t0) / 1e6);
            } else if (const bool resampled = wanted != msaa_now; resampled || resized) {
                SDL_WaitForGPUIdle(device);
                w = size.w, h = size.h;
                for (SDL_GPUTexture** t : {&color_ms, &depth})
                    if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
                msaa_now = wanted, samples = sample_count(wanted), msaa = samples != SDL_GPU_SAMPLECOUNT_1;
                if (msaa) color_ms = array_texture(device, format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, samples, w, h);
                depth = array_texture(device, depth_format, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, samples, w, h);
                if (resampled && !fr.use_samples(samples)) make_renderer(), drop_spare();
                if (!fr.valid() || !depth || (msaa && !color_ms)) {
                    std::fprintf(stderr, "the eyes at %dx%d with %d samples: %s\n", w, h, wanted, SDL_GetError());
                    status = 1;
                    break;
                }
                if (const render::Clouds* c = resampled ? scene.clouds() : nullptr) fr.set_clouds(*c);
                have_last_views = false;
                if (taa) taa->restart();
                last_frame = 0, last_shown = 0;
                std::printf("the eyes drawn at %dx%d with %d samples, shown at %dx%d\n", w, h, wanted, size.shown_w, size.shown_h);
            }
            if (const int other = taa_now ? auto_msaa : msaa_chosen; taa_auto && other != msaa_now) {
                if ((spare.msaa != other || spare.w != w || spare.h != h) && !spare.failed) {
                    drop_spare();
                    const SDL_GPUSampleCount s = sample_count(other);
                    if (s != SDL_GPU_SAMPLECOUNT_1) spare.color_ms = array_texture(device, format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, s, w, h);
                    spare.depth = array_texture(device, depth_format, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, s, w, h);
                    if (spare.depth && (s == SDL_GPU_SAMPLECOUNT_1 || spare.color_ms) && fr.prepare_samples(s)) {
                        spare.msaa = other, spare.w = w, spare.h = h;
                        std::printf("TAA Auto: the eyes' targets with %d samples made ahead (%dx%d)\n", other, w, h);
                    } else {
                        std::fprintf(stderr, "TAA Auto: the eyes' targets with %d samples cannot be made ahead: %s\n", other, SDL_GetError());
                        drop_spare();
                        spare.failed = true; // (a change then makes them, between frames)
                    }
                }
            } else if (spare.msaa) {
                drop_spare();
            }
            // The reflection map's size (made again, between frames) and how many of its faces a frame, as the panel has them.
            if (const std::optional<render::ReflectionOptions> r = scene.reflection();
                r && (r->size != fr.reflection().size || r->faces != fr.reflection().faces)) {
                if (r->size != fr.reflection().size) SDL_WaitForGPUIdle(device);
                fr.set_reflection(*r);
                std::printf("the reflection map %d texels a side, %d of its faces a frame\n", r->size, fr.reflection().faces);
            }
            fr.set_grass(scene.grass().value_or(opt.grass));
            fr.set_moon_shadows(scene.moon_shadows().value_or(opt.moon_shadows));
            fr.set_light_shadows(scene.light_shadows().value_or(opt.light_shadows));
            if (const int a = scene.anisotropy().value_or(opt.anisotropy); a != gpu->anisotropy() && gpu->anisotropy_supported()) {
                gpu->set_anisotropy(a); // (waits for the GPU and makes the samplers again)
                std::printf("anisotropic filtering %dx\n", gpu->anisotropy());
            }
            fr.set_specialized(scene.specialized().value_or(opt.specialized)); // (its shaders made again at upload_lights)
            if (!session->begin_frame()) {
                SDL_Delay(5);
                continue;
            }
            const Uint64 began = SDL_GetTicksNS();
            const double interval = session->frame_interval();
            if (last_frame) {
                const double since = double(began - last_frame) / 1e9;
                win.frame += since, ++win.frames;
                if (since > interval * (space_warp_ok ? 1.5 * session->refreshes_per_frame() : 1.5)) ++win.late;
            }
            // The eyes' size this frame, by the load of those before.
            const bool dynamic_on = scene.dynamic_available && scene.dynamic_resolution();
            const gt3r::xr::Session::GpuLoad load = session->gpu_load();
            if (load.app_ms > 0) win.gpu += load.app_ms, win.compositor += std::max(load.compositor_ms, 0.0), win.busy += std::max(load.busy, 0.0), ++win.loads;
            const std::vector<render::GpuFrame> gpu_frames_now = gpu_timer.take(device); // those the GPU is done with since
            for (const render::GpuFrame& f : gpu_frames_now)
                (f.part < 0 ? win.gpu_times : win.parts[size_t(std::min(f.part, 7))]).push_back(float(f.ms));
            float share = 1;
            const float chosen_size = opt.eye_scale * scene.render_scale();
            if (!dynamic_on) {
                dynamic = {};
            } else if (opt.dynamic_check) {
                const int step = frame / 8 % 10;
                share = 1 - 0.05f * float(step < 5 ? step : 10 - step);
            } else if (scene.dynamic_hold() > 0) {
                dynamic = {};
                share = std::min(float(scene.dynamic_hold()) / 100, 1.0f);
            } else {
                dynamic.set_most(chosen_size, float(scene.dynamic_least()) / 100);
                // Frames shown another way: what it learned of the last forgotten (another refresh rate does so too, by
                // its budget).
                if (const int shown_as = (session->space_warp() ? 1 : 0) + (session->half_rate() ? 2 : 0); shown_as != dynamic_shown_as) {
                    if (dynamic_shown_as >= 0) dynamic.restart();
                    dynamic_shown_as = shown_as;
                }
                const double budget = interval * (space_warp_ok ? session->refreshes_per_frame() : 1) * 1000;
                const float before = dynamic.size();
                for (const render::GpuFrame& f : gpu_frames_now)
                    if (f.part < 0) dynamic.drawn(f.ms, f.size, f.taa);
                share = last_frame ? dynamic.frame(double(began - last_frame) / 1e6, budget, last_cpu_ms) : dynamic.share();
                if (dynamic.size() != before)
                    SDL_Log("headset: eyes %.3f to %.3f, %s (the last frame %.1f ms on the GPU; %.0f%% fixed at 1.0)", double(before), double(dynamic.size()),
                            dynamic.why(), gpu_frames_now.empty() ? -1.0 : gpu_frames_now.back().ms, 100 * dynamic.fixed() / (dynamic.fixed() + 1));
            }
            if (const int n = dynamic.taa_changes(); n != taa_changes_seen) {
                const render::DynamicResolution::TaaChange& c = dynamic.taa_change();
                if (n > taa_changes_seen && !c.on)
                    SDL_Log("headset: taa auto: off at %.3f, to %.3f (TAA %.1f ms; with it %.3f), back on when TAA would hold %.2f; held %.0f s",
                            double(c.share), double(c.after), c.taa_ms, double(c.with_taa), double(render::DynamicResolution::kTaaOn), c.hold_ms / 1000);
                else if (n > taa_changes_seen)
                    SDL_Log("headset: taa auto: back on at %.3f, predicted (TAA %.1f ms); held %.0f s", double(c.share), c.taa_ms, c.hold_ms / 1000);
                taa_changes_seen = n;
            }
            if (const int n = dynamic.taa_measures(); n != taa_measures_seen) {
                if (n > taa_measures_seen)
                    SDL_Log("headset: taa auto: TAA measured %.2f ms over %dx MSAA (learned %.2f ms at 1.0)", dynamic.taa_measured_ms(), auto_msaa,
                            dynamic.taa_ms());
                taa_measures_seen = n;
            }
            scene.dynamic_size = chosen_size * share;
            win.size += scene.dynamic_size;
            last_frame = began;
            session->update_input(interval, scene.pointing());
            // A picture asked for while driving (for checks on the headset, whose own captures are compressed): a file
            // `shot-now` put in the user's folder (adb shell touch), looked for twice a second; both eyes of the next
            // four frames drawn written beside it as shot-<frame>.png, lossless (the head's small motions between them
            // to be seen), and the file taken away.
            if (opt.shot.empty() && asked_left == 0 && drawn % 36 == 0) {
                const std::string ask = openac::user_data_folder() + "/shot-now";
                if (SDL_GetPathInfo(ask.c_str(), nullptr) && SDL_RemovePath(ask.c_str())) asked_left = 4;
            }
            const bool asked = asked_left > 0;
            if (asked) --asked_left;
            const bool shooting = asked || (!opt.shot.empty() && drawn >= opt.shot_frame && drawn < opt.shot_frame + std::max(opt.shot_count, 1));
            // The scene moves on by the time between this frame's predicted display and the last one's: real time,
            // whatever frames are missed. A run that takes a picture moves on by the display's interval a frame.
            const gt3r::s64 shown = session->display_time();
            const double dt = !opt.shot.empty() || !last_shown || shown <= last_shown ? interval : double(shown - last_shown) / 1e9;
            last_shown = shown;
            if (loading) loading->advance(dt);
            if (loading && loading->gone()) loading.reset();
            scene.opening = loading ? loading->fog() : 0;
            scene.update(std::min(dt, 0.1), *session);
            win.moved += std::min(dt, 0.1);
            const Uint64 updated = SDL_GetTicksNS();
            win.update += double(updated - began) / 1e6;
            std::optional<render::TemporalOptions> temporal = scene.taa_available && taa_now ? scene.temporal() : std::nullopt;
            if (temporal && !taa) {
                taa = std::make_unique<render::TemporalAA>(*gpu, format, srgb, 2);
                if (!taa->valid()) scene.taa_available = false, temporal.reset();
            }
            // What the eyes are drawn into: the headset's image, or temporal antialiasing's texture on the way to it.
            if (!temporal) size.shown_w = w, size.shown_h = h;
            SDL_GPUTexture* drawn_into = temporal ? taa->color(w, h, size.shown_w, size.shown_h) : nullptr;
            if (temporal && !drawn_into) scene.taa_available = false, temporal.reset(), size.shown_w = w, size.shown_h = h;
            // The part of the targets drawn and shown; with dynamic resolution's upscaling, of those drawn alone, TAA
            // enlarging it to the size chosen.
            const render::FrameSize part = render::part_of(size, share, temporal && scene.dynamic_upscale());
            if (temporal && temporal->spread < 0) temporal->spread = msaa && !part.enlarged() ? 0.5f : 1.0f;
            // (Their pictures' size is their own. They keep theirs through TAA Auto's changes: a mirror's costs little.)
            std::optional<render::TemporalOptions> mirror_temporal = temporal ? temporal : taa_auto ? scene.temporal() : std::nullopt;
            if (mirror_temporal && mirror_temporal->spread < 0) mirror_temporal->spread = 1;
            if (temporal) temporal->texture_bias = render::enlarged_bias(temporal->texture_bias, part.w, part.shown_w);
            session->set_eye_array_size(size.shown_w, size.shown_h);
            if (temporal) taa->use_part(part);
            session->set_eye_array_area(dynamic_on ? part.shown_w : 0, dynamic_on ? part.shown_h : 0); // (0: all of it)
            session->set_drawn_size(dynamic_on ? part.w : 0, dynamic_on ? part.h : 0); // (TAA enlarges it: what the GPU draws)
            // The compositor's sharpening in RCAS's place (HeadsetOptions::compositor_sharpen; taken at this frame's end).
            {
                const bool smaller = part.w < size.shown_w || part.h < size.shown_h;
                const int sharpening = smaller || !scene.sharpen_by_size() ? scene.compositor_sharpen() : 0;
                if (session->settings().sharpening != sharpening) {
                    gt3r::xr::Settings s = session->settings();
                    s.sharpening = sharpening;
                    session->set_settings(s);
                    SDL_Log("headset: the compositor's sharpening %s%s (the eyes drawn at %dx%d of %dx%d)",
                            sharpening > 1 ? "on, its best" : sharpening ? "on" : "off", session->can_sharpen() ? "" : ", which it cannot",
                            part.w, part.h, size.shown_w, size.shown_h);
                }
            }
            if (shooting && !shot_target) {
                shot_target = array_texture(device, format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, SDL_GPU_SAMPLECOUNT_1,
                                            size.shown_w, size.shown_h);
                if (!shot_target) std::fprintf(stderr, "the picture's target: %s\n", SDL_GetError()), status = 1;
            }
            SDL_GPUTexture* target = nullptr;
            if (session->eyes_valid()) target = shooting ? shot_target : session->eye_array();
            if (target) {
                // --still-world (for checks): the seat held from that frame on, so that only the head moves.
                if (opt.still_world <= 0 || drawn <= opt.still_world) held_seat = scene.world_from_seated();
                const gr::Mat4 world_from_seated = held_seat;
                render::Views both;
                render::Lighting lighting = scene.lighting();
                lighting.fog_round = true;
                for (int i = 0; i < 2; ++i) {
                    gt3r::xr::Eye eye = session->eye(i);
                    // --still-head (for checks): the eyes held straight ahead at the head's centre, 64 mm apart (a
                    // simulated headset wobbles); with --head-turn, turned to the left that many degrees each frame
                    // drawn, with --head-move carried ahead so many metres, with --head-rise raised so many (the same frames in each
                    // run).
                    if (opt.still_head) {
                        const float turn = opt.head_turn * float(drawn) * 3.14159265f / 180.0f, x = i == 0 ? -0.032f : 0.032f;
                        const float ahead = opt.head_move * float(drawn);
                        eye.pose = gt3r::xr::Pose{{x * std::cos(turn), opt.head_rise * float(drawn), -x * std::sin(turn) - ahead}, std::cos(turn / 2), 0.0f, std::sin(turn / 2), 0.0f};
                    }
                    const gr::Mat4 eye_world = world_from_seated * eye.pose.matrix();
                    both.view_proj[i] = eye.projection(scene.near_plane(), render::kFarPlane) * gr::inverse(eye_world);
                    both.eye[i] = eye_world.transform_point({0, 0, 0});
                }
                both.count = 2;
                both.lod_scale = eyes_lod_scale(session->eye(0), scene.streamed()), both.lod_nearest = scene.draw_nearest();
                if (!drawn_into) drawn_into = target;
                if (taa && !temporal) taa->restart();
                if (temporal) fr.mark_moving(both, temporal->texture_bias, temporal->moving);
                else fr.mark_moving_off();
                const render::Views jittered = temporal ? taa->jittered(both, part.w, part.h, *temporal) : both;
                const Uint64 t0 = SDL_GetTicksNS();
                SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
                if (opt.gpu_parts) gpu_timer.time_part(cmd, 7); // (the clouds first)
                else gpu_timer.time(cmd, scene.dynamic_size, temporal.has_value());
                // --gpu-parts: the part so far submitted, the next in a command buffer of its own.
                const auto next_part = [&](int part) {
                    if (!opt.gpu_parts || !cmd) return;
                    SDL_SubmitGPUCommandBuffer(cmd);
                    cmd = SDL_AcquireGPUCommandBuffer(device);
                    gpu_timer.time_part(cmd, part);
                };
                render::ForwardRenderer::Stats stats;
                scene.draw_own(fr);
                if (gr::Vec3 lo, hi; scene.take_world_change(lo, hi)) fr.world_changed(lo, hi);
                fr.update_clouds(cmd, scene.clouds_lighting(), both); // (a slice of the procedural clouds' cache, both eyes' alike)
                next_part(0);
                fr.upload_lights(cmd, lighting, both);
                {
                    const render::ForwardRenderer::LightStats& ls = fr.light_stats();
                    win.listed += ls.listed, win.in_grid += ls.in_grid, win.near_mean += ls.near_mean, win.grid_ms += ls.build_ms;
                    win.unlit_draws += fr.unlit_draws(), win.lit_draws += fr.lit_draws();
                    win.most = std::max(win.most, ls.most), win.full = std::max(win.full, ls.full);
                    win.list_ms += scene.lights_ms();
                }
                fr.set_lights_per_tile(scene.lights_per_tile());
                fr.set_lights_draw(opt.lights_draw);
                fr.set_motion_cutout_reach(opt.motion_foliage);
                fr.set_join_draws(opt.join_draws);
                fr.set_lights_car(opt.lights_car);
                fr.set_lights_cull_draws(opt.lights_cull_draws);
                fr.set_cars_first(opt.cars_first);
                fr.set_low_forms(scene.low_forms().value_or(opt.low_forms));
                fr.set_lights_bound(opt.lights_bound);
                fr.set_mirror_lights(opt.mirror_lights);
                fr.draw_shadows(cmd, scene.items(), both, lighting, &stats); // once for both eyes, whichever way they are drawn
                fr.draw_puddles(cmd, scene.items(), both, lighting);
                next_part(1);
                fr.draw_reflection(cmd, scene.items(), both, lighting, &stats);
                next_part(2);
                std::optional<render::Mirror> mirror = scene.mirror();
                if (mirror && mirror_temporal && mirror_temporal->mirrors) mirror->temporal = &*mirror_temporal;
                fr.draw_mirror(cmd, scene.items(), mirror ? &*mirror : nullptr, both, lighting, &stats);
                next_part(3);
                // Space warp: the frame's motion and depth (depth 1 at the near plane, 0 infinitely far). A camera cut's
                // frame goes without them, as Meta's guide to space warp has it: the runtime makes no frames from it,
                // which would carry everything across the cut. Its views and the meshes' places are then the next
                // frame's last ones, so the motion after it is that since the cut.
                // (Drawn before the eyes: the lights at low resolution take its depth.)
                bool motion_drawn = false; // into the renderer's own target, its depth in w (fr.motion_texture())
                // The listed meshes' thin parts drawn apart, their depth left to what is behind them, only for the lights
                // at low resolution that are added up at it (ForwardRenderer::set_motion_thin_apart).
                fr.set_motion_thin_apart(scene.lights_low() && views == 2);
                int motion_w = 0, motion_h = 0; // its size
                // The lights at low resolution at a greater detail than x1 (the panel's "Detail"): the motion itself drawn
                // that many times larger a side, the lights added up at its texels (no pass of their own), space warp's
                // targets taking its texels under theirs (render/forward.h MotionEdges::out_w).
                const float lights_scale = scene.lights_low() && views == 2 ? scene.lights_scale() : 1.0f;
                const float motion_scale = opt.lights_own_depth ? 1.0f : std::max(lights_scale, 1.0f);
                // The world's motion drawn once, between the eyes (render/forward.h draw_motion_centre), for a motion of
                // mw x mh: a view as the first eye's, moved to their middle, wide enough to take in what either eye sees
                // farther than kNearest (nearer: the car they sit in, drawn in both views after), at the eyes' texels a
                // degree. `start`: the eyes' reversed depth kNearest ahead.
                const auto motion_from_centre = [&](int mw, int mh, SDL_GPUTextureFormat depth, const render::Views& last_eyes,
                                                    const gr::Mat4& carry, float y_sign, float& start) {
                    if (!opt.motion_centre || views != 2) return false;
                    constexpr float kNearest = 0.8f, kMargin = 0.03f;
                    const gt3r::xr::Eye e0 = session->eye(0), e1 = session->eye(1);
                    const float half = gr::length(both.eye[1] - both.eye[0]) * 0.5f, side = half / kNearest + kMargin;
                    const float tl = std::min(e0.tan_left, e1.tan_left) - side, tr = std::max(e0.tan_right, e1.tan_right) + side;
                    const float td = std::min(e0.tan_down, e1.tan_down) - kMargin, tu = std::max(e0.tan_up, e1.tan_up) + kMargin;
                    const gr::Mat4 eye_proj = e0.projection(scene.near_plane(), render::kFarPlane);
                    const gr::Mat4 widen = gr::frustum(tl, tr, td, tu, scene.near_plane(), render::kFarPlane) * gr::inverse(eye_proj);
                    const auto centre_of = [&](const render::Views& v) {
                        render::Views c = v;
                        const gr::Vec3 mid = (v.eye[0] + v.eye[1]) * 0.5f;
                        c.view_proj[0] = c.view_proj[1] = widen * v.view_proj[0] * gr::translate(v.eye[0] - mid);
                        c.eye[0] = c.eye[1] = mid, c.count = 1;
                        return c;
                    };
                    const int cw = int(std::ceil(float(mw) * (tr - tl) / (e0.tan_right - e0.tan_left)));
                    const int ch = int(std::ceil(float(mh) * (tu - td) / (e0.tan_up - e0.tan_down)));
                    const float* p = eye_proj.m.data();
                    start = (p[10] * -kNearest + p[14]) / (p[11] * -kNearest + p[15]);
                    return fr.draw_motion_centre(cmd, scene.items(), centre_of(both), centre_of(last_eyes), carry, cw, ch, depth, y_sign,
                                                 float(part.w) / float(mw));
                };
                const bool cut = scene.cut();
                if (cut && taa) taa->restart();
                if (cut || (temporal && !taa->has_history())) fr.restart_motion(scene.items());
                const gt3r::xr::Session::SpaceWarpTargets warp =
                    space_warp_ok && !shooting && !cut ? session->space_warp_targets(INFINITY, scene.near_plane())
                                                       : gt3r::xr::Session::SpaceWarpTargets{};
                if (warp.motion && status == 0) {
                    SDL_GPUColorTargetInfo mt{};
                    mt.texture = warp.motion;
                    mt.load_op = SDL_GPU_LOADOP_CLEAR;
                    mt.clear_color = {0, 0, 0, 0};
                    mt.store_op = SDL_GPU_STOREOP_STORE;
                    SDL_GPUDepthStencilTargetInfo md{};
                    md.texture = warp.depth;
                    md.clear_depth = 0;
                    md.load_op = SDL_GPU_LOADOP_CLEAR;
                    md.store_op = SDL_GPU_STOREOP_STORE;
                    md.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
                    md.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
                    // Steady edges: drawn into the renderer's own target, then near things' motion carried past their
                    // outline into the runtime's.
                    const int margin = scene.steady_edges();
                    // Head only: the edges pass, every vector held to what a thing still in the seated space has (none).
                    const bool head_only = scene.head_only_motion();
                    // (that target is temporal antialiasing's motion too)
                    const bool edges = margin > 0 || temporal || head_only || motion_scale > 1.0f;
                    const int mw = std::max(warp.width, int(std::lround(float(warp.width) * motion_scale)));
                    const int mh = std::max(warp.height, int(std::lround(float(warp.height) * motion_scale)));
                    const gr::Mat4 carry = scene_only ? world_from_seated * gr::inverse(last_seated) : gr::Mat4{};
                    const render::Views& last_eyes = scene_only ? both : have_last_views ? last_views : both;
                    float centre_start = 0;
                    const bool from_centre = edges && motion_from_centre(mw, mh, warp.depth_format, last_eyes, carry, motion_y, centre_start);
                    if (SDL_GPURenderPass* pass = edges ? fr.begin_motion_edges(cmd, mw, mh, 2, warp.depth_format)
                                                        : SDL_BeginGPURenderPassWithViews(cmd, &mt, 1, &md, 2)) {
                        const SDL_GPUTextureFormat motion_format = edges ? SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT : warp.motion_format;
                        const float eyes_per_texel = float(part.w) / float(std::max(edges ? mw : warp.width, 1));
                        // From the centre's: the car they sit in, then each eye's world from it where the car is not.
                        const bool carried_only = from_centre && fr.can_reproject_motion();
                        if (carried_only) fr.set_motion_items(render::ForwardRenderer::MotionItems::Carried);
                        fr.draw_motion(cmd, pass, scene.items(), both, last_eyes, carry, motion_format, warp.depth_format, motion_y, eyes_per_texel);
                        fr.set_motion_items(render::ForwardRenderer::MotionItems::All);
                        if (carried_only) fr.reproject_motion(cmd, pass, both, last_eyes, centre_start, motion_y);
                        // (`carried`: scene_only's views are in the seated space, where what the car carries stays put.)
                        const bool known = scene_only || have_last_views;
                        if (!edges) SDL_EndGPURenderPass(pass);
                        else {
                            render::ForwardRenderer::MotionEdges e =
                                head_only ? render::ForwardRenderer::MotionEdges{margin, margin > 0 ? scene.edge_reach() : 0.0f, scene.near_plane(), 1e-4f,
                                                                                  both, both, gr::Mat4{}, motion_y}
                                          : render::ForwardRenderer::MotionEdges{margin, margin > 0 ? scene.edge_reach() : 0.0f, scene.near_plane(),
                                                                                  known ? scene.edge_limit() : 0.0f, both, scene_only ? both : last_views,
                                                                                  scene_only ? gr::Mat4{} : last_seated * gr::inverse(world_from_seated), motion_y};
                            e.slower = !head_only && !scene.edge_near_only();
                            if (mw != warp.width || mh != warp.height) e.out_w = warp.width, e.out_h = warp.height;
                            if (!fr.end_motion_edges(cmd, pass, warp.motion, warp.depth, e))
                                std::fprintf(stderr, "space warp's steady edges: %s\n", SDL_GetError());
                            motion_drawn = true, motion_w = mw, motion_h = mh;
                        }
                    } else {
                        std::fprintf(stderr, "space warp's pass: %s\n", SDL_GetError());
                    }
                }
                // Temporal antialiasing's motion without space warp's: its own (a fifth of the shown size a side, about as
                // space warp's is).
                if (temporal && status == 0 && !warp.motion && taa->has_history()) {
                    const int taa_w = int(std::lround(float((size.shown_w + 4) / 5) * motion_scale)),
                              taa_h = int(std::lround(float((size.shown_h + 4) / 5) * motion_scale));
                    float centre_start = 0;
                    const bool from_centre = motion_from_centre(taa_w, taa_h, depth_format, last_views, gr::Mat4{}, 1.0f, centre_start);
                    if (SDL_GPURenderPass* pass = fr.begin_motion_edges(cmd, taa_w, taa_h, 2, depth_format)) {
                        const bool carried_only = from_centre && fr.can_reproject_motion();
                        if (carried_only) fr.set_motion_items(render::ForwardRenderer::MotionItems::Carried);
                        fr.draw_motion(cmd, pass, scene.items(), both, last_views, gr::Mat4{}, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT,
                                       depth_format, 1.0f, float(part.w) / float(taa_w));
                        fr.set_motion_items(render::ForwardRenderer::MotionItems::All);
                        if (carried_only) fr.reproject_motion(cmd, pass, both, last_views, centre_start, 1.0f); // (where the car is not)
                        fr.end_motion(pass);
                        motion_drawn = true, motion_w = taa_w, motion_h = taa_h;
                    } else {
                        taa->restart();
                    }
                }
                next_part(4);
                // The lights at low resolution, from the motion's depth (render/forward.h draw_lights_low; at a greater detail
                // than x1 the motion drawn larger, above), or (--lights-own-depth, an experiment for comparisons) from a depth
                // pass of their own at that size, drawn after the motion's (whose last places are then already this frame's:
                // its own motion is not used).
                const bool lights_low = scene.lights_low() && motion_drawn && views == 2;
                if (const float scale = lights_scale; lights_low && opt.lights_own_depth && scale != 1.0f) {
                    const int lw = std::max(16, int(std::lround(float(motion_w) * scale))), lh = std::max(16, int(std::lround(float(motion_h) * scale)));
                    if (SDL_GPURenderPass* pass = fr.begin_lights_depth(cmd, lw, lh, 2, depth_format)) {
                        fr.draw_motion(cmd, pass, scene.items(), both, both, gr::Mat4{}, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, depth_format,
                                       1.0f, float(part.w) / float(lw));
                        fr.end_lights_depth(pass);
                    }
                }
                if (gr::Mat4 car; lights_low && opt.lights_low_car && scene.car_placement(car)) fr.set_lights_low_car(car);
                fr.set_ground_lights(scene.ground_lights(opt.ground_lights) ? opt.ground_levels : 0, opt.ground_size, opt.ground_half, opt.ground_test);
                fr.set_ground_show(scene.ground_show(opt.ground_show));
                fr.set_ground_cull(opt.lights_ground_cull);
                {
                    int fine[2] = {opt.lights_low_fine[0], opt.lights_low_fine[1]};
                    scene.lights_fine(fine);
                    fr.set_lights_low_fine(fine[0], fine[1]);
                }
                if (!(lights_low && fr.draw_lights_low(cmd, both, part.w, part.h))) fr.lights_low_off();
                else fr.prepare_ground(cmd, both, scene.items(), depth_format);
                next_part(5);
                for (int pass_eye = 0; pass_eye < (views == 2 ? 1 : 2); ++pass_eye) {
                    SDL_GPUColorTargetInfo ct{};
                    ct.texture = msaa ? color_ms : drawn_into;
                    ct.layer_or_depth_plane = Uint32(views == 2 ? 0 : pass_eye);
                    ct.load_op = SDL_GPU_LOADOP_CLEAR;
                    ct.clear_color = {0.42f, 0.55f, 0.70f, 1.0f};
                    ct.store_op = msaa ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
                    ct.resolve_texture = msaa ? drawn_into : nullptr;
                    ct.resolve_layer = ct.layer_or_depth_plane;
                    SDL_GPUDepthStencilTargetInfo dt{};
                    dt.texture = depth;
                    dt.layer = Uint8(ct.layer_or_depth_plane);
                    dt.clear_depth = 0; // reversed depth
                    dt.load_op = SDL_GPU_LOADOP_CLEAR;
                    dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
                    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
                    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
                    if (foveated && !shooting) session->use_foveation(cmd);
                    if (part != size) render::render_part(cmd, part.w, part.h);
                    SDL_GPURenderPass* pass = views == 2 ? SDL_BeginGPURenderPassWithViews(cmd, &ct, 1, &dt, 2)
                                                         : SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
                    if (!pass) {
                        std::fprintf(stderr, "render pass: %s\n", SDL_GetError());
                        status = 1;
                        break;
                    }
                    render::Views this_pass = jittered; // a pass per eye: that eye alone
                    if (views == 1) {
                        this_pass.view_proj[0] = both.view_proj[pass_eye];
                        this_pass.eye[0] = both.eye[pass_eye];
                        this_pass.count = 1;
                    }
                    fr.draw(cmd, pass, scene.items(), this_pass, lighting, &stats);
                    SDL_EndGPURenderPass(pass);
                }
                if (temporal || shooting) fr.meter_eye(cmd, drawn_into, part.w, part.h, both, lighting); // (the runtime's own cannot be read)
                next_part(6);
                // Temporal antialiasing: with space warp's motion, else its own.
                if (temporal && status == 0) {
                    if (!taa->resolve(cmd, fr.motion_texture(), both, last_views, target, *temporal)) {
                        std::fprintf(stderr, "temporal antialiasing: %s\n", SDL_GetError());
                        status = 1;
                    }
                }
                if (loading && status == 0) loading->draw_over(cmd, target, part.shown_w, part.shown_h);
                last_seated = world_from_seated;
                last_views = both, have_last_views = true;
                const bool timed = opt.gpu_time && frame % 10 == 5;
                if (timed) {
                    const Uint64 t1 = SDL_GetTicksNS();
                    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
                    SDL_WaitForGPUFences(device, true, &fence, 1);
                    SDL_ReleaseGPUFence(device, fence);
                    gpu_ms += double(SDL_GetTicksNS() - t1) / 1e6, ++gpu_frames;
                    cpu_ms += double(t1 - t0) / 1e6, ++cpu_frames;
                    win.record += double(t1 - t0) / 1e6;
                } else {
                    SDL_SubmitGPUCommandBuffer(cmd);
                    const double ms = double(SDL_GetTicksNS() - t0) / 1e6;
                    cpu_ms += ms, ++cpu_frames, win.record += ms;
                }
                draws = stats.draws, reflection_draws = stats.reflection_draws;
                win.triangles += double(stats.triangles), win.shadow_triangles += double(stats.shadow_triangles), win.shadow_cascades += stats.shadow_cascades, ++win.drawn;
                if (shooting) {
                    std::string path = asked ? openac::user_data_folder() + "/shot-" + std::to_string(drawn) + ".png" : opt.shot;
                    if (!asked && opt.shot_count > 1) {
                        const size_t dot = path.rfind('.');
                        path = path.substr(0, dot) + "_" + std::to_string(drawn) + (dot == std::string::npos ? "" : path.substr(dot));
                    }
                    if (!write_eyes(device, shot_target, format, part.shown_w, part.shown_h, path)) {
                        std::fprintf(stderr, "the picture cannot be written to %s\n", path.c_str());
                        if (!asked) status = 1;
                    } else {
                        std::printf("both eyes written to %s\n", path.c_str());
                        if (asked) SDL_Log("headset: both eyes written to %s", path.c_str());
                    }
                }
                if (++drawn == 1) tell_launcher("ready");
            }
            if (began - window_start >= 5000000000ull && win.frames > 0) {
                const double n = win.frames;
                char line[320];
                const double d = std::max(win.drawn, 1);
                std::snprintf(line, sizeof line,
                              "%.0f fps (%.0f Hz), %d late; update %.2f ms, record %.2f ms, %d draws (reflection %d), %.2fM triangles (shadows %.2fM, the track's maps drawn %.1f times a second); game time x%.2f",
                              n / win.frame, 1.0 / interval, win.late, win.update / n, win.record / n, draws, reflection_draws, win.triangles / d / 1e6,
                              win.shadow_triangles / d / 1e6, double(win.shadow_cascades) / win.frame, win.moved / win.frame);
                SDL_Log("headset: %s", line);
                if (win.loads > 0)
                    SDL_Log("headset: GPU %.1f ms (compositor %.1f), %.0f%% busy; eyes at %.2f", win.gpu / win.loads, win.compositor / win.loads,
                            100 * win.busy / win.loads, win.size / n);
                else if (dynamic_on)
                    SDL_Log("headset: eyes at %.2f", win.size / n);
                if (!win.gpu_times.empty()) {
                    std::vector<float>& t = win.gpu_times;
                    std::sort(t.begin(), t.end());
                    SDL_Log("headset: frames on the GPU %.1f ms, a tenth over %.1f, most %.1f (%zu timed)%s", double(t[t.size() / 2]),
                            double(t[t.size() * 9 / 10]), double(t.back()), t.size(), gpu_clock().c_str());
                }
                if (!win.parts[5].empty()) {
                    std::string each;
                    double sum = 0;
                    for (size_t i = 0; i < win.parts.size(); ++i) {
                        std::vector<float>& t = win.parts[i];
                        if (t.empty()) continue;
                        std::sort(t.begin(), t.end());
                        const double median = t[t.size() / 2];
                        sum += median;
                        char one[64];
                        std::snprintf(one, sizeof one, "%s%s %.2f (%.2f)", each.empty() ? "" : ", ", kParts[i], median, double(t[t.size() * 9 / 10]));
                        each += one;
                    }
                    SDL_Log("headset: GPU parts, median (a tenth over) ms: %s; %.1f in all, eyes at %.2f%s", each.c_str(), sum, win.size / n,
                            gpu_clock().c_str());
                }
                if (win.listed > 0) {
                    const std::string look = scene.look();
                    SDL_Log("headset: lights %.0f listed, %.0f in the grid; %.1f a tile about the eyes, most %d in a tile, %d tiles full; "
                            "%.2f ms to list, %.2f ms to grid; look %s; at most %d a tile%s%s",
                            win.listed / d, win.in_grid / d, win.near_mean / d, win.most, win.full, win.list_ms / d, win.grid_ms / d, look.c_str(),
                            scene.lights_per_tile(), !scene.lights_low() ? "" : scene.lights_scale() == 1.0f ? ", at low resolution" : scene.low_detail().c_str(),
                            opt.lights_draw > 0 ? (", the eyes' by the draw, " + std::to_string(opt.lights_draw) + " at most").c_str() : "");
                }
                if (const std::string cars = scene.cars_shown(); !cars.empty()) SDL_Log("headset: cars %s", cars.c_str());
                {
                    // What each pass draws, by whose it is, thousands of triangles (and draws) a frame.
                    const render::ForwardRenderer::Tally t = fr.take_tally();
                    static constexpr const char* kPass[] = {"eyes", "motion", "shadows", "mirrors", "reflection"};
                    std::string each;
                    for (int k = 0; k < t.kPasses; ++k) {
                        char one[128];
                        std::snprintf(one, sizeof one, "%s%s %.0f %.0f %.0f (%.0f %.0f %.0f)", k ? "; " : "", kPass[k], double(t.triangles[k][0]) / d / 1e3,
                                      double(t.triangles[k][1]) / d / 1e3, double(t.triangles[k][2]) / d / 1e3, t.draws[k][0] / d, t.draws[k][1] / d, t.draws[k][2] / d);
                        each += one;
                    }
                    SDL_Log("headset: thousand triangles (draws), own car, other cars, track: %s", each.c_str());
                }
                if (opt.lights_cull_draws)
                    SDL_Log("headset: draws without the lights' code %.0f, with them %.0f (the eyes' opaque and cut-out)", win.unlit_draws / d,
                            win.lit_draws / d);
                {
                    // Where the seat is (for finding a place again: --place x,y,z,degrees puts the car there, so heading).
                    const gr::Mat4 at = scene.world_from_seated();
                    const float degrees = std::atan2(-at.m[8], -at.m[10]) * 180.0f / 3.14159265f;
                    SDL_Log("headset: the seat at %.1f,%.1f,%.1f heading %.0f degrees", double(at.m[12]), double(at.m[13]), double(at.m[14]),
                            double(degrees));
                }
                const std::string ui = scene.ui_timing();
                SDL_Log("headset: panel %.3f ms a frame (most %.3f)%s%s", win.hud / n, win.hud_most, ui.empty() ? "" : "; ",
                        ui.c_str());
                frame_values.known = true, frame_values.rate = n / win.frame, frame_values.update = win.update / n;
                frame_values.record = win.record / n, frame_values.panel = win.hud / n;
                win = {};
                window_start = began;
            }
            // The canvas: the panel over the eyes, transparent but for the HUD and the debug HUD.
            const Uint64 panel_start = SDL_GetTicksNS();
            SDL_SetRenderTarget(r, session->canvas());
            SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
            SDL_RenderClear(r);
            const Uint64 now = SDL_GetTicksNS();
            scene.hud(r, session->canvas_width(), session->canvas_height(), frame_values, *session,
                      last_hud ? double(now - last_hud) / 1e9 : interval);
            last_hud = now;
            if (!opt.shot_panel.empty() && drawn == opt.shot_frame + 1) // (drawn: this frame's eyes too)
                std::printf(write_target(r, opt.shot_panel) ? "the panel written to %s\n" : "the panel cannot be written to %s\n", opt.shot_panel.c_str());
            SDL_SetRenderTarget(r, nullptr);
            SDL_RenderPresent(r);
            const double panel_ms = double(SDL_GetTicksNS() - panel_start) / 1e6;
            last_cpu_ms = double(SDL_GetTicksNS() - began) / 1e6;
            win.hud += panel_ms, win.hud_most = std::max(win.hud_most, panel_ms);
            gpu->frame_presented();
            session->end_frame();
            if (scene.leave()) break;
            if (scene.start_again()) {
                status = kStartAgain;
                break;
            }
            if (status != 0 || (opt.frames > 0 && drawn >= opt.frames)) break;
        }
        std::printf("%d frames drawn, %d draws a frame: recording %.3f ms a frame", drawn, draws, cpu_frames ? cpu_ms / cpu_frames : 0.0);
        if (gpu_frames) std::printf(", GPU %.3f ms (submit to done, %d frames)", gpu_ms / gpu_frames, gpu_frames);
        std::printf("\n");
        SDL_WaitForGPUIdle(device);
        drop_spare();
        scene.release();
    }
    if (color_ms) SDL_ReleaseGPUTexture(device, color_ms);
    if (depth) SDL_ReleaseGPUTexture(device, depth);
    if (shot_target) SDL_ReleaseGPUTexture(device, shot_target);
    return status;
}

} // namespace

int run_headset(const gt3r::scene::Model& model, const HeadsetOptions& opt) {
    if (!start_sdl()) return 1;
    int status = 1;
    {
        ModelScene scene(model, opt.copies);
        if (std::optional<Headset> headset = open_headset(opt, false)) status = run(*headset, scene, opt);
    }
    SDL_Quit();
    return status;
}

int run_headset_drive(const DriveOptions& drive_options, const HeadsetOptions& opt) {
    DriveOptions d = drive_options;
    HeadsetOptions o = opt;
    for (;;) {
        if (!start_sdl()) return 1;
        int status = 1;
        {
            // The drive read on its own thread while the headset starts, then shows the loading screen.
            tell_launcher("reading");
            const Uint64 began = SDL_GetTicksNS();
            std::unique_ptr<Drive> drive;
            std::atomic<bool> read{false};
            std::thread reader([&] {
                try {
                    drive = Drive::load(d);
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "the drive cannot be read: %s\n", e.what());
                }
                read = true;
            });
            std::optional<Headset> headset = open_headset(o, true);
            std::unique_ptr<LoadingScreen> loading;
            if (headset) {
                loading = std::make_unique<LoadingScreen>(*headset->gpu, *headset->session, o.views == 2 && headset->session->multiview());
                const auto held = [&] { return double(SDL_GetTicksNS() - began) * 1e-9 < o.loading_hold; };
                while ((!read || held()) && !loading->closed()) loading->frame();
            }
            reader.join();
            if (headset && loading->closed()) {
                std::printf("closed by the system while loading\n");
                status = 0;
            } else if (headset && !drive) {
                status = kDriveUnread;
            } else if (headset) {
                std::printf("the loading screen: %d frames in the %.1f s the drive was read, the longest %.0f ms\n", loading->frames(),
                            double(SDL_GetTicksNS() - began) * 1e-9, loading->longest_ms());
                tell_launcher("starting");
                DriveScene scene(std::move(drive), d, o);
                scene.use_in_session(*headset->session);
                for (const SDL_Event& e : loading->pads()) scene.event(e, *headset->session);
                status = run(*headset, scene, o, std::move(loading));
                if (status == kStartAgain) d = scene.next_options, o = scene.chosen;
            }
        }
        SDL_Quit();
        if (status != kStartAgain) return status;
        // The session again, at the new resolution: the drive read again (its GPU copies went with the device).
        std::printf("the headset's session again: %.2f of its resolution\n", double(o.eye_scale));
    }
}

} // namespace openac::app

#else

#include "drive.h"

#include <cstdio>

namespace openac::app {

int run_headset(const gt3r::scene::Model&, const HeadsetOptions&) {
    std::fprintf(stderr, "this build has no VR (configure with -DGT3R_XR=ON)\n");
    return 1;
}

int run_headset_drive(const DriveOptions&, const HeadsetOptions&) {
    std::fprintf(stderr, "this build has no VR (configure with -DGT3R_XR=ON)\n");
    return 1;
}

} // namespace openac::app

#endif
