#pragma once
// The forward renderer, first pass: a model's opaque, alpha-tested and blended primitives, textured, lit by one sun and
// an ambient term, into one view or into a headset's two eyes in one pass (multiview: SDL_BeginGPURenderPassWithViews,
// a target of two layers). Depth is reversed (the engine's render::frustum): clear it to 0.

#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "render/math3d.h"

#include <SDL3/SDL.h>

namespace openac::render {

class ForwardRenderer {
public:
    struct Target {
        SDL_GPUTextureFormat color = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUTextureFormat depth = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        SDL_GPUSampleCount samples = SDL_GPU_SAMPLECOUNT_1;
        bool srgb = false; // the color target encodes sRGB itself: colours are decoded to linear before it
        Uint32 views = 1;  // 2: multiview passes (the device's SDL_PROP_GPU_DEVICE_MAX_VIEWS_NUMBER >= 2)
    };
    ForwardRenderer(gt3r::render::GpuContext& ctx, const Target& target);
    ~ForwardRenderer();
    ForwardRenderer(const ForwardRenderer&) = delete;
    ForwardRenderer& operator=(const ForwardRenderer&) = delete;
    bool valid() const { return opaque_ && blended_; }

    // Into an open pass on a target like the constructor's: the model placed by `model_to_world`. `view_proj`: each
    // eye's world -> clip; `eye`: the one a one-view pass draws (a multiview pass draws both).
    struct Stats {
        int draws = 0;
    };
    void draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const gt3r::render::GpuModel& model,
              const gt3r::render::Mat4& model_to_world, const gt3r::render::Mat4 view_proj[2], int eye, Stats* stats = nullptr);

private:
    gt3r::render::GpuContext& ctx_;
    Target target_;
    SDL_GPUGraphicsPipeline* opaque_ = nullptr;  // depth written; alpha test by the uniforms
    SDL_GPUGraphicsPipeline* blended_ = nullptr; // alpha blended, depth tested, not written
};

} // namespace openac::render
