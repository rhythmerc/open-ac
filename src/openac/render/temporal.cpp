#include "openac/render/temporal.h"

#include "openac/render/shaders/generated/temporal_frag.h"
#include "openac/render/shaders/generated/temporal_frag_history.h"
#include "openac/render/shaders/generated/temporal_frag_steady.h"
#include "openac/render/shaders/generated/temporal_frag_steady_history.h"
#include "openac/render/shaders/generated/temporal_sharpen_frag.h"
#include "openac/render/shaders/generated/temporal_upscale_frag.h"
#include "openac/render/shaders/generated/temporal_upscale_frag_history.h"
#include "openac/render/shaders/generated/temporal_upscale_frag_steady.h"
#include "openac/render/shaders/generated/temporal_upscale_frag_steady_history.h"
#include "openac/render/shaders/generated/temporal_vert.h"
#include "openac/render/shaders/generated/temporal_vert_multiview.h"

#include "base/log.h"

#include <algorithm>
#include <cmath>

namespace openac::render {

namespace {

struct TemporalVertexUniforms {
    float far_last[2][16];
};

struct TemporalFragmentUniforms {
    float size[4];
    float params[4];
    float target[4];
    float drawn[4];  // (these two: temporal_upscale.frag's)
    float jitter[4];
    float last[4];
    float steady[4];      // temporal_steady.glsl's (temporal.frag)
    float steady_more[4];
};

struct TemporalSharpenUniforms {
    float params[4];
};

float halton(unsigned i, unsigned base) {
    float f = 1, r = 0;
    for (; i > 0; i /= base) f /= float(base), r += f * float(i % base);
    return r;
}

// A view with its eye moved to the origin. The eye itself is at clip x, y and w 0 whatever the projection: set, not worked
// out (the track's coordinates are kilometers, and what rounding leaves there bends the nearest depths).
gr::Mat4 centred(const gr::Mat4& vp, const gr::Vec3& eye) {
    gr::Mat4 m = vp;
    m.at(2, 3) = float(double(vp.at(2, 0)) * eye.x + double(vp.at(2, 1)) * eye.y + double(vp.at(2, 2)) * eye.z + double(vp.at(2, 3)));
    m.at(0, 3) = m.at(1, 3) = m.at(3, 3) = 0;
    return m;
}

gr::ShaderCode spirv(const unsigned char* code, size_t size) { return {code, size, nullptr, nullptr, nullptr, nullptr}; }

} // namespace

FrameSize frame_size(int w, int h, float scale, bool temporal, int most_w, int most_h) {
    const float k = std::min({scale, float(most_w) / float(w), float(most_h) / float(h)});
    auto sized = [&](int n, int most) { return k == 1.0f ? n : std::clamp(int(std::lround(float(n) * k)) & ~1, 2, std::max(most, 2)); };
    FrameSize f;
    f.w = sized(w, most_w), f.h = sized(h, most_h);
    const bool enlarged = temporal && k < 1 && scale < 1;
    f.shown_w = enlarged ? std::min(w, most_w) : f.w, f.shown_h = enlarged ? std::min(h, most_h) : f.h;
    return f;
}

FrameSize part_of(const FrameSize& whole, float share, bool upscale) {
    if (share >= 1) return whole;
    auto part = [&](int n) { return std::clamp(int(std::lround(float(n) * share)) & ~1, std::min(2, n), n); };
    if (upscale) return {part(whole.w), part(whole.h), whole.shown_w, whole.shown_h};
    return {part(whole.w), part(whole.h), part(whole.shown_w), part(whole.shown_h)};
}

bool render_part(SDL_GPUCommandBuffer* cmd, int w, int h) {
#ifdef SDL_GPU_RENDER_PASS_AREA
    return SDL_UseGPURenderPassArea(cmd, Uint32(w), Uint32(h));
#else
    (void)cmd, (void)w, (void)h;
    return false;
#endif
}

float sharpen_strength(float sharpen, int w, int shown_w, bool by_size) {
    if (!by_size) return std::clamp(sharpen, 0.0f, 1.0f);
    if (w <= 0 || shown_w <= w) return 0;
    return std::clamp(sharpen, 0.0f, 1.0f) * std::clamp((float(shown_w) / float(w) - 1.0f) / 0.5f, 0.0f, 1.0f);
}

float enlarged_bias(float bias, int w, int shown_w) {
    return shown_w > w ? std::min({bias, -1.0f, std::log2(float(w) / float(shown_w)) - 0.4f}) : bias;
}

unsigned temporal_places(int w, int shown_w) {
    if (shown_w <= w) return 8;
    const float times = float(shown_w) / float(w);
    return unsigned(std::clamp(std::lround(8 * times * times), 16l, 128l));
}

void temporal_jitter(unsigned n, float& x, float& y, unsigned places) {
    const unsigned i = n % places + 1;
    x = halton(i, 2) - 0.5f, y = halton(i, 3) - 0.5f;
}

gr::Mat4 far_reprojection(const gr::Mat4& view_proj, const gr::Vec3& eye, const gr::Mat4& last_view_proj, const gr::Vec3& last_eye) {
    return centred(last_view_proj, last_eye) * gr::inverse(centred(view_proj, eye));
}

Views moved_by(const Views& views, int w, int h, float x, float y) {
    Views out = views;
    for (gr::Mat4& m : out.view_proj)
        for (int k = 0; k < 4; ++k) m.at(0, k) += 2 * x / float(w) * m.at(3, k), m.at(1, k) += 2 * y / float(h) * m.at(3, k);
    return out;
}

float temporal_share(const TemporalOptions& options, float x, float y) {
    // (A Gaussian of 0.47 pixels, as narrow as keeps the picture's detail; the share asked for on average.)
    auto weight = [](float a, float b) { return std::exp(-2.29f * (a * a + b * b)); };
    float mean = 0;
    for (unsigned i = 0; i < 8; ++i) {
        float a = 0, b = 0;
        temporal_jitter(i, a, b);
        mean += weight(a * options.spread, b * options.spread) / 8;
    }
    return std::clamp(options.blend * weight(x, y) / mean, 0.01f, 1.0f);
}

gr::Mat4 still_reprojection(const gr::Mat4& view_proj, const gr::Vec3& eye, const gr::Mat4& last_view_proj) {
    // Both from this frame's eye (in double: the track's coordinates are kilometers).
    gr::Mat4 last = last_view_proj;
    for (int i = 0; i < 4; ++i)
        last.at(i, 3) = float(double(last_view_proj.at(i, 0)) * eye.x + double(last_view_proj.at(i, 1)) * eye.y +
                              double(last_view_proj.at(i, 2)) * eye.z + double(last_view_proj.at(i, 3)));
    return last * gr::inverse(centred(view_proj, eye));
}

TemporalAA::TemporalAA(gr::GpuContext& ctx, SDL_GPUTextureFormat color, bool srgb, int views)
    : ctx_(ctx), format_(color), history_format_(SDL_GPU_TEXTUREFORMAT_R10G10B10A2_UNORM), srgb_(srgb), views_(views > 1 ? 2 : 1) {
    SDL_GPUDevice* device = ctx.device();
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    if (!SDL_GPUTextureSupportsFormat(device, history_format_, SDL_GPU_TEXTURETYPE_2D_ARRAY, usage))
        history_format_ = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
#ifndef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views_ > 1) {
        LOG_WARN("temporal antialiasing: this build's SDL has no multiview");
        return;
    }
#endif
    SDL_GPUSamplerCreateInfo si{};
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_NEAREST;
    point_ = SDL_CreateGPUSampler(device, &si);
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
    linear_ = SDL_CreateGPUSampler(device, &si);
    SDL_GPUTextureCreateInfo ti{};
    ti.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ti.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    ti.usage = usage;
    ti.width = ti.height = ti.num_levels = 1;
    ti.layer_count_or_depth = Uint32(views_);
    still_ = SDL_CreateGPUTexture(device, &ti);
    SDL_GPUShader* vs =
        views_ > 1 ? ctx.create_shader(spirv(shaders::temporal_vert_multiview_spv, sizeof(shaders::temporal_vert_multiview_spv)), true, 0, 1)
                   : ctx.create_shader(spirv(shaders::temporal_vert_spv, sizeof(shaders::temporal_vert_spv)), true, 0, 1);
    // [the frame's size, larger][plain, the second history, the history alone, both]
    const auto fragment = [&](const unsigned char* code, size_t bytes, int samplers) {
        return ctx.create_shader(spirv(code, bytes), false, samplers, 1);
    };
#define OPENAC_TEMPORAL_FS(name, samplers) fragment(shaders::name##_spv, sizeof(shaders::name##_spv), samplers)
    SDL_GPUShader* fs[2][4] = {{OPENAC_TEMPORAL_FS(temporal_frag, 3), OPENAC_TEMPORAL_FS(temporal_frag_steady, 4),
                                OPENAC_TEMPORAL_FS(temporal_frag_history, 3), OPENAC_TEMPORAL_FS(temporal_frag_steady_history, 4)},
                               {OPENAC_TEMPORAL_FS(temporal_upscale_frag, 3), OPENAC_TEMPORAL_FS(temporal_upscale_frag_steady, 4),
                                OPENAC_TEMPORAL_FS(temporal_upscale_frag_history, 3),
                                OPENAC_TEMPORAL_FS(temporal_upscale_frag_steady_history, 4)}};
    SDL_GPUShader* sharpen_fs = OPENAC_TEMPORAL_FS(temporal_sharpen_frag, 1);
#undef OPENAC_TEMPORAL_FS
    const auto pipeline = [&](SDL_GPUShader* f, const SDL_GPUTextureFormat* formats, int count) -> SDL_GPUGraphicsPipeline* {
        if (!vs || !f) return nullptr;
        SDL_GPUColorTargetDescription targets[3] = {};
        for (int t = 0; t < count; ++t) targets[t].format = formats[t];
        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs;
        pi.fragment_shader = f;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        pi.target_info.color_target_descriptions = targets;
        pi.target_info.num_color_targets = Uint32(count);
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views_ > 1) {
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, 2);
        }
