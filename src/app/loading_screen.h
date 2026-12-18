#pragma once
// What the headset shows while a drive is read and put on the GPU (docs/DRIVING.md "The loading screen"): a dark blue floor
// under the night, meeting in a soft, hazy horizon all the way round, open-ac's logo ahead at eye level and a spinner beside it.
// The floor, the night and the haze are drawn into the eyes (shaders/loading.vert, loading.frag), the logo and the spinner each a layer of
// its own over them (session_picture.h).
//
// Its frames are drawn on the GPU's thread: one after another while the drive is read on a thread of its own (frame()),
// and between the uploads after it (due_frame(), as the GPU context's meanwhile). Then it leaves (leave()): drawn over the
// drive's own frames (draw_over()), the logo fades, then the night clears to the drive's own fog
// of its color, which turns to the weather's as it opens outward from the player (fog(), Drive::set_fades).

#if GT3R_XR

#include "session_picture.h"

#include "render/gpu_context.h"
#include "xr/xr_session.h"

#include <SDL3/SDL.h>

#include <vector>

namespace openac::app {

class LoadingScreen {
public:
    // `multiview`: both eyes in one pass.
    LoadingScreen(gt3r::render::GpuContext& gpu, gt3r::xr::Session& session, bool multiview);
    ~LoadingScreen();
    LoadingScreen(const LoadingScreen&) = delete;
    LoadingScreen& operator=(const LoadingScreen&) = delete;

    // The events come since the last, and the headset's next frame (waited for; none while its session does not run).
    void frame();
    // The same, when the last one is long enough ago: waiting for the headset takes from the uploads.
    void due_frame();
    // The system closed the app, or the headset's session ends.
    bool closed() const { return closed_ || session_.exit_requested(); }
    // The pads that came and went meanwhile, for the drive's input (its other events, pressed at nothing, are let go).
    const std::vector<SDL_Event>& pads() const { return pads_; }
    // The player looks at the logo, within about 10 degrees.
    bool looked_at() const;
    // From the next frame on the drive's frames show, with this over them. `recentered`: the seated space centers on the
    // head at that frame (the logo keeps its place in the room).
    void leave(bool recentered);
    // Leaving, each frame: `dt` seconds on (a long first frame skips none of it).
    void advance(double dt);
    // Over the drive's eyes, drawn into the top left `width` x `height` of `eyes` by `cmd`; the logo shown with them.
    void draw_over(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* eyes, int width, int height);
    // How closed the drive's fog still is, 1 (about the eyes) to 0 (open); gone: at 0.
    float fog() const;
    bool gone() const { return fog() <= 0; }
    static constexpr float kOpen = 1.15f; // s the fog takes to open
    static constexpr gt3r::render::Vec3 kFog{8 / 255.0f, 36 / 255.0f, 100 / 255.0f}; // its color as it begins (display space)
    static constexpr float kTurning = 0.5f; // s from there that its color takes to turn from kFog to the weather's fog
    // How much of kFog is left in it, 1 to 0, with the fog so closed (fog()).
    static float blue(float fog);
    int frames() const { return frames_; }
    // The longest from one frame to the next so far, ms (the spinner stood still for it).
    double longest_ms() const { return double(longest_) / 1e6; }

private:
    void draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* eyes, int width, int height);
    void show_pictures();
    gt3r::render::GpuContext& gpu_;
    gt3r::xr::Session& session_;
    const bool multiview_;
    SDL_GPUGraphicsPipeline* pipeline_ = nullptr;
    SessionPicture logo_, spinner_;
    std::vector<SDL_Event> pads_;
    bool closed_ = false;
    int frames_ = 0;
    gt3r::s64 first_shown_ = 0; // the first frame's display time
    float seconds_ = 0;         // this frame's since it
    float leaving_ = -1;        // seconds since leave() (below 0: not yet)
    gt3r::render::Vec3 moved_{}; // where the seated space centers after leave(), in the one before, and its heading there
    float turned_ = 0;
    Uint64 last_ = 0;           // when the last frame was done
    Uint64 last_drawn_ = 0, longest_ = 0;
};

} // namespace openac::app

#endif
