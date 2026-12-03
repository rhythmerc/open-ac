#pragma once
// The forward renderer, first pass: models' opaque, alpha-tested and blended primitives, textured, lit by one sun
// (diffuse and specular) and an ambient light with each material's own weights (scene::Material: ambient, diffuse,
// specular, shininess, emission), into one view or into a headset's two eyes in one pass (multiview:
// SDL_BeginGPURenderPassWithViews, a target of two layers). Meshes outside every view are skipped; blended meshes are
// drawn after the opaque ones, farthest first. Depth is reversed (the engine's render::frustum): clear it to 0.

#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "render/math3d.h"

#include <SDL3/SDL.h>

#include <vector>

namespace openac::render {

namespace gr = gt3r::render;

// The views a pass draws: one, or a headset's two eyes in a multiview pass.
struct Views {
    gr::Mat4 view_proj[2]; // world -> clip
    gr::Vec3 eye[2];       // the eyes in the world
    int count = 1;
};

struct Lighting {
    gr::Vec3 sun{0.35f, 0.85f, 0.4f}; // towards the sun (normalized on use)
    float sun_strength = 1.0f;
    gr::Vec3 ambient{0.45f, 0.5f, 0.55f};
};

class ForwardRenderer {
public:
    struct Target {
        SDL_GPUTextureFormat color = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUTextureFormat depth = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        SDL_GPUSampleCount samples = SDL_GPU_SAMPLECOUNT_1;
        bool srgb = false; // the color target encodes sRGB itself (else the shader encodes)
        Uint32 views = 1;  // 2: multiview passes (the device's SDL_PROP_GPU_DEVICE_MAX_VIEWS_NUMBER >= 2)
    };
    ForwardRenderer(gr::GpuContext& ctx, const Target& target);
    ~ForwardRenderer();
    ForwardRenderer(const ForwardRenderer&) = delete;
    ForwardRenderer& operator=(const ForwardRenderer&) = delete;
    bool valid() const { return opaque_ && blended_; }

    // A model and where it stands.
    struct Item {
        const gr::GpuModel* model = nullptr;
        gr::Mat4 placement; // object -> world
    };
    struct Stats {
        int meshes = 0, draws = 0, culled = 0;
    };
    // Into an open pass on a target like the constructor's (`views.count` its view count).
    void draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const std::vector<Item>& items, const Views& views,
              const Lighting& light, Stats* stats = nullptr);

private:
    struct Queued {
        const Item* item;
        const gr::GpuModel::MeshInfo* mesh;
        gr::Mat4 world;
        float distance;
    };
    void draw_mesh(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Queued& q, bool blend, const Views& views,
                   const Lighting& light, Stats* stats);

    gr::GpuContext& ctx_;
    Target target_;
    SDL_GPUGraphicsPipeline* opaque_ = nullptr;  // depth written; alpha test by the uniforms
    SDL_GPUGraphicsPipeline* blended_ = nullptr; // alpha blended, depth tested, not written
    std::vector<Queued> opaque_queue_, blended_queue_;
};

} // namespace openac::render