#endif
        SDL_GPUGraphicsPipeline* made = SDL_CreateGPUGraphicsPipeline(device, &pi);
        if (pi.props) SDL_DestroyProperties(pi.props);
        return made;
    };
    const SDL_GPUTextureFormat steady = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    for (int k = 0; k < 2; ++k) {
        const SDL_GPUTextureFormat both[3] = {format_, history_format_, steady}, alone[2] = {history_format_, steady};
        pipeline_[k][0] = pipeline(fs[k][0], both, 2);
        pipeline_[k][1] = pipeline(fs[k][1], both, 3);
        pipeline_[k][2] = pipeline(fs[k][2], alone, 1);
        pipeline_[k][3] = pipeline(fs[k][3], alone, 2);
    }
    sharpen_ = pipeline(sharpen_fs, &format_, 1);
    for (auto& row : fs)
        for (SDL_GPUShader* sh : row)
            if (sh) SDL_ReleaseGPUShader(device, sh);
    for (SDL_GPUShader* sh : {vs, sharpen_fs})
        if (sh) SDL_ReleaseGPUShader(device, sh);
    if (!valid() || !still_) LOG_WARN("temporal antialiasing: %s", SDL_GetError());
}

TemporalAA::~TemporalAA() {
    SDL_GPUDevice* device = ctx_.device();
    release_targets();
    if (still_) SDL_ReleaseGPUTexture(device, still_);
    for (auto& row : pipeline_)
        for (SDL_GPUGraphicsPipeline* p : row)
            if (p) SDL_ReleaseGPUGraphicsPipeline(device, p);
    if (sharpen_) SDL_ReleaseGPUGraphicsPipeline(device, sharpen_);
    for (SDL_GPUSampler* s : {linear_, point_})
        if (s) SDL_ReleaseGPUSampler(device, s);
}

