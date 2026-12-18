#include "loading_screen.h"

#if GT3R_XR

#include "openac/render/shaders/generated/loading_frag.h"
#include "openac/render/shaders/generated/loading_vert.h"
#include "openac/render/shaders/generated/loading_vert_multiview.h"

#include "base/log.h"
#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace openac::app {

namespace gr = gt3r::render;

namespace {

constexpr float kPi = 3.14159265f;
// The logo and the spinner beside it, together centered ahead at the eyes' height: so far away, the whole so wide (m).
constexpr float kAway = 4.2f, kWide = 2.5f;
// Their sizes side by side, in the logo's pixels: the gap between them and the spinner's width.
constexpr float kGap = 100, kSpinner = 150;
constexpr float kTurn = 1.1f;   // the spinner's turn, s
constexpr float kFadeIn = 0.6f; // s
// Leaving, s: the drive's first frames covered whole (its longest), the logo's fade, the night's clearing, and when the drive's
// fog begins to open (kOpen).
constexpr float kHold = 0.2f, kLogoFade = 0.3f, kClearFrom = 0.35f, kClear = 0.45f, kOpenFrom = 0.45f;
constexpr Uint64 kBetween = 28'000'000; // between the uploads, a frame so long after the last (ns)

float eased(float t) { return t = std::clamp(t, 0.0f, 1.0f), t * t * (3 - 2 * t); }

} // namespace

LoadingScreen::LoadingScreen(gr::GpuContext& gpu, gt3r::xr::Session& session, bool multiview)
    : gpu_(gpu), session_(session), multiview_(multiview) {
    namespace sh = render::shaders;
    const gr::ShaderCode vert = multiview ? gr::ShaderCode{sh::loading_vert_multiview_spv, sizeof(sh::loading_vert_multiview_spv), nullptr, nullptr, nullptr, nullptr}
                                          : gr::ShaderCode{sh::loading_vert_spv, sizeof(sh::loading_vert_spv), nullptr, nullptr, nullptr, nullptr};
    const gr::ShaderCode frag{sh::loading_frag_spv, sizeof(sh::loading_frag_spv), nullptr, nullptr, nullptr, nullptr};
    SDL_GPUShader* vs = gpu.create_shader(vert, true, 0, 1);
    SDL_GPUShader* fs = gpu.create_shader(frag, false, 0, 1);
    if (vs && fs) {
        SDL_GPUColorTargetDescription color{};
        color.format = session.eye_format();
        SDL_GPUColorTargetBlendState& b = color.blend_state; // (its cover over the drive, 1 while there is none)
        b.enable_blend = true;
        b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA, b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pi.target_info.color_target_descriptions = &color;
        pi.target_info.num_color_targets = 1;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (multiview) {
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, 2);
        }
#endif
        pipeline_ = SDL_CreateGPUGraphicsPipeline(gpu.device(), &pi);
        if (pi.props) SDL_DestroyProperties(pi.props);
    }
    if (!pipeline_) LOG_WARN("the loading screen's pipeline: %s", SDL_GetError());
    for (SDL_GPUShader* s : {vs, fs})
        if (s) SDL_ReleaseGPUShader(gpu.device(), s);
    logo_ = session_picture(session, "loading/logo.png");
    spinner_ = session_picture(session, "loading/spinner.png");
}

LoadingScreen::~LoadingScreen() {
    if (pipeline_) SDL_ReleaseGPUGraphicsPipeline(gpu_.device(), pipeline_);
}

bool LoadingScreen::looked_at() const {
    const gr::Vec3 ahead = gr::normalize(session_.head().matrix().transform_point({0, 0, -1}) - session_.head().pos);
    return ahead.z < -std::cos(10 * kPi / 180) * std::sqrt(std::max(1 - ahead.y * ahead.y, 0.0f)) && std::fabs(ahead.y) < 0.35f;
}

void LoadingScreen::due_frame() {
    if (SDL_GetTicksNS() - last_ >= kBetween) frame();
}

void LoadingScreen::frame() {
    for (SDL_Event e; SDL_PollEvent(&e);) {
        closed_ |= e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_TERMINATING;
        if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED) pads_.push_back(e);
    }
    session_.poll();
    if (closed()) return;
    if (!session_.begin_frame()) {
        SDL_Delay(5);
        last_ = SDL_GetTicksNS();
        return;
    }
    if (!first_shown_) first_shown_ = session_.display_time();
    seconds_ = float(double(session_.display_time() - first_shown_) / 1e9);
    if (SDL_GPUTexture* eyes = session_.eyes_valid() ? session_.eye_array() : nullptr) {
        if (SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu_.device())) {
            draw(cmd, eyes, session_.eye(0).width, session_.eye(0).height);
            SDL_SubmitGPUCommandBuffer(cmd);
        }
        show_pictures();
        ++frames_;
    }
    // The panel over the eyes: clear.
    SDL_Renderer* r = gpu_.renderer2d();
    SDL_SetRenderTarget(r, session_.canvas());
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    SDL_SetRenderTarget(r, nullptr);
    SDL_RenderPresent(r);
    gpu_.frame_presented();
    session_.end_frame();
    last_ = SDL_GetTicksNS();
    if (last_drawn_) longest_ = std::max(longest_, last_ - last_drawn_);
    last_drawn_ = last_;
}

