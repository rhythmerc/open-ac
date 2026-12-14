#pragma once
// The procedural clouds' cache (docs/CLOUDS.md): a cube of directions around the eyes holding the clouds as the sky
// takes them (sky.glsl's `clouds`: their light, display space, times how much of the sky they hide, and that share),
// marched (shaders/cloud_march.frag) a slice at a time: each frame a band of rows of the faces, 1 / CloudSky::slices
// of the cube, so the whole is drawn again every `slices` frames. Clouds are kilometres away: both eyes see them alike
// and a car's motion hardly moves them, so the eyes' pixels pay one sample of the cube (the sky's, the reflection
// map's, the mirrors') and nothing more. Made temporal (CloudSky::temporal), each refresh is marched at its own place
// within each texel and mixed with a copy of the cube as the last refreshes left it, read where the clouds were then.

#include "openac/render/clouds.h"
#include "openac/render/forward.h"

#include "render/gpu_context.h"

#include <SDL3/SDL.h>

#include <vector>

namespace openac::render {

class CloudCache {
public:
    explicit CloudCache(gr::GpuContext& ctx);
    ~CloudCache();
    CloudCache(const CloudCache&) = delete;
    CloudCache& operator=(const CloudCache&) = delete;

    // This frame's slice, lit by `light` (Lighting::Sky's colours and cloud light), seen from `eyes` (the world): all
    // of it the first time, or when the weather, its noise, the light or the eyes jump. Outside any pass, before the
    // passes that draw the sky.
    void update(SDL_GPUCommandBuffer* cmd, const CloudSky& sky, const Lighting& light, const gr::Vec3& eyes);
    // The cube (null until it is first drawn, or where it cannot be).
    SDL_GPUTexture* cube() const { return drawn_ ? cube_ : nullptr; }
    // Texels marched in the last update (for the timings' logs).
    int texels() const { return texels_; }

private:
    bool make(const CloudSky& sky);
    bool upload(SDL_GPUCommandBuffer* cmd, const CloudTextures& t);
    gr::GpuContext& ctx_;
    SDL_GPUTexture* cube_ = nullptr;
    SDL_GPUTexture* history_ = nullptr; // (temporal: the cube's copy, read as it is drawn)
    SDL_GPUTextureFormat format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    int size_ = 0;
    SDL_GPUTexture *shape_ = nullptr, *map_ = nullptr; // the noise, as uploaded
    unsigned textures_id_ = 0;
    int t_shape_side_ = 0, t_map_side_ = 0;
    SDL_GPUSampler* repeat_ = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline* temporal_ = nullptr; // (cloud_march.frag with TEMPORAL)
    bool drawn_ = false, failed_ = false, history_failed_ = false;
    int next_band_ = 0; // the next of the 6 x slices bands
    // Each band's refreshes since the cube was last drawn whole (the steps' start and, temporal, the place within the
    // texel each follow its own count), and where the noise was read for the eyes then (the eyes less the drift,
    // metres: how far the clouds have moved against them since).
    struct Band {
        unsigned refreshes = 0;
        double x = 0, z = 0;
    };
    std::vector<Band> bands_;
    bool was_temporal_ = false;
    int texels_ = 0;
    // What the last update drew from, to tell a jump from a drift.
    CloudWeather weather_;
    gr::Vec3 to_light_{}, light_{}, eyes_{};
};

} // namespace openac::render