void TemporalAA::release_targets() {
    for (SDL_GPUTexture** t : {&color_, &history_[0], &history_[1], &steady_[0], &steady_[1]})
        if (*t) SDL_ReleaseGPUTexture(ctx_.device(), *t), *t = nullptr;
    history_valid_ = steady_valid_ = false;
}

bool TemporalAA::make_steady() {
    if (steady_[0] && steady_[1]) return true;
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ci.width = Uint32(out_w_), ci.height = Uint32(out_h_), ci.layer_count_or_depth = Uint32(views_), ci.num_levels = 1;
    for (SDL_GPUTexture*& t : steady_)
        if (!t) t = SDL_CreateGPUTexture(ctx_.device(), &ci);
    steady_valid_ = false;
    if (steady_[0] && steady_[1]) return true;
    LOG_WARN("temporal antialiasing's second history: %s", SDL_GetError());
    for (SDL_GPUTexture*& t : steady_)
        if (t) SDL_ReleaseGPUTexture(ctx_.device(), t), t = nullptr;
    return false;
}

Views TemporalAA::jittered(const Views& views, int w, int h, const TemporalOptions& options) {
    float& x = jitter_[0];
    float& y = jitter_[1];
    temporal_jitter(step_++, x, y, temporal_places(part_w_, part_out_w_));
    x *= options.spread, y *= options.spread;
    return moved_by(views, w, h, x, y);
}