void LoadingScreen::leave(bool recentered) {
    leaving_ = 0;
    if (!recentered) return;
    const gt3r::xr::Pose head = session_.head();
    const gr::Vec3 ahead = head.matrix().transform_point({0, 0, -1}) - head.pos;
    moved_ = head.pos, turned_ = std::atan2(-ahead.x, -ahead.z);
}

void LoadingScreen::advance(double dt) {
    dt = std::min(dt, 0.05);
    seconds_ += float(dt);
    if (leaving_ >= 0) leaving_ += float(dt);
}

float LoadingScreen::fog() const { return leaving_ < 0 ? 1.0f : 1 - std::clamp((leaving_ - kOpenFrom) / kOpen, 0.0f, 1.0f); }

float LoadingScreen::blue(float fog) { return 1 - eased((1 - fog) * kOpen / kTurning); }

void LoadingScreen::draw_over(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* eyes, int width, int height) {
    if (leaving_ >= kClearFrom + kClear) return;
    draw(cmd, eyes, width, height);
    show_pictures();
}

void LoadingScreen::draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* eyes, int width, int height) {
    if (!pipeline_ && leaving_ >= 0) return;
    const SDL_GPUTextureFormat format = session_.eye_format();
    const bool srgb = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    struct {
        gr::Mat4 from_clip[2]; // to the directions in the seated space it began in, per eye
        float eye[2][4] = {};  // the eye there
    } views;
    for (int i = 0; i < 2; ++i) {
        const gt3r::xr::Eye& eye = session_.eye(i);
        gr::Mat4 turn = eye.pose.matrix();
        turn.m[12] = turn.m[13] = turn.m[14] = 0;
        const gr::Vec3 at = gr::rotate_y(turned_).transform_point(eye.pose.pos) + moved_;
        views.eye[i][0] = at.x, views.eye[i][1] = at.y, views.eye[i][2] = at.z;
        views.from_clip[i] = gr::rotate_y(turned_) * gr::inverse(eye.projection(0.05f, 10000) * gr::inverse(turn));
    }
    const float state[4] = {seconds_, srgb ? 1.0f : 0.0f, eased(seconds_ / kFadeIn), leaving_ < 0 ? 0.0f : std::clamp((leaving_ - kClearFrom) / kClear, 0.0f, 1.0f)};
    for (int pass_eye = 0; pass_eye < (multiview_ ? 1 : 2); ++pass_eye) {
        SDL_GPUColorTargetInfo ct{};
        ct.texture = eyes;
        ct.layer_or_depth_plane = Uint32(pass_eye);
        ct.load_op = leaving_ >= 0 ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
        ct.clear_color = {0, 0, 0, 1};
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = multiview_ ? SDL_BeginGPURenderPassWithViews(cmd, &ct, 1, nullptr, 2) : SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (!pass) break;
        if (pipeline_) {
            const SDL_GPUViewport drawn{0, 0, float(width), float(height), 0, 1};
            SDL_SetGPUViewport(pass, &drawn);
            SDL_BindGPUGraphicsPipeline(pass, pipeline_);
            auto seen = views;
            if (pass_eye) seen.from_clip[0] = views.from_clip[1], std::copy_n(views.eye[1], 4, seen.eye[0]);
            SDL_PushGPUVertexUniformData(cmd, 0, &seen, sizeof seen);
            SDL_PushGPUFragmentUniformData(cmd, 0, state, sizeof state);
            SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        }
        SDL_EndGPURenderPass(pass);
    }
}

void LoadingScreen::show_pictures() {
    if (logo_.id < 0 || spinner_.id < 0) return;
    const float pixel = kWide / (float(logo_.width) + kGap + kSpinner);
    const float fade = eased((seconds_ - 0.15f) / kFadeIn) * (leaving_ < 0 ? 1.0f : 1 - eased((leaving_ - kHold) / kLogoFade));
    // Both upright in one plane, the spinner turned in it, clockwise.
    const auto pose = [&](float x, float turn) {
        gt3r::xr::Pose p;
        p.pos = gr::rotate_y(-turned_).transform_point(gr::Vec3{x, 0, -kAway} - moved_);
        const float w = std::cos(turn / 2), k = std::sin(turn / 2);
        const float cy = std::cos(-turned_ / 2), sy = std::sin(-turned_ / 2); // (about y first: where the space turned to)
        p.qw = cy * w, p.qx = sy * k, p.qy = sy * w, p.qz = cy * k;
        return p;
    };
    const float logo = float(logo_.width) * pixel;
    session_.show_picture(logo_.id, pose(-kWide / 2 + logo / 2, 0), logo, fade);
    session_.show_picture(spinner_.id, pose(kWide / 2 - kSpinner * pixel / 2, -2 * kPi * std::fmod(seconds_ / kTurn, 1.0f)), kSpinner * pixel, fade);
}

} // namespace openac::app

#endif
