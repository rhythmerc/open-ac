#pragma once
// The forward renderer, first pass: models' opaque, alpha-tested and blended primitives, textured (and layered with their
// materials' detail pictures, render/surface.h), lit by one sun (diffuse and specular) and an ambient light with each
// material's own weights (scene::Material: ambient, diffuse, specular, shininess, emission), into one view or into a
// headset's two eyes in one pass (multiview: SDL_BeginGPURenderPassWithViews, a target of two layers). Meshes outside
// every view are skipped; blended meshes are drawn after the opaque ones, farthest first. Depth is reversed (the
// engine's render::frustum): clear it to 0.
//
// The sun casts shadows from cascaded shadow maps: up to three layers of one depth texture, each covering a slice of the
// views' distance (a sphere around the slice of every view, so both eyes share them), drawn once a frame by
// draw_shadows() from the meshes that cast shadows (MeshSurface::casts_shadows; alpha-tested ones cut out by their
// picture's alpha, blended ones none) and sampled with 3 x 3 filtered comparisons.

#include "openac/render/surface.h"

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

struct ShadowOptions {
    int size = 2048;                        // each cascade's map, texels a side; 0: no shadows
    int cascades = 3;                       // 1 .. 3
    float distance[3] = {12, 45, 160};      // each cascade's far end, metres from the eye (the last: where they end)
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
    ForwardRenderer(gr::GpuContext& ctx, const Target& target, const ShadowOptions& shadows = {});
    ~ForwardRenderer();
    ForwardRenderer(const ForwardRenderer&) = delete;
    ForwardRenderer& operator=(const ForwardRenderer&) = delete;
    bool valid() const { return opaque_ && blended_ && shadow_texture_ && shadow_sampler_; }
    bool shadows() const { return shadow_opaque_ != nullptr; }

    // A model and where it stands.
    struct Item {
        const gr::GpuModel* model = nullptr;
        gr::Mat4 placement; // object -> world
        const std::vector<MeshSurface>* surfaces = nullptr; // one per mesh of the model; null: plain, all cast shadows
    };
    struct Stats {
        int meshes = 0, draws = 0, culled = 0;
        int shadow_draws = 0, shadow_culled = 0; // over every cascade
    };
    // The sun's shadow maps for these views (a headset's two eyes at once), each cascade in a pass of its own: once a
    // frame, before the passes draw() draws into. draw() samples the maps the last call drew; none before the first.
    void draw_shadows(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views, const Lighting& light,
                      Stats* stats = nullptr);
    // Into an open pass on a target like the constructor's (`views.count` its view count).
    void draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const std::vector<Item>& items, const Views& views,
              const Lighting& light, Stats* stats = nullptr);

private:
    struct Queued {
        const Item* item;
        const gr::GpuModel::MeshInfo* mesh;
        gr::Mat4 world;
        float distance;
        int index; // the mesh's in its model (Item::surfaces)
    };
    void draw_mesh(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Queued& q, bool blend, const Views& views,
                   const Lighting& light, Stats* stats);
    void create_shadow_resources();

    gr::GpuContext& ctx_;
    Target target_;
    ShadowOptions shadow_options_;
    SDL_GPUTextureFormat shadow_format_ = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    SDL_GPUTexture* shadow_texture_ = nullptr; // a layer per cascade (1 x 1 when there are no shadows: bound, not read)
    SDL_GPUSampler* shadow_sampler_ = nullptr; // filtered comparison
    SDL_GPUGraphicsPipeline* shadow_opaque_ = nullptr;
    SDL_GPUGraphicsPipeline* shadow_cutout_ = nullptr;
    struct ShadowFrame {
        int cascades = 0; // drawn by the last draw_shadows (0: none yet)
        gr::Mat4 view_proj[3];
        float texel[3] = {};
    } shadow_frame_;
    SDL_GPUGraphicsPipeline* opaque_ = nullptr;  // depth written; alpha test by the uniforms
    SDL_GPUGraphicsPipeline* blended_ = nullptr; // alpha blended, depth tested, not written
    std::vector<Queued> opaque_queue_, blended_queue_;
};

} // namespace openac::render