SDL_GPUTexture* TemporalAA::color(int w, int h, int out_w, int out_h) {
    out_w = std::max(out_w, w), out_h = std::max(out_h, h);
    part_w_ = w, part_h_ = h, part_out_w_ = out_w, part_out_h_ = out_h;
    if (color_ && w == w_ && h == h_ && out_w == out_w_ && out_h == out_h_) return color_;
    release_targets();
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.width = Uint32(w), ci.height = Uint32(h), ci.layer_count_or_depth = Uint32(views_), ci.num_levels = 1;
    ci.format = format_;
    color_ = SDL_CreateGPUTexture(ctx_.device(), &ci);
    ci.format = history_format_;
    ci.width = Uint32(out_w), ci.height = Uint32(out_h);
    for (SDL_GPUTexture*& t : history_) t = SDL_CreateGPUTexture(ctx_.device(), &ci);
    w_ = w, h_ = h, out_w_ = out_w, out_h_ = out_h;
    if (!color_ || !history_[0] || !history_[1]) {
        LOG_WARN("temporal antialiasing's targets: %s", SDL_GetError());
        release_targets();
    }
    return color_;
}

void TemporalAA::use_part(const FrameSize& part) {
    part_w_ = std::min(part.w, w_), part_h_ = std::min(part.h, h_);
    part_out_w_ = std::min(part.shown_w, out_w_), part_out_h_ = std::min(part.shown_h, out_h_);
}

bool TemporalAA::resolve(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* motion, const Views& views, const Views& last_views,
                         SDL_GPUTexture* target, const TemporalOptions& options) {
    if (!valid() || !color_ || !still_) return false;
    const bool history = history_valid_ && motion;
    const int next = 1 - last_;
    const int k = enlarges() ? 1 : 0;
    // The second history and the sharpening, where asked for and possible.
    const bool steady = options.steady() && pipeline_[k][1] && pipeline_[k][3] && make_steady();
    const float strength = sharpen_ ? sharpen_strength(options.sharpen, part_w_, part_out_w_, options.sharpen_by_size) : 0.0f;
    const bool sharpening = strength > 0 && pipeline_[k][2] && pipeline_[k][3];
    SDL_GPUColorTargetInfo ct[3] = {};
    int targets = 0;
    if (!sharpening) ct[targets++].texture = target;
    ct[targets++].texture = history_[next];
    if (steady) ct[targets++].texture = steady_[next];
    for (SDL_GPUColorTargetInfo& t : ct) {
        t.load_op = SDL_GPU_LOADOP_DONT_CARE; // each pixel written
        t.store_op = SDL_GPU_STOREOP_STORE;
    }
    const bool part = part_out_w_ != out_w_ || part_out_h_ != out_h_;
    if (part && !render_part(cmd, part_out_w_, part_out_h_)) return false;
    const auto begin = [&](const SDL_GPUColorTargetInfo* info, int count) {
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views_ > 1) return SDL_BeginGPURenderPassWithViews(cmd, info, Uint32(count), nullptr, 2);
#endif
        return SDL_BeginGPURenderPass(cmd, info, Uint32(count), nullptr);
    };
    SDL_GPURenderPass* pass = begin(ct, targets);
    if (!pass) return false;
    TemporalVertexUniforms vu{};
    for (int v = 0; v < 2; ++v) {
        const int e = views.count > 1 ? v : 0;
        const gr::Mat4 m = history ? far_reprojection(views.view_proj[e], views.eye[e], last_views.view_proj[e], last_views.eye[e]) : gr::Mat4{};
        for (int k = 0; k < 16; ++k) vu.far_last[v][k] = m.m[size_t(k)];
    }
    TemporalFragmentUniforms fu{};
    fu.size[0] = float(part_out_w_), fu.size[1] = float(part_out_h_), fu.size[2] = 1.0f / fu.size[0], fu.size[3] = 1.0f / fu.size[1];
    fu.drawn[0] = float(part_w_), fu.drawn[1] = float(part_h_), fu.drawn[2] = 1.0f / float(w_), fu.drawn[3] = 1.0f / float(h_);
    fu.last[0] = float(history ? last_out_w_ : part_out_w_), fu.last[1] = float(history ? last_out_h_ : part_out_h_);
    fu.last[2] = 1.0f / float(out_w_), fu.last[3] = 1.0f / float(out_h_);
    fu.jitter[0] = jitter_[0], fu.jitter[1] = -jitter_[1];
    fu.jitter[2] = std::max(options.share_speed, 0.0f), fu.jitter[3] = std::max(options.box_falloff, 0.0f);
    fu.target[2] = options.clip ? 1.0f : 0.0f;
    // (Enlarged, each pixel has its own distance from the samples, and its share by it.)
    fu.params[0] = enlarges() ? options.blend : temporal_share(options, jitter_[0], jitter_[1]);
    fu.params[1] = std::max(options.clamp, 0.0f);
    fu.params[2] = options.sharp ? 1.0f : 0.0f;
    fu.params[3] = history ? 1.0f : 0.0f;
    fu.target[0] = srgb_ ? 1.0f : 0.0f;
    fu.target[1] = options.moving ? 1.0f : 0.0f;
    fu.steady[0] = options.keep_flicker ? 1.0f : 0.0f;
    fu.steady[1] = options.lock_thin ? 1.0f : 0.0f;
    fu.steady[2] = options.settle ? 1.0f : 0.0f;
    fu.steady[3] = light_change_;
    fu.steady_more[0] = history && steady_valid_ ? 1.0f : 0.0f;
    // (A lock lasts about ten times the jitter's round: FSR 3.1's.)
    fu.steady_more[2] = 0.1f / float(temporal_places(part_w_, part_out_w_));
    fu.steady_more[3] = float(part_out_w_) / float(std::max(part_w_, 1));
    SDL_BindGPUGraphicsPipeline(pass, pipeline_[k][(steady ? 1 : 0) | (sharpening ? 2 : 0)]);
    const SDL_GPUTextureSamplerBinding tb[4] = {{color_, enlarges() ? linear_ : point_},
                                                {history_[last_], linear_},
                                                {history ? motion : still_, linear_},
                                                {steady ? steady_[last_] : nullptr, linear_}};
    SDL_BindGPUFragmentSamplers(pass, 0, tb, steady ? 4 : 3);
    SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
    SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof(fu));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    if (sharpening) {
        // The target from the history just written.
        SDL_GPUColorTargetInfo out{};
        out.texture = target;
        out.load_op = SDL_GPU_LOADOP_DONT_CARE;
        out.store_op = SDL_GPU_STOREOP_STORE;
        if (part && !render_part(cmd, part_out_w_, part_out_h_)) return false;
        SDL_GPURenderPass* sharp = begin(&out, 1);
        if (!sharp) return false;
        TemporalSharpenUniforms su{};
        su.params[0] = strength, su.params[1] = srgb_ ? 1.0f : 0.0f;
        su.params[2] = float(part_out_w_), su.params[3] = float(part_out_h_);
        SDL_BindGPUGraphicsPipeline(sharp, sharpen_);
        const SDL_GPUTextureSamplerBinding hb{history_[next], point_};
        SDL_BindGPUFragmentSamplers(sharp, 0, &hb, 1);
        SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
        SDL_PushGPUFragmentUniformData(cmd, 0, &su, sizeof(su));
        SDL_DrawGPUPrimitives(sharp, 3, 1, 0, 0);
        SDL_EndGPURenderPass(sharp);
    }
    last_ = next, history_valid_ = true, steady_valid_ = steady;
    last_out_w_ = part_out_w_, last_out_h_ = part_out_h_;
    light_change_ = 0;
    return true;
}

} // namespace openac::render
