#include "openac/render/forward.h"
#include "openac/render/shadow_mesh.h"
#include "openac/render/cloud_cache.h"
#include "openac/render/temporal.h"

#include "openac/render/shaders/generated/cloud_frag.h"
#include "openac/render/shaders/generated/cloud_vert.h"
#include "openac/render/shaders/generated/bolt_frag.h"
#include "openac/render/shaders/generated/bolt_vert.h"
#include "openac/render/shaders/generated/bolt_vert_multiview.h"
#include "openac/render/shaders/generated/rain_frag.h"
#include "openac/render/shaders/generated/rain_vert.h"
#include "openac/render/shaders/generated/rain_vert_multiview.h"
#include "openac/render/shaders/generated/splash_frag.h"
#include "openac/render/shaders/generated/splash_vert.h"
#include "openac/render/shaders/generated/splash_vert_multiview.h"
#include "openac/render/shaders/generated/windscreen_frag.h"
#include "openac/render/shaders/generated/windscreen_vert.h"
#include "openac/render/shaders/generated/windscreen_vert_multiview.h"
#include "openac/render/lights.h"
#include "openac/render/spirv_specialize.h"
#include "openac/render/wet.h"
#include "openac/render/shaders/generated/forward_frag.h"
#include "openac/render/shaders/generated/forward_frag_cutout.h"
#include "openac/render/shaders/generated/forward_frag_cutout_low.h"
#include "openac/render/shaders/generated/forward_frag_low_ground.h"
#include "openac/render/shaders/generated/forward_frag_cutout_low_ground.h"
#include "openac/render/shaders/generated/forward_frag_low_whole.h"
#include "openac/render/shaders/generated/forward_frag_cutout_low_whole.h"
#include "openac/render/shaders/generated/forward_frag_cutout_unlit.h"
#include "openac/render/shaders/generated/forward_frag_low.h"
#include "openac/render/shaders/generated/forward_frag_low_top.h"
#include "openac/render/shaders/generated/forward_frag_cutout_low_top.h"
#include "openac/render/shaders/generated/forward_frag_unlit.h"
#include "openac/render/shaders/generated/forward_frag_draw.h"
#include "openac/render/shaders/generated/forward_frag_cutout_draw.h"
#include "openac/render/shaders/generated/forward_frag_ripples.h"
#include "openac/render/shaders/generated/forward_frag_low_ripples.h"
#include "openac/render/shaders/generated/forward_frag_low_top_ripples.h"
#include "openac/render/shaders/generated/forward_frag_unlit_ripples.h"
#include "openac/render/shaders/generated/forward_frag_car.h"
#include "openac/render/shaders/generated/forward_frag_cutout_car.h"
#include "openac/render/shaders/generated/forward_frag_low_car.h"
#include "openac/render/shaders/generated/forward_frag_cutout_low_car.h"
#include "openac/render/shaders/generated/forward_frag_unlit_car.h"
#include "openac/render/shaders/generated/forward_frag_cutout_unlit_car.h"
#include "openac/render/shaders/generated/forward_frag_draw_car.h"
#include "openac/render/shaders/generated/forward_frag_cutout_draw_car.h"
#include "openac/render/shaders/generated/forward_frag_low_top_car.h"
#include "openac/render/shaders/generated/forward_frag_cutout_low_top_car.h"
#include "openac/render/shaders/generated/forward_vert.h"
#include "openac/render/shaders/generated/forward_vert_multiview.h"
#include "openac/render/shaders/generated/light_low_frag.h"
#include "openac/render/shaders/generated/light_low_steady_frag.h"
#include "openac/render/shaders/generated/light_low_fine_frag.h"
#include "openac/render/shaders/generated/light_low_frag_ground.h"
#include "openac/render/shaders/generated/light_low_frag_top.h"
#include "openac/render/shaders/generated/light_low_steady_top_frag.h"
#include "openac/render/shaders/generated/light_low_vert.h"
#include "openac/render/shaders/generated/light_low_vert_multiview.h"
#include "openac/render/shaders/generated/motion_edges_frag.h"
#include "openac/render/shaders/generated/motion_edges_frag_across.h"
#include "openac/render/shaders/generated/motion_edges_vert.h"
#include "openac/render/shaders/generated/motion_edges_vert_multiview.h"
#include "openac/render/shaders/generated/motion_frag.h"
#include "openac/render/shaders/generated/motion_from_centre_frag.h"
#include "openac/render/shaders/generated/motion_frag_cutout.h"
#include "openac/render/shaders/generated/motion_vert.h"
#include "openac/render/shaders/generated/motion_vert_multiview.h"
#include "openac/render/shaders/generated/shadow_frag.h"
#include "openac/render/shaders/generated/shadow_frag_cutout.h"
#include "openac/render/shaders/generated/shadow_vert.h"
#include "openac/render/shaders/generated/sky_frag.h"
#include "openac/render/moon_picture.h"
#include "openac/light/atmosphere.h"
#include "openac/light/day.h"
#include "openac/render/shaders/generated/sky_vert.h"
#include "openac/render/shaders/generated/sky_vert_multiview.h"
#include "openac/render/shaders/generated/temporal_mirror_frag.h"
#include "openac/render/shaders/generated/temporal_vert.h"
#include "openac/render/shaders/generated/temporal_vert_multiview.h"
#include "openac/render/shaders/generated/wet_lamps_frag.h"
#include "openac/render/shaders/generated/puddles_frag.h"
#include "openac/render/shaders/generated/wet_lamps_vert.h"
#include "openac/render/wet_lamps.h"

#include "base/log.h"
#include "scene/model.h"

#include <cstddef>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <functional>
#include <cmath>
#include <cstdlib>

namespace openac::render {

namespace gr = gt3r::render;

// The lights on the ground as rain.vert and splash.vert read them (ShadowUniforms' ground, ground_level, ground_more;
// ground_more w: how much of their light they take).
struct GroundLightUniforms {
    float ground[4], level[6][4], more[4];
};

namespace {

// How much of the light the track's lamps give the ground below them the falling drops and the splashes take (ours,
// by eye).
constexpr float kRainGroundLight = 0.7f, kSplashGroundLight = 1.0f;

// The lamps' glints on the cars (Lighting::car_glints; docs/LIGHTING.md "Lamps on cars"): their lobe's exponent at most
// (Blinn-Phong's, at half its brightness 8 degrees off the mirror direction: a lamp's image a few pixels wide on a
// car's curves, not one that flickers from pixel to pixel), and the brightest a CSP config's
// glow is held to in the reflection map (display space), past the display's white, so a car's mirror of a tunnel's or
// a street's lamps shows them brighter than the paint around them.
constexpr float kCarGlintMost = 256.0f, kCubeGlowMost = 8.0f;

// Where a mesh's draw distances are measured from, in the world: its box's middle, or the middle of the mesh a piece
// was cut from (MeshSurface::lod_from).
gr::Vec3 lod_point(const gr::Mat4& world, const gr::GpuModel::MeshInfo& mesh, const MeshSurface* s) {
    if (s && s->lod_from) return world.transform_point({s->lod_middle[0], s->lod_middle[1], s->lod_middle[2]});
    return world.transform_point(mesh.center);
}

struct VertexUniforms {
    float view_proj[2][16];
    float model[16];
    float eye_pos[2][4];
    float cloud_eyes[4], cloud_way[4], cloud_mean[4]; // the clouds' shadows (render/clouds.h CloudShadows)
};

struct FragmentUniforms {
    float sun[4];
    float ambient[4];
    float material[4];
    float emission[4];
    float target[4];
    float layers[4];
    float scale[4];
    float sun_color[4];
    float horizon[4];
    float overhead[4];
    float fog[4];
    float fresnel[4];
    float maps[4];
    float sky_sun[4];
    float sky_ambient[4];
    float scale_v[4];
    float glare[4];
    float emissive[4];
    float lights[4]; // the lights' grid (render/lights.h): its corner's x and z, a tile's side, tiles a side (0: none)
    float water[4];  // a wet road's water (render/wet.h WetMaterial): its mirror's share at most, its specular's least weight;
                     // 1 to add the lamps it mirrors (render/wet_lamps.h)
    float puddle_at[4];   // puddles (render/wet.h PuddleShading): their map's corner (world x and z), one over its side (0:
                          // none), the height its heights are from
    float puddle_by[4];   // the depths past which water stands and its film is whole; damp, the gloss and the colour times these
    float puddle_look[4]; // standing water: the colour times this, its exponent, its mirror at most, its specular's least weight
    float car[4];         // a car's: the lamps' glints' exponent at most (1: none) and their weight (Lighting::car_glints);
                          // wet, its colour times 1 - this (the sky it sees)^2 (WetMaterial::darker)
    float cabin[4];       // the ambient light where the car itself hides the sky (Lighting::cabin_ambient, cabin_bounce)
    float haze[4], haze_way[4]; // the haze towards the sun (Lighting::sun_haze)
    float glints[4];      // rain landing on the road (Lighting::Landing): a square metre's drops at once (0: none), the time over
                          // a life, a splash's light (m^2), the finest cells (metres)
    float ripples[4];     // and: the eyes' distance inside which the splashes drawn about them stand for it (0: none), a
                          // ripple's tilt and radius at most, the share of a life a drop splashes
};

// shaders/rain.vert's and rain.frag's (std140: vec4s and mat4s).
struct RainVertexUniforms {
    float view_proj[2][16];
    float head[4], box[4], offset[4], fall[4], viewer[4];
    float car[16];
    float car_lo[4], car_hi[4], cover[4], color[4];
    float lamp_at[2][4], lamp_dir[2][4], lamp_color[2][4];
    GroundLightUniforms ground;
    float heights[RainDrops::kCover * RainDrops::kCover];
};
static_assert(RainDrops::kLamps == 2 && RainDrops::kCover * RainDrops::kCover == 144 * 4, "rain.vert's arrays");

struct RainFragmentUniforms {
    float target[4];
};

// shaders/bolt.vert's (std140).
struct BoltVertexUniforms {
    float view_proj[2][16];
    float look[4], top[4], parts[4];
    float seg[2 * BoltLook::kMostSegments][4];
};

// shaders/splash.vert's (std140); its ground grids in a storage buffer (RainDrops::ground, std430).
struct SplashVertexUniforms {
    float view_proj[2][16];
    float head[4], motion[4], timing[4], look[4], color[4], crown[4];
    float lamp_at[2][4], lamp_dir[2][4], lamp_color[2][4];
    float ground_at[SplashLayout::kRings][4], ring_edges[SplashLayout::kRings][4], ring_look[SplashLayout::kRings][4];
    float section_at[SplashLayout::kSections][4], section_of[SplashLayout::kSections][4];
    GroundLightUniforms ground;
};
static_assert(SplashLayout::kRings == 3 && SplashLayout::kSections == 9 && RainDrops::kGrounds == 3, "splash.vert's arrays");
static_assert(sizeof(SplashVertexUniforms) <= 4096 && sizeof(RainVertexUniforms) <= 4096, "a uniform block SDL binds whole");

// shaders/windscreen.vert's and .frag's (std140).
struct WindscreenVertexUniforms {
    float view_proj[2][16];
    float model[16];
    float to_glass[16];
    float to_car[16];
};
struct WindscreenFragmentUniforms {
    float eye[2][4];
    float frame[4], look[4], extent[4], sky[4], axis_x[4], axis_y[4], axis_z[4];
    uint32_t wiped[Windscreen::kCellsX * Windscreen::kCellsY / 4];
    float car_x[4], car_y[4], car_z[4];
    float other_flow[Windscreen::kKinds][4], other_drops[Windscreen::kKinds][4], other_cling[Windscreen::kKinds][4];
    float screen_cling[4], screen_drops[4];
    float other_box[Windscreen::kKinds][4];
    float past[Windscreen::kGlasses * Windscreen::kPast][4];
    float dried[Windscreen::kGlasses * Windscreen::kPast / 4][4];
    float slipping[4];
    float film[4];
    float exposure[4]; // its gain (0: none) and curve (expose.glsl)
};
static_assert(Windscreen::kGlasses * Windscreen::kPast == 36, "windscreen.frag's past and dried");
static_assert(Windscreen::kCellsX * Windscreen::kCellsY == 72 * 16, "windscreen.frag's array");
static_assert(sizeof(WindscreenFragmentUniforms) <= 4096, "a uniform block of SDL's GPU holds 4 KiB");

struct SkyVertexUniforms {
    float inverse_view_proj[2][16]; // clip -> the direction from the eye (the view with the eye at the origin)
};

struct SkyFragmentUniforms {
    float horizon[4];
    float overhead[4];
    float sun[4];
    float sun_color[4];
    float target[4];
    float ambient[4];
    float cloud_light[4];
    float clouds[4];
    float moon[4];
    float moon_color[4];
    float stars[4];
    float turn[4];
    float storm[4];   // xyz: towards the flash; w: its light
    float cloud_age[4], cloud_step[4]; // the procedural clouds' cache's bands (CloudCache::Ages)
    float day[4];     // rgb: the sun's light in the air; w: its disc and glare
    float sim[4], sim_haze[4]; // the simulated sky: its share, its level, the sun's height in its table; its haze's colour
};

struct CloudVertexUniforms {
    float view_proj[16];
    float centre[4];
    float right[4];
    float up[4];
};

struct ShadowUniforms {
    float view_proj[5][16];
    float texel[4];
    float shadow[4];
    float moving[4];
    float travelling[4];
    float eye[2][4]; // each view's eye (world): the pixels' way to it from their place
    float low[4];      // the lights at low resolution: one over the size the eyes are drawn at; their size
    float low_take[4]; // x: 1 when taken from them; y: the eyes' pixels a texel of theirs spans, times 1.5 (x 0: the most
                       // of a tile's lights a pixel takes, 0 all); w: 1 moon's shadows
    float ground[4];   // the lights on the ground: x levels (0: none); y one over level 0's half side; zw the middle
    float ground_level[6][4]; // each level's corner (x, z), one over its side, its heights' base
    float ground_more[4];     // x: metres more a pixel may be off the ground's height
    float cube_at[6][4];      // the reflection's faces (+x -x +y -y +z -z): where the car is now from where each was
                              // drawn; [0][3] the sphere they are looked up on, metres (0: as drawn)
};

struct LightLowUniforms {
    float from_clip[2][16]; // each view's clip space -> the world about its eye
    float eye[2][4];
    float lights[4]; // the grid (as FragmentUniforms::lights)
    float jitter[4]; // xy: where in each texel, in texels from its middle; z: the share a light left out gives at least
    float to_last[2][16];         // this frame's world about each eye -> the last frame's clip space (as the steady pass's)
    float history[4];             // x: 1 if the last frame's keys are there
};

struct LightSteadyUniforms {
    float from_clip[2][16]; // as LightLowUniforms'
    float to_last[2][16];   // the world about each view's eye -> the last frame's clip space of that view
    float params[4];        // x: this frame's share; y: 1 if the last frame's are there; z: 1 if to_car is
    float to_car[2][16];    // and where the same point about the player's car was (set_lights_low_car; after the
                            // rest: light_low_steady_top.frag reads them without it)
};

struct LightFineUniforms {
    float from_clip[2][16]; // as LightSteadyUniforms'
    float to_last[2][16];
    float to_car[2][16];
    float params[4];
    float fine[4]; // xy: this frame's points in their coarse texels (LightLowUniforms' jitter); zw: fine texels a coarse one
};

struct ShadowVertexUniforms {
    float light_vp[16];
    float model[16];
};

struct MotionVertexUniforms {
    float view_proj[2][16];
    float last_view_proj[2][16];
    float model[16];
    float last_model[16];
};

// Towards the sun, metres: how far past a cascade's sphere its map takes casters in (a tall stand's shadow falls far).
constexpr float kCasterReach = 150.0f;

// The six planes of a world -> clip matrix with reversed depth (a, b, c, d: inside where a x + b y + c z + d >= 0).
struct Planes {
    float p[6][4];
    explicit Planes(const gr::Mat4& m) {
        auto row = [&](int r, int k) { return m.at(r, k); };
        for (int k = 0; k < 4; ++k) {
            p[0][k] = row(3, k) + row(0, k); // left
            p[1][k] = row(3, k) - row(0, k); // right
            p[2][k] = row(3, k) + row(1, k); // bottom
            p[3][k] = row(3, k) - row(1, k); // top
            p[4][k] = row(2, k);             // far (z >= 0)
            p[5][k] = row(3, k) - row(2, k); // near (z <= w)
        }
        for (auto& q : p) {
            const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
            if (len > 0)
                for (float& v : q) v /= len;
        }
    }
    bool sphere_outside(const gr::Vec3& c, float r) const {
        for (const auto& q : p)
            if (q[0] * c.x + q[1] * c.y + q[2] * c.z + q[3] < -r) return true;
        return false;
    }
};

gr::ShaderCode spirv(const unsigned char* code, size_t size) { return {code, size, nullptr, nullptr, nullptr, nullptr}; }

// The eyes' fragment shader (forward.frag, Vulkan's alone): its 16 samplers (SDL's most a stage), the wet lamps' storage
// image and the lights' two storage buffers.
SDL_GPUShader* eye_shader(gr::GpuContext& ctx, const gr::ShaderCode& code, Uint32 uniform_buffers) {
    if (!(SDL_GetGPUShaderFormats(ctx.device()) & SDL_GPU_SHADERFORMAT_SPIRV)) return nullptr;
    SDL_GPUShaderCreateInfo info{};
    info.code = code.spv, info.code_size = code.spv_size, info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV, info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    info.num_samplers = 16, info.num_storage_textures = 1, info.num_storage_buffers = 2, info.num_uniform_buffers = uniform_buffers;
    SDL_GPUShader* shader = SDL_CreateGPUShader(ctx.device(), &info);
    if (!shader) LOG_WARN("forward renderer: an eyes' shader: %s", SDL_GetError());
    return shader;
}

} // namespace

// Face f of a cube (+x, -x, +y, -y, +z, -z) seen from c: its texel (s, t), s rightwards and t downwards, is the
// direction forward + (2s - 1) right - (2t - 1) up. Drawn as a view whose x and y are right and up (y up on the target,
// its first row at the top) the image is mirrored, so the triangles' winding turns. Depth reversed: 1 at the near
// plane, 0 at infinity.
gr::Mat4 cube_face(int f, const gr::Vec3& c, float near) {
    static const gr::Vec3 kForward[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const gr::Vec3 kRight[6] = {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}};
    static const gr::Vec3 kUp[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    gr::Mat4 vp;
    vp.m.fill(0);
    const gr::Vec3 rows[3] = {kRight[f], kUp[f], kForward[f]};
    for (int r = 0; r < 3; ++r) {
        const int row = r == 2 ? 3 : r;
        vp.at(row, 0) = rows[r].x, vp.at(row, 1) = rows[r].y, vp.at(row, 2) = rows[r].z, vp.at(row, 3) = -gr::dot(rows[r], c);
    }
    vp.at(2, 3) = near;
    return vp;
}

void log_switches(const ShaderSwitches& s); // (below)

ForwardRenderer::ForwardRenderer(gr::GpuContext& ctx, const Target& target, const ShadowOptions& shadows,
                                 const ReflectionOptions& reflection, const MirrorOptions& mirror, const Lighting* first_light)
    : ctx_(ctx), target_(target), shadow_options_(shadows), reflection_options_(reflection), mirror_options_(mirror) {
    shadow_options_.cascades = std::clamp(shadow_options_.cascades, 1, 3);
    shadow_options_.size = std::max(shadow_options_.size, 0);
    create_shadow_resources();
    {
        gr::Uploader up(ctx.device());
        const Uint32 black = 0;
        black_ = up.texture_rgba(1, 1, &black, false);
        if (black_ && !up.submit()) SDL_ReleaseGPUTexture(ctx.device(), black_), black_ = nullptr;
        SDL_GPUTextureCreateInfo ci{}; // (bound in the wet lamps' place where there are none: never read there)
        ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        ci.usage = SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;
        ci.width = ci.height = ci.layer_count_or_depth = ci.num_levels = 1;
        wet_blank_ = SDL_CreateGPUTexture(ctx.device(), &ci);
        ci.type = SDL_GPU_TEXTURETYPE_3D, ci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER; // (the simulated sky's, likewise)
        sky_blank_ = SDL_CreateGPUTexture(ctx.device(), &ci);
    }
    for (int i = 0; i < 2; ++i) light_buffers_[i] = light_buffer(256), light_sizes_[i] = 256;
    const Uint64 begun = SDL_GetTicks();
    const bool mv = target.views > 1;
    SDL_GPUShader* vs1 = ctx.create_shader(spirv(shaders::forward_vert_spv, sizeof(shaders::forward_vert_spv)), true, 1, 1);
    SDL_GPUShader* vs = mv ? ctx.create_shader(spirv(shaders::forward_vert_multiview_spv, sizeof(shaders::forward_vert_multiview_spv)), true, 1, 1)
                           : vs1;
    // The eyes' forms of the fragment shader (forward.frag; make_eye_shaders), as compiled: the reflection map's and
    // the mirrors' pipelines are made of these (their passes read every part from the uniforms), the eyes' of them too
    // unless the first frames' switches are others (then made for those).
    EyeShaders compiled;
    const bool made = make_eye_shaders(ShaderSwitches{}, compiled);
    auto release = [&] {
        for (SDL_GPUShader* sh : {vs1, mv ? vs : nullptr})
            if (sh) SDL_ReleaseGPUShader(ctx.device(), sh);
        release_eye_shaders(compiled);
    };
    if (!vs1 || !vs || !made) {
        release();
        return;
    }
#ifndef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER // (the VR builds' SDL: the engine's multiview patch)
    if (mv) {
        LOG_WARN("forward renderer: this build's SDL has no multiview");
        release();
        return;
    }
#endif
    // The eyes' shaders are kept, for their pipelines with another number of samples (prepare_samples).
    eye_vs_ = vs;
    SDL_GPUShader *fs = compiled.fs[TileLights][0], *fs_cut = compiled.fs[TileLights][1];
    SDL_GPUShader *car = compiled.car[TileLights][0], *car_cut = compiled.car[TileLights][1];
    create_reflection_resources(vs1, fs, fs_cut);
    // (The mirrors' in the cars' form, whatever they show: the cars behind glint in them; the pass is small.)
    create_mirror_resources(vs1, mv ? vs : nullptr, car ? car : fs, car_cut ? car_cut : fs_cut);
    const ShaderSwitches first = first_light ? switches_for(*first_light) : ShaderSwitches{};
    EyeShaders own;
    if (first != ShaderSwitches{} && make_eye_shaders(first, own)) {
        eye_shaders_ = own, switches_ = first;
        log_switches(first);
        release_eye_shaders(compiled); // (the pipelines made of them keep what they need)
    } else {
        release_eye_shaders(own);
        eye_shaders_ = compiled;
    }
    EyeSet first_set;
    make_eye_set(first_set, target.samples);
    swap_eye_set(first_set); // (first: none)
    if (first_light) keep_ready(*first_light);
    std::printf("the first shaders and pipelines in %d ms\n", int(SDL_GetTicks() - begun));
    if (mv) SDL_ReleaseGPUShader(ctx.device(), vs1);
    // The lamps a wet road mirrors: their map's pass (render/wet_lamps.h), into a layer of half floats.
    SDL_GPUDevice* device = ctx.device();
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;
    if (SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTURETYPE_2D_ARRAY, usage)) {
        wet_lamps_format_ = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        SDL_GPUShader* wvs = ctx.create_shader(spirv(shaders::wet_lamps_vert_spv, sizeof(shaders::wet_lamps_vert_spv)), true, 0, 0);
        SDL_GPUShader* wfs = ctx.create_shader(spirv(shaders::wet_lamps_frag_spv, sizeof(shaders::wet_lamps_frag_spv)), false, 0, 1);
        if (wvs && wfs) {
            SDL_GPUColorTargetDescription color{};
            color.format = wet_lamps_format_;
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = wvs;
            pi.fragment_shader = wfs;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
            pi.target_info.color_target_descriptions = &color;
            pi.target_info.num_color_targets = 1;
            wet_lamps_pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &pi);
            if (!wet_lamps_pipeline_) LOG_WARN("forward renderer: wet lamps' pipeline: %s", SDL_GetError());
        }
        for (SDL_GPUShader* sh : {wvs, wfs})
            if (sh) SDL_ReleaseGPUShader(device, sh);
    }
}

namespace {
ForwardRenderer::BuildWatch* g_build_watch = nullptr;
}
void ForwardRenderer::set_build_watch(BuildWatch* watch) { g_build_watch = watch; }

SDL_GPUGraphicsPipeline* ForwardRenderer::mesh_pipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, Kind kind, const PipelineTarget& t) {
    if (g_build_watch) {
        if (g_build_watch->stop) return nullptr;
        ++g_build_watch->made;
    }
    SDL_GPUVertexBufferDescription vb{};
    vb.slot = 0;
    vb.pitch = sizeof(gt3r::scene::Vertex);
    vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    SDL_GPUVertexAttribute attrs[4] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(gt3r::scene::Vertex, pos))},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(gt3r::scene::Vertex, normal))},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(gt3r::scene::Vertex, uv))},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, Uint32(offsetof(gt3r::scene::Vertex, color))},
    };
    const bool blend = kind == Blended;
    SDL_GPUColorTargetDescription color{};
    color.format = t.color;
    if (blend) {
        SDL_GPUColorTargetBlendState& b = color.blend_state;
        b.enable_blend = true;
        b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    if (t.keep_alpha && blend) {
        // (A moving item's glass: what is seen through it keeps its kind as far as it shows.)
        color.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    } else if (t.keep_alpha) {
        color.blend_state.enable_color_write_mask = true;
        color.blend_state.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
    }
    SDL_GPUGraphicsPipelineCreateInfo pi{};
    pi.vertex_shader = vs;
    pi.fragment_shader = fs;
    pi.vertex_input_state.vertex_buffer_descriptions = &vb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = attrs;
    pi.vertex_input_state.num_vertex_attributes = 4;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    // Every mesh is seen from its front only. A model's front faces wind counter-clockwise here (checked on the
    // stock Abarth and Magione); a surface seen from both sides is made of two triangles in the same place, facing
    // each way (a grass or tree card, a dashboard's plastic), which drawn from both sides would fight over the
    // same depth. A car's outer glass is not drawn again over the view from inside it. A mirrored view (the
    // reflection map's faces) turns the winding.
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_BACK;
    pi.rasterizer_state.front_face = t.mirrored ? SDL_GPU_FRONTFACE_CLOCKWISE : SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pi.rasterizer_state.enable_depth_clip = t.depth_clip;
    pi.multisample_state.sample_count = t.samples;
    // An alpha-tested mesh's alpha is the share of a pixel's samples it covers (forward.frag).
    pi.multisample_state.enable_alpha_to_coverage = kind == Cutout && t.samples != SDL_GPU_SAMPLECOUNT_1 && t.coverage;
    pi.depth_stencil_state.enable_depth_test = true;
    pi.depth_stencil_state.enable_depth_write = !blend;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // reversed depth
    pi.target_info.color_target_descriptions = &color;
    pi.target_info.num_color_targets = 1;
    pi.target_info.has_depth_stencil_target = true;
    pi.target_info.depth_stencil_format = t.depth;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (t.views > 1) {
        pi.props = SDL_CreateProperties();
        SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, t.views);
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN // (and its foveation patch)
        if (t.density_map) SDL_SetBooleanProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
    }
#endif
    SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(ctx_.device(), &pi);
    if (pi.props) SDL_DestroyProperties(pi.props);
    if (!p) LOG_WARN("forward renderer: pipeline: %s", SDL_GetError());
    ctx_.meanwhile(); // (there are scores of them)
    return p;
}

SDL_GPUGraphicsPipeline* ForwardRenderer::sky_pipeline(const PipelineTarget& t) {
    const bool mv = t.views > 1;
    SDL_GPUShader* vs = mv ? ctx_.create_shader(spirv(shaders::sky_vert_multiview_spv, sizeof(shaders::sky_vert_multiview_spv)), true, 0, 1)
                           : ctx_.create_shader(spirv(shaders::sky_vert_spv, sizeof(shaders::sky_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::sky_frag_spv, sizeof(shaders::sky_frag_spv)), false, 3, 1);
    SDL_GPUGraphicsPipeline* p = nullptr;
    if (vs && fs) {
        SDL_GPUColorTargetDescription color{};
        color.format = t.color;
        if (t.keep_alpha) {
            color.blend_state.enable_color_write_mask = true;
            color.blend_state.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
        }
        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pi.multisample_state.sample_count = t.samples;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = false;
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // only where the depth is still the far 0
        pi.target_info.color_target_descriptions = &color;
        pi.target_info.num_color_targets = 1;
        pi.target_info.has_depth_stencil_target = true;
        pi.target_info.depth_stencil_format = t.depth;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (mv) {
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, t.views);
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
            if (t.density_map) SDL_SetBooleanProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        }
#endif
        p = SDL_CreateGPUGraphicsPipeline(ctx_.device(), &pi);
        if (pi.props) SDL_DestroyProperties(pi.props);
        if (!p) LOG_WARN("forward renderer: sky pipeline: %s", SDL_GetError());
    }
    for (SDL_GPUShader* sh : {vs, fs})
        if (sh) SDL_ReleaseGPUShader(ctx_.device(), sh);
    return p;
}

SDL_GPUGraphicsPipeline* ForwardRenderer::rain_pipeline(const PipelineTarget& t, bool splashes) {
    const bool mv = t.views > 1;
    SDL_GPUShader* vs = nullptr;
    SDL_GPUShader* fs = nullptr;
    if (splashes) {
        vs = mv ? ctx_.create_shader(spirv(shaders::splash_vert_multiview_spv, sizeof(shaders::splash_vert_multiview_spv)), true, 1, 1, 1)
                : ctx_.create_shader(spirv(shaders::splash_vert_spv, sizeof(shaders::splash_vert_spv)), true, 1, 1, 1);
        fs = ctx_.create_shader(spirv(shaders::splash_frag_spv, sizeof(shaders::splash_frag_spv)), false, 0, 1);
    } else {
        vs = mv ? ctx_.create_shader(spirv(shaders::rain_vert_multiview_spv, sizeof(shaders::rain_vert_multiview_spv)), true, 1, 1)
                : ctx_.create_shader(spirv(shaders::rain_vert_spv, sizeof(shaders::rain_vert_spv)), true, 1, 1);
        fs = ctx_.create_shader(spirv(shaders::rain_frag_spv, sizeof(shaders::rain_frag_spv)), false, 0, 1);
    }
    SDL_GPUGraphicsPipeline* p = nullptr;
    if (vs && fs) {
        // Its light added; the alpha taken towards 0 by the fragment's (the moving items' mark), else kept.
        SDL_GPUColorTargetDescription color{};
        color.format = t.color;
        SDL_GPUColorTargetBlendState& b = color.blend_state;
        b.enable_blend = true;
        b.src_color_blendfactor = b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pi.multisample_state.sample_count = t.samples;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = false;
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // reversed depth
        pi.target_info.color_target_descriptions = &color;
        pi.target_info.num_color_targets = 1;
        pi.target_info.has_depth_stencil_target = true;
        pi.target_info.depth_stencil_format = t.depth;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (mv) {
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, t.views);
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
            if (t.density_map) SDL_SetBooleanProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        }
#endif
        p = SDL_CreateGPUGraphicsPipeline(ctx_.device(), &pi);
        if (pi.props) SDL_DestroyProperties(pi.props);
        if (!p) LOG_WARN("forward renderer: rain pipeline: %s", SDL_GetError());
    }
    for (SDL_GPUShader* sh : {vs, fs})
        if (sh) SDL_ReleaseGPUShader(ctx_.device(), sh);
    return p;
}

SDL_GPUGraphicsPipeline* ForwardRenderer::bolt_pipeline(const PipelineTarget& t) {
    const bool mv = t.views > 1;
    SDL_GPUShader* vs = mv ? ctx_.create_shader(spirv(shaders::bolt_vert_multiview_spv, sizeof(shaders::bolt_vert_multiview_spv)), true, 0, 1)
                           : ctx_.create_shader(spirv(shaders::bolt_vert_spv, sizeof(shaders::bolt_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::bolt_frag_spv, sizeof(shaders::bolt_frag_spv)), false, 0, 1);
    SDL_GPUGraphicsPipeline* p = nullptr;
    if (vs && fs) {
        // The brighter of it and what is there (its ribbons overlapping at the joints add nothing); the alpha the lesser
        // (0 where it shows, when marked; else kept).
        SDL_GPUColorTargetDescription color{};
        color.format = t.color;
        SDL_GPUColorTargetBlendState& b = color.blend_state;
        b.enable_blend = true;
        b.src_color_blendfactor = b.dst_color_blendfactor = b.src_alpha_blendfactor = b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        b.color_blend_op = SDL_GPU_BLENDOP_MAX, b.alpha_blend_op = SDL_GPU_BLENDOP_MIN;
        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pi.multisample_state.sample_count = t.samples;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = false;
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // only where the depth is still the far 0
        pi.target_info.color_target_descriptions = &color;
        pi.target_info.num_color_targets = 1;
        pi.target_info.has_depth_stencil_target = true;
        pi.target_info.depth_stencil_format = t.depth;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (mv) {
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, t.views);
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
            if (t.density_map) SDL_SetBooleanProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        }
#endif
        p = SDL_CreateGPUGraphicsPipeline(ctx_.device(), &pi);
        if (pi.props) SDL_DestroyProperties(pi.props);
        if (!p) LOG_WARN("forward renderer: bolt pipeline: %s", SDL_GetError());
    }
    for (SDL_GPUShader* sh : {vs, fs})
        if (sh) SDL_ReleaseGPUShader(ctx_.device(), sh);
    return p;
}

void ForwardRenderer::draw_bolt(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light) {
    const BoltLook* b = light.bolt;
    if (!bolt_ || !b || b->segments.empty() || (b->main_light <= 0 && b->branch_light <= 0 && b->top_light <= 0)) return;
    BoltVertexUniforms u{};
    for (int v = 0; v < 2; ++v) {
        const int src = views.count > 1 ? v : 0;
        for (int k = 0; k < 16; ++k) u.view_proj[v][k] = views.view_proj[src].m[size_t(k)];
    }
    const int n = std::min(int(b->segments.size()), BoltLook::kMostSegments);
    u.look[0] = b->main_light, u.look[1] = b->branch_light, u.look[2] = b->glow, u.look[3] = float(n);
    u.top[0] = b->top.x, u.top[1] = b->top.y, u.top[2] = b->top.z, u.top[3] = b->top_glow;
    u.parts[0] = float(std::min(b->main, n)), u.parts[1] = b->top_light;
    for (int i = 0; i < n; ++i)
        for (int e = 0; e < 2; ++e) {
            const BoltLook::End& end = b->segments[size_t(i)][size_t(e)];
            float* s = u.seg[2 * i + e];
            s[0] = end.way.x, s[1] = end.way.y, s[2] = end.way.z, s[3] = end.light;
        }
    const RainFragmentUniforms f{{output_power(light, Eyes), mark_moving_ ? 1.0f : 0.0f, b->glow, 0}};
    SDL_BindGPUGraphicsPipeline(pass, bolt_);
    SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u));
    SDL_PushGPUFragmentUniformData(cmd, 0, &f, sizeof(f));
    SDL_DrawGPUPrimitives(pass, 6, Uint32(n + (b->top_light > 0 ? 1 : 0)), 0, 0);
}

SDL_GPUGraphicsPipeline* ForwardRenderer::windscreen_pipeline(const PipelineTarget& t) {
    const bool mv = t.views > 1;
    SDL_GPUShader* vs = mv ? ctx_.create_shader(spirv(shaders::windscreen_vert_multiview_spv, sizeof(shaders::windscreen_vert_multiview_spv)), true, 0, 1)
                           : ctx_.create_shader(spirv(shaders::windscreen_vert_spv, sizeof(shaders::windscreen_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::windscreen_frag_spv, sizeof(shaders::windscreen_frag_spv)), false, 1, 1);
    SDL_GPUGraphicsPipeline* p = nullptr;
    if (vs && fs) {
        SDL_GPUVertexBufferDescription vb{};
        vb.slot = 0;
        vb.pitch = sizeof(gt3r::scene::Vertex);
        vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        SDL_GPUVertexAttribute attrs[2] = {
            {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(gt3r::scene::Vertex, pos))},
            {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(gt3r::scene::Vertex, normal))},
        };
        // Blended over the glass; the target's alpha taken towards 0 as far as a drop shows (the moving items' mark).
        SDL_GPUColorTargetDescription color{};
        color.format = t.color;
        SDL_GPUColorTargetBlendState& b = color.blend_state;
        b.enable_blend = true;
        b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.vertex_input_state.vertex_buffer_descriptions = &vb;
        pi.vertex_input_state.num_vertex_buffers = 1;
        pi.vertex_input_state.vertex_attributes = attrs;
        pi.vertex_input_state.num_vertex_attributes = 2;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        // (Its own glass's depth, as near as it can be computed again: pulled a little towards the eye.)
        pi.rasterizer_state.enable_depth_bias = true;
        pi.rasterizer_state.depth_bias_constant_factor = 4.0f;
        pi.rasterizer_state.depth_bias_slope_factor = 1.0f;
        pi.multisample_state.sample_count = t.samples;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = false;
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // reversed depth
        pi.target_info.color_target_descriptions = &color;
        pi.target_info.num_color_targets = 1;
        pi.target_info.has_depth_stencil_target = true;
        pi.target_info.depth_stencil_format = t.depth;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (mv) {
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, t.views);
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
            if (t.density_map) SDL_SetBooleanProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        }
#endif
        p = SDL_CreateGPUGraphicsPipeline(ctx_.device(), &pi);
        if (pi.props) SDL_DestroyProperties(pi.props);
        if (!p) LOG_WARN("forward renderer: windscreen pipeline: %s", SDL_GetError());
    }
    for (SDL_GPUShader* sh : {vs, fs})
        if (sh) SDL_ReleaseGPUShader(ctx_.device(), sh);
    return p;
}

void ForwardRenderer::draw_windscreen(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Queued& q, const Views& views, const Lighting& light) {
    const Windscreen& w = *light.windscreen;
    // Placed as its glass was (draw_mesh's views: a moving item's still ones where they are marked unjittered).
    const bool steady = q.item->moves && mark_moving_ && !jitter_moving_;
    const Views& drawn = steady ? still_ : views;
    WindscreenVertexUniforms vu{};
    for (int v = 0; v < 2; ++v) {
        const int src = views.count > 1 ? v : 0;
        for (int k = 0; k < 16; ++k) vu.view_proj[v][k] = drawn.view_proj[src].m[size_t(k)];
    }
    // (The mesh's own placement in the car: q.world is the car's times it.)
    for (int k = 0; k < 16; ++k)
        vu.model[k] = q.world.m[size_t(k)], vu.to_glass[k] = w.to_glass.m[size_t(k)], vu.to_car[k] = q.mesh->transform.m[size_t(k)];
    WindscreenFragmentUniforms fu{};
    for (int v = 0; v < 2; ++v) {
        const gr::Vec3& e = views.eye[views.count > 1 ? v : 0];
        fu.eye[v][0] = e.x, fu.eye[v][1] = e.y, fu.eye[v][2] = e.z;
    }
    fu.frame[0] = w.slot, fu.frame[1] = w.flow, fu.frame[2] = w.clock, fu.frame[3] = w.fill;
    if (exposed(light, Eyes)) fu.exposure[0] = light.exposure, fu.exposure[1] = light.exposure_curve, fu.exposure[2] = light.exposure_hue, fu.exposure[3] = light.exposure_toe;
    fu.look[0] = w.streak, fu.look[1] = w.size, fu.look[2] = output_power(light, Eyes), fu.look[3] = mark_moving_ ? 1.0f : 0.0f;
    fu.extent[0] = w.lo[0], fu.extent[1] = w.lo[1], fu.extent[2] = w.hi[0], fu.extent[3] = w.hi[1];
    fu.sky[0] = w.sky.x, fu.sky[1] = w.sky.y, fu.sky[2] = w.sky.z, fu.sky[3] = reflection_ready() ? 1.0f : 0.0f;
    // The glass's axes in the world: the rows of to_glass's turn (its inverse's columns, being a turn), as the car is
    // placed now.
    const gr::Mat4& g = w.to_glass;
    const auto world_axis = [&](int row, float* out) {
        const gr::Vec3 o = q.world.transform_point({0, 0, 0});
        const gr::Vec3 a = q.world.transform_point({g.at(row, 0), g.at(row, 1), g.at(row, 2)}) - o;
        out[0] = a.x, out[1] = a.y, out[2] = a.z;
    };
    world_axis(0, fu.axis_x), world_axis(1, fu.axis_y), world_axis(2, fu.axis_z);
    fu.axis_y[3] = w.flow_x, fu.axis_z[3] = w.drift;
    fu.axis_x[3] = float(Windscreen::kFlowSlots);
    // Each cell's last wipe as how long before the clock, a byte: a slot's last drop was given less than one drop's
    // time ago (its clock's step), so only that much matters.
    for (int k = 0; k < Windscreen::kCellsX * Windscreen::kCellsY; ++k) {
        const float ago = std::clamp(w.clock - w.wiped[k], 0.0f, 1.0f);
        fu.wiped[k >> 2] |= uint32_t(std::lround(ago * 255)) << (8 * (k & 3));
    }
    // The other glass: the car's axes in the world (as the glass's above, through the mesh's own placement undone).
    const gr::Mat4 car = q.world * gr::inverse(q.mesh->transform);
    const gr::Vec3 o = car.transform_point({0, 0, 0});
    float* car_axes[3] = {fu.car_x, fu.car_y, fu.car_z};
    for (int k = 0; k < 3; ++k) {
        const gr::Vec3 a = gr::normalize(car.transform_point({k == 0 ? 1.0f : 0.0f, k == 1 ? 1.0f : 0.0f, k == 2 ? 1.0f : 0.0f}) - o);
        car_axes[k][0] = a.x, car_axes[k][1] = a.y, car_axes[k][2] = a.z;
    }
    fu.car_x[3] = w.eyes_z, fu.car_y[3] = w.others ? 1.0f : 0.0f, fu.car_z[3] = w.since;
    for (int k = 0; k < Windscreen::kKinds; ++k) {
        const Windscreen::Other& g = w.other[k];
        fu.other_flow[k][0] = g.flow[0], fu.other_flow[k][1] = g.flow[1], fu.other_flow[k][2] = g.drift, fu.other_flow[k][3] = g.streak;
        fu.other_drops[k][0] = g.clock, fu.other_drops[k][1] = g.fill, fu.other_drops[k][2] = g.size, fu.other_drops[k][3] = g.running;
        fu.other_cling[k][0] = g.cling[0], fu.other_cling[k][1] = g.cling[1], fu.other_cling[k][2] = g.travel[0], fu.other_cling[k][3] = g.travel[1];
        for (int c = 0; c < 4; ++c) fu.other_box[k][c] = w.box[k][c];
    }
    fu.screen_cling[0] = w.cling[0], fu.screen_cling[1] = w.cling[1], fu.screen_cling[2] = w.travel[0], fu.screen_cling[3] = w.travel[1];
    for (int g = 0; g < Windscreen::kGlasses; ++g) fu.slipping[g] = w.slipping[g], fu.film[g] = w.film[g];
    fu.screen_drops[0] = w.running, fu.screen_drops[1] = w.meander, fu.screen_drops[2] = w.life[0], fu.screen_drops[3] = w.life[1];
    for (int g = 0; g < Windscreen::kGlasses; ++g)
        for (int k = 0; k < Windscreen::kPast; ++k) {
            const int at = g * Windscreen::kPast + k;
            for (int c = 0; c < 4; ++c) fu.past[at][c] = w.past[g][k][c];
            fu.dried[at >> 2][at & 3] = w.dried[g][k];
        }
    const SDL_GPUTextureSamplerBinding world{reflection_ready() ? reflection_texture_ : reflection_blank_, reflection_levels_};
    SDL_BindGPUGraphicsPipeline(pass, windscreen_);
    SDL_BindGPUFragmentSamplers(pass, 0, &world, 1);
    SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
    SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof(fu));
    for (const gt3r::scene::Primitive& p : q.mesh->primitives)
        if (p.flags & gt3r::scene::kAlphaBlend)
            SDL_DrawGPUIndexedPrimitives(pass, p.index_count, 1, q.mesh->index_offset + p.first_index, q.mesh->vertex_offset, 0);
}

void ForwardRenderer::create_reflection_resources(SDL_GPUShader* vs, SDL_GPUShader* fs, SDL_GPUShader* fs_cut) {
    SDL_GPUDevice* device = ctx_.device();
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    reflection_format_ = SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTURETYPE_CUBE, usage)
                             ? SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT
                             : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_CUBE;
    ci.format = reflection_format_;
    ci.usage = usage;
    ci.width = ci.height = 1;
    ci.layer_count_or_depth = 6;
    ci.num_levels = 1;
    reflection_blank_ = SDL_CreateGPUTexture(device, &ci); // bound while the map itself is drawn (never read then)
    SDL_GPUSamplerCreateInfo si{};
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    reflection_sampler_ = SDL_CreateGPUSampler(device, &si);
    // The map's own: between its levels too, a material's gloss picking how blurred it sees it (forward.frag).
    si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    si.max_lod = 16;
    reflection_levels_ = SDL_CreateGPUSampler(device, &si);
    std::vector<gt3r::u32> moon(size_t(kMoonSide) * size_t(kMoonSide));
    for (size_t i = 0; i < moon.size(); ++i) moon[i] = 0xff000000u | gt3r::u32(kMoonPicture[i]) * 0x010101u;
    gt3r::render::Uploader up(device);
    moon_texture_ = up.texture_rgba(kMoonSide, kMoonSide, moon.data(), true); // (none: a plain disc)
    if (!up.submit()) LOG_WARN("forward renderer: the moon's picture: %s", SDL_GetError());
    if (!reflection_blank_ || !reflection_sampler_ || !reflection_levels_) {
        LOG_WARN("forward renderer: reflection map: %s", SDL_GetError());
        return;
    }
    const PipelineTarget pt{reflection_format_, target_.depth, SDL_GPU_SAMPLECOUNT_1, 1, false, true};
    reflection_pipeline_[0] = mesh_pipeline(vs, fs, Opaque, pt);
    reflection_pipeline_[1] = mesh_pipeline(vs, fs_cut, Cutout, pt);
    reflection_pipeline_[2] = sky_pipeline(pt);
    if (!reflection_pipeline_[0] || !reflection_pipeline_[1] || !reflection_pipeline_[2]) {
        LOG_WARN("forward renderer: reflection map: %s", SDL_GetError());
        return;
    }
    create_reflection_map();
}

void ForwardRenderer::create_reflection_map() {
    SDL_GPUDevice* device = ctx_.device();
    for (SDL_GPUTexture** t : {&reflection_texture_, &reflection_depth_})
        if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
    reflection_next_ = reflection_faces_ = 0;
    const int size = reflection_options_.size;
    if (size <= 0 || !reflection_pipeline_[0] || !reflection_pipeline_[1] || !reflection_pipeline_[2]) return;
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_CUBE;
    ci.format = reflection_format_;
    ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.width = ci.height = Uint32(size);
    ci.layer_count_or_depth = 6;
    ci.num_levels = 1;
    while ((size >> ci.num_levels) > 0) ++ci.num_levels; // down to 1 x 1
    reflection_texture_ = SDL_CreateGPUTexture(device, &ci);
    SDL_GPUTextureCreateInfo di{};
    di.type = SDL_GPU_TEXTURETYPE_2D;
    di.format = target_.depth;
    di.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    di.width = di.height = Uint32(size);
    di.layer_count_or_depth = 1;
    di.num_levels = 1;
    reflection_depth_ = SDL_CreateGPUTexture(device, &di);
    if (!reflection_texture_ || !reflection_depth_) {
        LOG_WARN("forward renderer: reflection map: %s", SDL_GetError());
        for (SDL_GPUTexture** t : {&reflection_texture_, &reflection_depth_})
            if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
    }
}

void ForwardRenderer::set_reflection(const ReflectionOptions& reflection) {
    const bool resize = reflection.size != reflection_options_.size;
    reflection_options_ = reflection;
    reflection_options_.faces = std::clamp(reflection_options_.faces, 1, 6);
    if (resize) create_reflection_map();
}

void ForwardRenderer::create_mirror_resources(SDL_GPUShader* vs, SDL_GPUShader* vs_mv, SDL_GPUShader* fs, SDL_GPUShader* fs_cut) {
    SDL_GPUDevice* device = ctx_.device();
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.width = ci.height = 1;
    ci.layer_count_or_depth = 1;
    ci.num_levels = 1;
    mirror_blank_ = SDL_CreateGPUTexture(device, &ci); // (bound in every pass: never read where it is)
    SDL_GPUSamplerCreateInfo si{};
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    mirror_repeat_ = SDL_CreateGPUSampler(device, &si);
    if (mirror_options_.width <= 0 || !mirror_blank_ || !mirror_repeat_) return;
    // The pictures are kept as a picture is (display space), which the mirrors read as their picture. A mirror's own
    // reflection has its near plane on the mirror: what is behind the mirror (its own housing) is cut away.
    // With temporal antialiasing they are drawn in half floats, the depth in their alpha (the sky's 0, cleared).
    // Several samples: two (four took 0.2 ms more of a Quest 3's frame at a full grid; docs/PLAN.md).
    const bool several = SDL_GPUTextureSupportsSampleCount(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, kMirrorSampleCount) &&
                         SDL_GPUTextureSupportsSampleCount(device, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, kMirrorSampleCount) &&
                         SDL_GPUTextureSupportsSampleCount(device, target_.depth, kMirrorSampleCount);
    const bool temporal = create_mirror_temporal();
    for (int v = 0; v < 4; ++v) {
        if (((v & kMirrorSamples) && !several) || ((v & kMirrorTemporal) && !temporal)) continue;
        PipelineTarget pt{(v & kMirrorTemporal) ? SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                          target_.depth, (v & kMirrorSamples) ? kMirrorSampleCount : SDL_GPU_SAMPLECOUNT_1, 1, false, false, true};
        pt.coverage = !(v & kMirrorTemporal); // (their alpha is the depth)
        PipelineTarget sky = pt;
        sky.keep_alpha = (v & kMirrorTemporal) != 0;
        mirror_pipeline_[v][0] = mesh_pipeline(vs, fs, Opaque, pt);
        mirror_pipeline_[v][1] = mesh_pipeline(vs, fs_cut, Cutout, pt);
        mirror_pipeline_[v][2] = sky_pipeline(sky);
        if (vs_mv) {
            pt.views = sky.views = 2;
            mirror_multiview_[v][0] = mesh_pipeline(vs_mv, fs, Opaque, pt);
            mirror_multiview_[v][1] = mesh_pipeline(vs_mv, fs_cut, Cutout, pt);
            mirror_multiview_[v][2] = sky_pipeline(sky);
        }
    }
    if (!mirror_drawn_with(0, 1)) LOG_WARN("forward renderer: mirrors: %s", SDL_GetError());
}

bool ForwardRenderer::mirror_drawn_with(int v, int layers) const {
    auto all = [](SDL_GPUGraphicsPipeline* const p[3]) { return p[0] && p[1] && p[2]; };
    return all(mirror_pipeline_[v]) && (!(v & kMirrorTemporal) || mirror_temporal_[layers > 1 && all(mirror_multiview_[v]) ? 1 : 0]);
}

bool ForwardRenderer::create_mirror_temporal() {
    SDL_GPUDevice* device = ctx_.device();
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    if (!SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTURETYPE_2D_ARRAY, usage)) return false;
    if (!SDL_GPUTextureSupportsFormat(device, mirror_history_format_, SDL_GPU_TEXTURETYPE_2D_ARRAY, usage))
        mirror_history_format_ = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUSamplerCreateInfo si{};
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    mirror_point_ = SDL_CreateGPUSampler(device, &si); // (nearest)
    if (!mirror_point_) return false;
    for (int mv = 0; mv < 2; ++mv) {
#ifndef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (mv) break;
#endif
        if (mv && target_.views < 2) break;
        SDL_GPUShader* vs = mv ? ctx_.create_shader(spirv(shaders::temporal_vert_multiview_spv, sizeof(shaders::temporal_vert_multiview_spv)), true, 0, 1)
                               : ctx_.create_shader(spirv(shaders::temporal_vert_spv, sizeof(shaders::temporal_vert_spv)), true, 0, 1);
        SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::temporal_mirror_frag_spv, sizeof(shaders::temporal_mirror_frag_spv)), false, 2, 1);
        if (vs && fs) {
            SDL_GPUColorTargetDescription color{};
            color.format = mirror_history_format_;
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs;
            pi.fragment_shader = fs;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.target_info.color_target_descriptions = &color;
            pi.target_info.num_color_targets = 1;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
            if (mv) {
                pi.props = SDL_CreateProperties();
                SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, 2);
            }
#endif
            mirror_temporal_[mv] = SDL_CreateGPUGraphicsPipeline(device, &pi);
            if (pi.props) SDL_DestroyProperties(pi.props);
            if (!mirror_temporal_[mv]) LOG_WARN("forward renderer: the mirrors' temporal antialiasing: %s", SDL_GetError());
        }
        for (SDL_GPUShader* sh : {vs, fs})
            if (sh) SDL_ReleaseGPUShader(device, sh);
    }
    return mirror_temporal_[0] != nullptr;
}

void ForwardRenderer::release_mirror(SDL_GPUDevice* device, MirrorTarget& t) {
    for (SDL_GPUTexture** x : {&t.pictures[0], &t.pictures[1], &t.raw, &t.color_ms, &t.depth})
        if (*x) SDL_ReleaseGPUTexture(device, *x), *x = nullptr;
    t.last_frame = 0, t.shown = 0;
}

ForwardRenderer::MirrorTarget* ForwardRenderer::mirror_picture(const gr::GpuModel* model, int mesh, int width, int height, int layers,
                                                               const Mirror& mirror) {
    MirrorTarget* t = nullptr;
    for (MirrorTarget& m : mirrors_)
        if (m.model == model && m.mesh == mesh) t = &m;
    if (!t) {
        mirrors_.push_back({});
        t = &mirrors_.back();
        t->model = model, t->mesh = mesh;
    }
    const bool temporal = mirror.temporal && mirror_drawn_with(kMirrorTemporal, layers);
    const int samples = mirror.samples > 1 && mirror_drawn_with(kMirrorSamples | (temporal ? kMirrorTemporal : 0), layers) ? 2 : 1;
    auto near_enough = [](int has, int wanted) { return std::abs(has - wanted) * 10 <= has; };
    if (t->pictures[0] && near_enough(t->width, width) && near_enough(t->height, height) && t->layers == layers &&
        t->temporal == temporal && t->samples == samples)
        return t;
    SDL_GPUDevice* device = ctx_.device();
    release_mirror(device, *t);
    auto make = [&](SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, int count) {
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        ci.format = format;
        ci.usage = usage;
        ci.width = Uint32(width), ci.height = Uint32(height);
        ci.layer_count_or_depth = Uint32(layers);
        ci.num_levels = 1;
        ci.sample_count = count > 1 ? kMirrorSampleCount : SDL_GPU_SAMPLECOUNT_1;
        return SDL_CreateGPUTexture(device, &ci);
    };
    const SDL_GPUTextureUsageFlags drawn_and_read = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    const SDL_GPUTextureFormat drawn = temporal ? SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    for (int i = 0; i < (temporal ? 2 : 1); ++i) t->pictures[i] = make(temporal ? mirror_history_format_ : drawn, drawn_and_read, 1);
    if (temporal) t->raw = make(drawn, drawn_and_read, 1);
    if (samples > 1) t->color_ms = make(drawn, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, samples);
    t->depth = make(target_.depth, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, samples);
    if (!t->pictures[0] || !t->depth || (temporal && (!t->pictures[1] || !t->raw)) || (samples > 1 && !t->color_ms)) {
        LOG_WARN("forward renderer: a mirror's picture: %s", SDL_GetError());
        release_mirror(device, *t);
        return nullptr;
    }
    t->width = width, t->height = height, t->layers = layers, t->samples = samples, t->temporal = temporal;
    return t;
}

void ForwardRenderer::resolve_mirror(SDL_GPUCommandBuffer* cmd, MirrorTarget& t, const Views& view, const TemporalOptions& options, float share) {
    // Its last picture is the last frame's (a mirror out of view has none), seen through it as it then was.
    const bool history = t.last_frame != 0 && t.last_frame + 1 == mirror_frame_;
    struct {
        float size[4], params[4], last[2][16];
    } fu{};
    fu.size[0] = float(t.width), fu.size[1] = float(t.height), fu.size[2] = 1.0f / float(t.width), fu.size[3] = 1.0f / float(t.height);
    fu.params[0] = share, fu.params[1] = std::max(options.clamp, 0.0f), fu.params[2] = options.sharp ? 1.0f : 0.0f;
    fu.params[3] = history ? 1.0f : 0.0f;
    const float unused[2][16] = {}; // (the vertex shader's: the sky's motion in the eyes)
    const int next = 1 - t.shown;
    const bool multiview = t.layers == 2 && mirror_temporal_[1];
    for (int l = 0; l < (multiview ? 1 : t.layers); ++l) {
        for (int v = 0; v < 2; ++v) {
            const int e = multiview ? v : l;
            const gr::Mat4 m = history ? still_reprojection(view.view_proj[e], view.eye[e], t.view_proj[e]) : gr::Mat4{};
            for (int k = 0; k < 16; ++k) fu.last[v][k] = m.m[size_t(k)];
        }
        SDL_GPUColorTargetInfo ct{};
        ct.texture = t.pictures[next];
        ct.layer_or_depth_plane = Uint32(l);
        ct.load_op = SDL_GPU_LOADOP_DONT_CARE;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = nullptr;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (multiview) pass = SDL_BeginGPURenderPassWithViews(cmd, &ct, 1, nullptr, 2);
        else
#endif
            pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (!pass) return;
        SDL_BindGPUGraphicsPipeline(pass, mirror_temporal_[multiview ? 1 : 0]);
        const SDL_GPUTextureSamplerBinding tb[2] = {{t.raw, mirror_point_}, {t.pictures[t.shown], reflection_sampler_}};
        SDL_BindGPUFragmentSamplers(pass, 0, tb, 2);
        SDL_PushGPUVertexUniformData(cmd, 0, unused, sizeof(unused));
        SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof(fu));
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
    }
    t.shown = next, t.last_frame = mirror_frame_;
}

SDL_GPUTextureSamplerBinding ForwardRenderer::ground_light_uniforms(const Views& views, float share, GroundLightUniforms& u) const {
    u = {};
    if (share <= 0 || !ground_ready_ || !low_lights_for(views) || !ground_lit_ || !low_sampler_) return {mirror_blank_, reflection_sampler_};
    u.ground[0] = float(std::min(ground_levels_, 6)), u.ground[1] = 1.0f / (0.875f * ground_half_);
    u.ground[2] = ground_eye_[0], u.ground[3] = ground_eye_[1];
    for (int level = 0; level < std::min(ground_levels_, 6); ++level) {
        const float half = ground_half_ * float(1 << level);
        u.level[level][0] = ground_corner_[level][0], u.level[level][1] = ground_corner_[level][1], u.level[level][2] = 0.5f / half;
    }
    u.more[2] = ground_rows_, u.more[3] = share;
    return {ground_lit_, low_sampler_};
}

void ForwardRenderer::draw_rain(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light) {
    draw_splashes(cmd, pass, views, light);
    const RainDrops* r = light.rain;
    if (!rain_ || !r || r->count <= 0) return;
    // Drawn as the moving items are: marked, so without the jitter where they are.
    const Views& drawn = mark_moving_ && !jitter_moving_ ? still_ : views;
    RainVertexUniforms u{};
    for (int v = 0; v < 2; ++v) {
        const int src = views.count > 1 ? v : 0;
        for (int k = 0; k < 16; ++k) u.view_proj[v][k] = drawn.view_proj[src].m[size_t(k)];
    }
    const gr::Vec3 head = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const auto put = [](float* to, const gr::Vec3& v, float w) { to[0] = v.x, to[1] = v.y, to[2] = v.z, to[3] = w; };
    put(u.head, head, 0);
    put(u.box, r->box, r->exposure);
    put(u.offset, r->offset, r->longest);
    put(u.fall, r->fall, r->width);
    put(u.viewer, r->viewer, r->least_angle);
    for (int k = 0; k < 16; ++k) u.car[k] = r->car_inverse.m[size_t(k)];
    const bool car = r->car_lo.x < r->car_hi.x;
    put(u.car_lo, r->car_lo, car ? 1.0f : 0.0f);
    put(u.car_hi, r->car_hi, r->alpha);
    u.cover[0] = r->cover_x, u.cover[1] = r->cover_z, u.cover[2] = r->cell, u.cover[3] = float(RainDrops::kCover);
    const int lamps = std::clamp(r->lamp_count, 0, RainDrops::kLamps);
    put(u.color, r->color, float(lamps));
    for (int i = 0; i < lamps; ++i) {
        const RainDrops::Lamp& l = r->lamps[i];
        put(u.lamp_at[i], l.position, l.range);
        put(u.lamp_dir[i], l.direction, l.cos_half);
        put(u.lamp_color[i], l.color, 0);
    }
    std::copy(std::begin(r->heights), std::end(r->heights), u.heights);
    const SDL_GPUTextureSamplerBinding ground = ground_light_uniforms(views, r->lamp_light ? kRainGroundLight : 0.0f, u.ground);
    const RainFragmentUniforms f{{output_power(light, Eyes), mark_moving_ ? 1.0f : 0.0f, 0, exposed(light, Eyes) ? light.exposure : 1.0f}};
    SDL_BindGPUGraphicsPipeline(pass, rain_);
    SDL_BindGPUVertexSamplers(pass, 0, &ground, 1);
    SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u));
    SDL_PushGPUFragmentUniformData(cmd, 0, &f, sizeof(f));
    SDL_DrawGPUPrimitives(pass, 6, Uint32(r->count), 0, 0);
}

void ForwardRenderer::upload_splash_ground(SDL_GPUCommandBuffer* cmd, const Lighting& light) {
    const RainDrops* r = light.rain;
    if (!splash_ || !r || r->splash.total <= 0 || (splash_ground_ready_ && r->ground_version == splash_ground_version_)) return;
    SDL_GPUDevice* d = ctx_.device();
    constexpr Uint32 bytes = sizeof(r->ground);
    if (!splash_ground_) {
        splash_ground_ = light_buffer(bytes);
        SDL_GPUTransferBufferCreateInfo ti{};
        ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        ti.size = bytes;
        splash_ground_upload_ = SDL_CreateGPUTransferBuffer(d, &ti);
    }
    if (!splash_ground_ || !splash_ground_upload_) return;
    void* at = SDL_MapGPUTransferBuffer(d, splash_ground_upload_, true);
    if (!at) return;
    std::memcpy(at, r->ground, bytes);
    SDL_UnmapGPUTransferBuffer(d, splash_ground_upload_);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTransferBufferLocation from{splash_ground_upload_, 0};
    const SDL_GPUBufferRegion to{splash_ground_, 0, bytes};
    SDL_UploadToGPUBuffer(copy, &from, &to, true);
    SDL_EndGPUCopyPass(copy);
    splash_ground_version_ = r->ground_version, splash_ground_ready_ = true;
}

void ForwardRenderer::draw_splashes(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light) {
    const RainDrops* r = light.rain;
    if (!splash_ || !r || r->splash.total <= 0 || !splash_ground_ready_) return;
    const SplashLayout& l = r->splash;
    const Views& drawn = mark_moving_ && !jitter_moving_ ? still_ : views;
    SplashVertexUniforms u{};
    for (int v = 0; v < 2; ++v) {
        const int src = views.count > 1 ? v : 0;
        for (int k = 0; k < 16; ++k) u.view_proj[v][k] = drawn.view_proj[src].m[size_t(k)];
    }
    const gr::Vec3 head = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const auto put = [](float* to, const gr::Vec3& v, float w) { to[0] = v.x, to[1] = v.y, to[2] = v.z, to[3] = w; };
    put(u.head, head, r->splash_time);
    put(u.motion, r->viewer, float(l.sections));
    u.timing[2] = r->crown_life, u.timing[3] = r->ripple_life;
    u.timing[0] = r->splash_tuning.crown_unlit;
    u.look[0] = r->ripples, u.look[1] = r->splash_size, u.look[2] = r->splash_alpha, u.look[3] = r->least_angle;
    const SplashTuning& t = r->splash_tuning;
    const int lamps = std::clamp(r->lamp_count, 0, RainDrops::kLamps);
    put(u.color, r->color * t.haze_light, float(lamps));
    u.crown[0] = t.crown_height, u.crown[1] = t.crown_width, u.crown[2] = t.knee, u.crown[3] = t.ripple_alpha;
    for (int i = 0; i < lamps; ++i) {
        const RainDrops::Lamp& lamp = r->lamps[i];
        put(u.lamp_at[i], lamp.position, lamp.range * t.beam_range);
        put(u.lamp_dir[i], lamp.direction, lamp.cos_half);
        put(u.lamp_color[i], lamp.color * t.beam, 0);
    }
    for (int k = 0; k < l.rings; ++k) {
        const SplashLayout::Ring& ring = l.ring[k];
        const float g[4] = {r->ground_x[k], r->ground_z[k], r->ground_cell[k], float(RainDrops::kGround)};
        const float e[4] = {ring.fade_in, ring.inner, ring.fade_out, ring.outer};
        // Its crowns' alpha: drawn larger to be seen far off, as much fainter (by default) as they are drawn larger.
        const float crowns = t.crown_alpha / std::pow(std::max(ring.scale, 1.0f), t.ring_fainter);
        const float o[4] = {ring.scale, ring.period, ring.ripples ? 1.0f : 0.0f, crowns};
        std::copy(g, g + 4, u.ground_at[k]), std::copy(e, e + 4, u.ring_edges[k]), std::copy(o, o + 4, u.ring_look[k]);
    }
    for (int k = 0; k < l.sections; ++k) {
        const SplashLayout::Section& q = l.section[k];
        const float a[4] = {q.x0, q.z0, q.x1 - q.x0, q.z1 - q.z0}, n[4] = {float(q.first), float(q.count), float(q.ring), 0};
        std::copy(a, a + 4, u.section_at[k]), std::copy(n, n + 4, u.section_of[k]);
    }
    const SDL_GPUTextureSamplerBinding ground = ground_light_uniforms(views, r->lamp_light ? kSplashGroundLight * t.ground_light : 0.0f, u.ground);
    const RainFragmentUniforms f{{output_power(light, Eyes), mark_moving_ ? 1.0f : 0.0f, 0, exposed(light, Eyes) ? light.exposure : 1.0f}};
    SDL_BindGPUGraphicsPipeline(pass, splash_);
    SDL_BindGPUVertexSamplers(pass, 0, &ground, 1);
    SDL_BindGPUVertexStorageBuffers(pass, 0, &splash_ground_, 1);
    SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u));
    SDL_PushGPUFragmentUniformData(cmd, 0, &f, sizeof(f));
    SDL_DrawGPUPrimitives(pass, 6, Uint32(l.total), 0, 0);
}

float ForwardRenderer::output_power(const Lighting& light, Into into) const {
    // The reflection map keeps the colours as lit; the mirrors' picture keeps them as a picture is stored (display
    // space). A target that encodes sRGB itself takes linear light: display-space colours are decoded for it, linear
    // ones written as they are; a plain target takes them encoded.
    if (into == Cube) return 1.0f;
    if (into == MirrorPicture) return light.linear ? 1.0f / 2.2f : 1.0f;
    if (light.linear) return target_.srgb ? 1.0f : 1.0f / 2.2f;
    return target_.srgb ? 2.2f : 1.0f;
}

void ForwardRenderer::draw_sky(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light,
                               SDL_GPUGraphicsPipeline* pipeline, Into into) {
    if (!pipeline) return;
    // Each eye's view with the eye moved to the origin (its translation taken in double): its inverse gives each
    // pixel's direction without the track's coordinates in it. (Unprojecting the near plane, centimetres away, and
    // taking the eye away again in float shook the sky by up to 2 degrees a kilometre or two from the origin.)
    SkyVertexUniforms vu{};
    for (int v = 0; v < 2; ++v) {
        const int e = std::min(v, std::max(views.count, 1) - 1);
        const gr::Mat4& vp = views.view_proj[e];
        const gr::Vec3 at = views.eye[e];
        gr::Mat4 centred = vp;
        for (int i = 0; i < 4; ++i)
            centred.at(i, 3) = float(double(vp.at(i, 0)) * at.x + double(vp.at(i, 1)) * at.y + double(vp.at(i, 2)) * at.z +
                                     double(vp.at(i, 3)));
        const gr::Mat4 inv = gr::inverse(centred);
        for (int k = 0; k < 16; ++k) vu.inverse_view_proj[v][k] = inv.m[size_t(k)];
    }
    const gr::Vec3 sun = gr::normalize(light.sun);
    SkyFragmentUniforms fu{};
    const Lighting::Sky& sky = light.sky;
    fu.horizon[0] = sky.horizon.x, fu.horizon[1] = sky.horizon.y, fu.horizon[2] = sky.horizon.z;
    fu.overhead[0] = sky.overhead.x, fu.overhead[1] = sky.overhead.y, fu.overhead[2] = sky.overhead.z;
    const gr::Vec3 glow = gr::dot(sky.glow, sky.glow) > 0 ? gr::normalize(sky.glow) : sun; // (the sun's, when the moon lights)
    fu.sun[0] = glow.x, fu.sun[1] = glow.y, fu.sun[2] = glow.z;
    fu.sun_color[0] = sky.sun.x, fu.sun_color[1] = sky.sun.y, fu.sun_color[2] = sky.sun.z;
    if (gr::dot(sky.moon, sky.moon) > 0 && gr::dot(sky.moon_color, sky.moon_color) > 0) {
        const gr::Vec3 m = gr::normalize(sky.moon);
        fu.moon[0] = m.x, fu.moon[1] = m.y, fu.moon[2] = m.z, fu.moon[3] = 1;
        fu.moon_color[0] = sky.moon_color.x, fu.moon_color[1] = sky.moon_color.y, fu.moon_color[2] = sky.moon_color.z;
    }
    fu.stars[0] = sky.turn_axis.x, fu.stars[1] = sky.turn_axis.y, fu.stars[2] = sky.turn_axis.z, fu.stars[3] = sky.stars;
    fu.turn[0] = sky.turn, fu.turn[1] = fu.moon[3] > 0 ? sky.moonlit : 0, fu.turn[2] = sky.star_limit, fu.turn[3] = sky.moon_glare;
    if (sky.simulated && simulated_sky_ && simulated_from_ == sky.simulated) {
        fu.sim[0] = sky.sim_share, fu.sim[1] = sky.sim_level, fu.sim[2] = sky.sim_sun;
        fu.sim_haze[0] = sky.sim_haze.x, fu.sim_haze[1] = sky.sim_haze.y, fu.sim_haze[2] = sky.sim_haze.z;
    }
    if (sky.sun_glare > 0 || fu.sim[0] > 0) {
        // (Gone as the sun sets: from 1 degree up to 1 down.)
        const gr::Vec3 g = light::sun_glow(sky);
        const float up = std::clamp((glow.y + 0.0175f) / 0.035f, 0.0f, 1.0f);
        fu.day[0] = g.x, fu.day[1] = g.y, fu.day[2] = g.z, fu.day[3] = std::max(sky.sun_glare * up, 1e-4f);
    }
    if (sky.flash > 0) fu.storm[0] = sky.flash_dir.x, fu.storm[1] = sky.flash_dir.y, fu.storm[2] = sky.flash_dir.z, fu.storm[3] = sky.flash;
    fu.ambient[0] = sky.ambient.x, fu.ambient[1] = sky.ambient.y, fu.ambient[2] = sky.ambient.z;
    fu.ambient[3] = sky.fog;
    fu.target[0] = output_power(light, into);
    if (exposed(light, into)) fu.target[1] = light.exposure, fu.target[2] = light.exposure_curve, fu.horizon[3] = light.exposure_hue, fu.overhead[3] = light.exposure_toe;
    fu.target[3] = light.linear ? 1.0f : 0.0f;
    // The clouds' light (sky.glsl cloud_color): (1 - CUTOFF) / 2 of the sun's and the ambient light's colours, and
    // CUTOFF / 2 of their own (COLOR, at most 1) times the pictures' shade.
    const bool clouds = clouds_ && sky.cloud_cover > 0;
    const gr::Vec3 lights = (sky.sun + sky.ambient) * (0.5f * (1.0f - sky.cloud_cutoff));
    fu.cloud_light[0] = lights.x, fu.cloud_light[1] = lights.y, fu.cloud_light[2] = lights.z;
    fu.cloud_light[3] = 0.5f * sky.cloud_cutoff * std::min(sky.cloud_color, 1.0f);
    fu.clouds[0] = clouds ? sky.cloud_cover : 0.0f;
    SDL_GPUTexture* cloud_texture = clouds ? cloud_map_ : reflection_blank_;
    // Procedural clouds: the cache's texel as it is (their light, already times how much they hide, and that share).
    if (SDL_GPUTexture* cache = sky.procedural && cloud_cache_ ? cloud_cache_->cube() : nullptr) {
        cloud_texture = cache, fu.clouds[0] = 1, fu.clouds[1] = 1;
        const CloudCache::Ages a = cloud_cache_->ages();
        fu.cloud_age[0] = a.next, fu.cloud_age[1] = a.total, fu.cloud_age[2] = a.slices, fu.cloud_age[3] = a.size;
        fu.cloud_step[0] = a.step_x, fu.cloud_step[1] = a.step_z, fu.cloud_step[2] = a.height, fu.cloud_step[3] = a.farthest;
    }
    SDL_BindGPUGraphicsPipeline(pass, pipeline);
    const SDL_GPUTextureSamplerBinding maps[3] = {{cloud_texture, reflection_sampler_},
                                                  {moon_texture_ ? moon_texture_ : ctx_.white_texture(), reflection_levels_},
                                                  {simulated_sky_ ? simulated_sky_ : sky_blank_, reflection_sampler_}};
    SDL_BindGPUFragmentSamplers(pass, 0, maps, 3);
    SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
    SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof(fu));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
}

SDL_GPUBuffer* ForwardRenderer::light_buffer(Uint32 bytes) {
    SDL_GPUBufferCreateInfo bi{};
    bi.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    bi.size = bytes;
    return SDL_CreateGPUBuffer(ctx_.device(), &bi);
}

void ForwardRenderer::upload_lights(SDL_GPUCommandBuffer* cmd, const Lighting& light, const Views& views) {
    // The eyes' shaders for this frame's switches (between frames: those of the last are still the GPU's).
    specialize(switches_for(light));
    keep_ready(light);
    std::fill(std::begin(lights_grid_), std::end(lights_grid_), 0.0f);
    light_stats_ = {};
    draw_wet_lamps(cmd, light, views);
    upload_splash_ground(cmd, light);
    if (!light.lights || light.lights->empty() || views.count < 1 || lights_per_tile_ <= 0) return; // (0 a tile: none)
    const gr::Vec3 eyes = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const Uint64 t0 = SDL_GetTicksNS();
    LightGrid g = light_tiles_.build(*light.lights, eyes, lights_per_tile_);
    {
        LightStats& s = light_stats_;
        s.build_ms = double(SDL_GetTicksNS() - t0) * 1e-6, s.listed = int(light.lights->size()), s.in_grid = g.count;
        constexpr int N = LightGrid::kSide;
        const int ex = int(std::floor((eyes.x - g.origin_x) / LightGrid::kTile)), ez = int(std::floor((eyes.z - g.origin_z) / LightGrid::kTile));
        int near = 0, near_tiles = 0;
        for (int z = 0; z < N; ++z)
            for (int x = 0; x < N; ++x) {
                const int n = int(g.tiles[size_t(z) * N + size_t(x)] >> 24);
                s.most = std::max(s.most, n), s.full += n >= lights_per_tile_;
                if (std::abs(x - ex) <= 2 && std::abs(z - ez) <= 2) near += n, ++near_tiles;
            }
        s.near_mean = near_tiles ? float(near) / float(near_tiles) : 0.0f;
    }
    if (g.count == 0) return;
    SDL_GPUDevice* d = ctx_.device();
    const Uint32 sizes[2] = {Uint32(g.data.size() * sizeof(uint32_t)), Uint32(g.tiles.size() * sizeof(uint32_t))};
    for (int i = 0; i < 2; ++i)
        if (sizes[i] > light_sizes_[i]) {
            Uint32 n = light_sizes_[i];
            while (n < sizes[i]) n *= 2;
            SDL_GPUBuffer* b = light_buffer(n);
            if (!b) return;
            SDL_ReleaseGPUBuffer(d, light_buffers_[i]);
            light_buffers_[i] = b, light_sizes_[i] = n;
        }
    const Uint32 total = sizes[0] + sizes[1];
    if (total > light_upload_size_) {
        if (light_upload_) SDL_ReleaseGPUTransferBuffer(d, light_upload_);
        Uint32 n = std::max(light_upload_size_, 4096u);
        while (n < total) n *= 2;
        SDL_GPUTransferBufferCreateInfo ti{};
        ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        ti.size = n;
        light_upload_ = SDL_CreateGPUTransferBuffer(d, &ti);
        light_upload_size_ = light_upload_ ? n : 0;
        if (!light_upload_) return;
    }
    auto* at = static_cast<unsigned char*>(SDL_MapGPUTransferBuffer(d, light_upload_, true));
    if (!at) return;
    std::memcpy(at, g.data.data(), sizes[0]);
    std::memcpy(at + sizes[0], g.tiles.data(), sizes[1]);
    SDL_UnmapGPUTransferBuffer(d, light_upload_);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    for (int i = 0; i < 2; ++i) {
        const SDL_GPUTransferBufferLocation from{light_upload_, i == 0 ? 0 : sizes[0]};
        const SDL_GPUBufferRegion to{light_buffers_[i], 0, sizes[i]};
        SDL_UploadToGPUBuffer(copy, &from, &to, true);
    }
    SDL_EndGPUCopyPass(copy);
    lights_grid_[0] = g.origin_x, lights_grid_[1] = g.origin_z, lights_grid_[2] = LightGrid::kTile, lights_grid_[3] = float(LightGrid::kSide);
    if (lights_draw_ > 0 || lights_car_ > 0 || lights_cull_draws_) grid_ = std::move(g), grid_eyes_ = eyes;
}

namespace {
// A half float for 0 and up (the simulated sky's table; the least go to 0, past the most held there).
Uint16 half_of(float v) {
    if (!(v > 6.1e-5f)) return 0;
    Uint32 bits;
    v = std::min(v, 65000.0f);
    std::memcpy(&bits, &v, sizeof bits);
    return Uint16((bits + 0x1000u - 0x38000000u) >> 13);
}
float float_of_half(uint32_t h) {
    const uint32_t sign = (h & 0x8000u) << 16, exp = (h >> 10) & 0x1fu, mant = h & 0x3ffu;
    uint32_t x;
    if (exp == 0) {
        if (mant == 0) x = sign;
        else {
            int e = -1;
            uint32_t m = mant;
            do ++e, m <<= 1;
            while ((m & 0x400u) == 0);
            x = sign | uint32_t(127 - 15 - e) << 23 | (m & 0x3ffu) << 13;
        }
    } else if (exp == 31) x = sign | 0x7f800000u | mant << 13;
    else x = sign | (exp + 127 - 15) << 23 | mant << 13;
    float f;
    std::memcpy(&f, &x, 4);
    return f;
}
} // namespace

bool ForwardRenderer::lit_by_grid(const gr::Vec3& center, float radius) const {
    const LightGrid& g = grid_;
    if (g.tiles.empty() || g.count <= 0) return false;
    constexpr int N = LightGrid::kSide;
    auto tile = [&](float v, float o) { return std::clamp(int(std::floor((v - o) / LightGrid::kTile)), 0, N - 1); };
    const int x0 = tile(center.x - radius, g.origin_x), x1 = tile(center.x + radius, g.origin_x);
    const int z0 = tile(center.z - radius, g.origin_z), z1 = tile(center.z + radius, g.origin_z);
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
            const uint32_t word = g.tiles[size_t(z) * N + size_t(x)];
            const uint32_t n = word >> 24, start = uint32_t(N * N) + (word & 0xffffffu);
            for (uint32_t i = 0; i < n; ++i) {
                const uint32_t* a = &g.data[size_t(g.tiles[start + i]) * LightGrid::kVec4s * 4];
                float m[4];
                std::memcpy(m, a, sizeof m);
                const gr::Vec3 mid{m[0], m[1], m[2]};
                const gr::Vec3 to = center - mid;
                const float d = gr::length(to);
                if (d >= m[3] + radius) continue; // (its sphere out of the mesh's)
                // A spot without a line: its cone against the sphere (the angle to the sphere's middle, less the angle
                // the sphere spans, within the cone's half angle). Its flat top and its floor not asked: more draws lit.
                const float outer = float_of_half(a[5] >> 16);
                const gr::Vec3 line{float_of_half(a[8] & 0xffffu), float_of_half(a[8] >> 16), float_of_half(a[9] & 0xffffu)};
                const bool bound = (a[10] & 0x8000u) != 0; // (its middle its bounding sphere's, `line` from it to the apex)
                if (outer >= 1.5f || (!bound && gr::dot(line, line) > 0)) return true;
                const gr::Vec3 apex = bound ? mid + line : mid;
                const gr::Vec3 v = center - apex;
                const float dv = gr::length(v);
                if (dv <= radius + 0.1f) return true;
                const gr::Vec3 dir{float_of_half(a[6] & 0xffffu), float_of_half(a[6] >> 16), float_of_half(a[7] & 0xffffu)};
                const float dl = std::max(gr::length(dir), 1e-6f);
                const float apart = std::acos(std::clamp(gr::dot(v, dir) / (dv * dl), -1.0f, 1.0f));
                const float spans = std::asin(std::clamp(radius / dv, 0.0f, 1.0f));
                if (apart - spans <= std::acos(std::clamp(outer, -1.0f, 1.0f)) + 0.02f) return true;
            }
        }
    return false;
}

void ForwardRenderer::draw_wet_lamps(SDL_GPUCommandBuffer* cmd, const Lighting& light, const Views& views) {
    wet_lamps_ready_ = false;
    if (wet_lamps_side_ <= 0 || !wet_lamps_pipeline_ || (light.water <= 0 && light.wetness <= 0) || !light.lights || light.lights->empty() ||
        light.road_below <= 0 || views.count < 1)
        return;
    const gr::Vec3 eyes = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const std::vector<WetLamp> lamps = pick_wet_lamps(*light.lights, eyes, eyes.y - light.road_below);
    if (lamps.empty()) return;
    SDL_GPUDevice* device = ctx_.device();
    if (!wet_lamps_ || wet_lamps_made_ != wet_lamps_side_) {
        if (wet_lamps_) SDL_ReleaseGPUTexture(device, wet_lamps_), wet_lamps_ = nullptr;
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        ci.format = wet_lamps_format_;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;
        ci.width = ci.height = Uint32(wet_lamps_side_);
        ci.layer_count_or_depth = 1;
        ci.num_levels = 1;
        wet_lamps_ = SDL_CreateGPUTexture(device, &ci);
        wet_lamps_made_ = wet_lamps_side_;
        if (!wet_lamps_) {
            LOG_WARN("forward renderer: wet lamps' map: %s", SDL_GetError());
            return;
        }
    }
    WetLampsUniforms u{};
    u.eye[0] = kWetLampGlare, u.eye[3] = light.road_below;
    // Water's highlight, as wet as the film and its standing water make the road; normalized, (n + 8) / 8 pi.
    const float n = wet_lamps_exponent(light.water);
    u.gloss[0] = n, u.gloss[1] = (n + 8) / (8 * 3.14159265f) * kWetLampGain * std::clamp(light.wetness + light.water, 0.0f, 1.0f);
    u.gloss[2] = float(lamps.size()), u.gloss[3] = 1.0f / float(wet_lamps_side_);
    std::copy(lamps.begin(), lamps.end(), u.lamp);
    SDL_GPUColorTargetInfo ct{};
    ct.texture = wet_lamps_;
    ct.load_op = SDL_GPU_LOADOP_DONT_CARE; // (every texel written)
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
    if (!pass) return;
    SDL_BindGPUGraphicsPipeline(pass, wet_lamps_pipeline_);
    SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    wet_lamps_ready_ = true;
}

// shaders/puddles.frag's (std140).
struct PuddleMapUniforms {
    float at[4];     // the map's corner (world x and z), a texel's side, its side in texels
    float height[4]; // the height at depth 0, the metres from depth 0 to 1, the height the map's heights are from
};

bool ForwardRenderer::create_puddles() {
    if (puddle_map_ && puddle_height_ && puddle_height_pipeline_ && puddle_map_pipeline_ && puddle_point_ && puddle_sampler_) return true;
    if (puddles_failed_) return false;
    puddles_failed_ = true; // (until made)
    SDL_GPUDevice* device = ctx_.device();
    // The heights: depth in 32-bit floats (16 bits would hold them to 3 mm over the 200 m drawn).
    const SDL_GPUTextureUsageFlags depth_usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    if (!SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D, depth_usage)) {
        LOG_WARN("forward renderer: puddles: no sampled 32-bit depth");
        return false;
    }
    puddle_depth_format_ = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D;
    ci.format = puddle_depth_format_;
    ci.usage = depth_usage;
    ci.width = ci.height = Uint32(kPuddleTexels);
    ci.layer_count_or_depth = 1, ci.num_levels = 1;
    puddle_height_ = SDL_CreateGPUTexture(device, &ci);
    // The map (layer 0) and the pavement's hollows (layer 1, its mipmaps read far off), in u_mirror's place.
    ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.layer_count_or_depth = 2;
    ci.num_levels = 1;
    for (int side = kPuddleTexels; side > 1; side /= 2) ++ci.num_levels;
    puddle_map_ = SDL_CreateGPUTexture(device, &ci);
    SDL_GPUSamplerCreateInfo si{};
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_NEAREST;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    puddle_point_ = SDL_CreateGPUSampler(device, &si);
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR, si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    si.address_mode_u = si.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT; // (the hollows' tile; the map fades out
    si.max_lod = 16;                                                            // before its edge)
    puddle_sampler_ = SDL_CreateGPUSampler(device, &si);
    SDL_GPUShader* vs = ctx_.create_shader(spirv(shaders::shadow_vert_spv, sizeof(shaders::shadow_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::shadow_frag_spv, sizeof(shaders::shadow_frag_spv)), false, 0, 0);
    SDL_GPUShader* full = ctx_.create_shader(spirv(shaders::wet_lamps_vert_spv, sizeof(shaders::wet_lamps_vert_spv)), true, 0, 0);
    SDL_GPUShader* map = ctx_.create_shader(spirv(shaders::puddles_frag_spv, sizeof(shaders::puddles_frag_spv)), false, 1, 1);
    if (vs && fs && full && map && puddle_height_ && puddle_map_ && puddle_point_ && puddle_sampler_) {
        // The roads' tops: their height as depth (1 the highest drawn), the highest kept.
        SDL_GPUVertexBufferDescription vb{};
        vb.slot = 0;
        vb.pitch = sizeof(gt3r::scene::Vertex);
        vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        SDL_GPUVertexAttribute attrs[2] = {
            {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(gt3r::scene::Vertex, pos))},
            {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(gt3r::scene::Vertex, uv))},
        };
        SDL_GPUGraphicsPipelineCreateInfo pi{};
        pi.vertex_shader = vs, pi.fragment_shader = fs;
        pi.vertex_input_state.vertex_buffer_descriptions = &vb, pi.vertex_input_state.num_vertex_buffers = 1;
        pi.vertex_input_state.vertex_attributes = attrs, pi.vertex_input_state.num_vertex_attributes = 2;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = true;
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER;
        pi.target_info.num_color_targets = 0;
        pi.target_info.has_depth_stencil_target = true;
        pi.target_info.depth_stencil_format = puddle_depth_format_;
        puddle_height_pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &pi);
        // The map: one triangle over it.
        SDL_GPUColorTargetDescription color{};
        color.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        SDL_GPUGraphicsPipelineCreateInfo mi{};
        mi.vertex_shader = full, mi.fragment_shader = map;
        mi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        mi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        mi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        mi.target_info.color_target_descriptions = &color, mi.target_info.num_color_targets = 1;
        puddle_map_pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &mi);
    }
    for (SDL_GPUShader* sh : {vs, fs, full, map})
        if (sh) SDL_ReleaseGPUShader(device, sh);
    if (!puddle_height_ || !puddle_map_ || !puddle_point_ || !puddle_sampler_ || !puddle_height_pipeline_ || !puddle_map_pipeline_) {
        LOG_WARN("forward renderer: puddles: %s", SDL_GetError());
        return false;
    }
    puddles_failed_ = false;
    return true;
}

void ForwardRenderer::draw_puddles(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views, const Lighting& light) {
    puddles_ready_ = false;
    if (!light.puddles || (light.wetness <= 0 && light.water <= 0) || views.count < 1 || !create_puddles()) return;
    const gr::Vec3 eye = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const float half = 0.5f * kPuddleTexels * kPuddleTexel, step = 2 * half / 8;
    // Its middle on a grid of an eighth of its side (whole texels, so the map's texels stay where they are in the world).
    const float mx = std::floor(eye.x / step + 0.5f) * step, mz = std::floor(eye.z / step + 0.5f) * step;
    if (!puddle_hollows_) {
        // The pavement's hollows, once (puddles.frag, layer 1), and their mipmaps.
        SDL_GPUColorTargetInfo ct{};
        ct.texture = puddle_map_, ct.layer_or_depth_plane = 1;
        ct.load_op = SDL_GPU_LOADOP_DONT_CARE, ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (!pass) return;
        PuddleMapUniforms u{};
        u.at[3] = float(kPuddleTexels), u.height[3] = 1;
        SDL_BindGPUGraphicsPipeline(pass, puddle_map_pipeline_);
        const SDL_GPUTextureSamplerBinding tb{puddle_height_, puddle_point_}; // (not read)
        SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
        SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
        SDL_GenerateMipmapsForGPUTexture(cmd, puddle_map_);
        puddle_hollows_ = true;
    }
    if (!puddle_drawn_ || puddle_at_[0] != mx || puddle_at_[1] != mz) {
        constexpr float kBelow = 100, kAbove = 100; // the heights drawn about the eyes
        const float bottom = eye.y - kBelow;
        // Straight down over it, as the lights on the ground's (prepare_ground): clip x along the world's x, y against
        // its z, depth the height from the bottom (1 at the top).
        gr::Mat4 down;
        for (int k = 0; k < 16; ++k) down.m[size_t(k)] = 0;
        down.at(0, 0) = 1 / half, down.at(0, 3) = -mx / half;
        down.at(1, 2) = -1 / half, down.at(1, 3) = mz / half;
        down.at(2, 1) = 1 / (kBelow + kAbove), down.at(2, 3) = -bottom / (kBelow + kAbove);
        down.at(3, 3) = 1;
        SDL_GPUDepthStencilTargetInfo dt{};
        dt.texture = puddle_height_, dt.clear_depth = 0, dt.load_op = SDL_GPU_LOADOP_CLEAR, dt.store_op = SDL_GPU_STOREOP_STORE;
        dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, nullptr, 0, &dt);
        if (!pass) return;
        SDL_BindGPUGraphicsPipeline(pass, puddle_height_pipeline_);
        // The still items' roads in the square, at the detail the eyes see them at.
        for (const Item& item : items) {
            if (item.moves || item.travels || item.hidden || item.mirrors_only || !item.model || !item.model->valid() || !item.surfaces) continue;
            bool bound = false;
            const auto& meshes = item.model->meshes();
            for (size_t mi = 0; mi < meshes.size(); ++mi) {
                const gr::GpuModel::MeshInfo& mesh = meshes[mi];
                if (mesh.lod != 0 || !item.has(mi) || mi >= item.surfaces->size()) continue;
                const MeshSurface& surface = (*item.surfaces)[mi];
                if (surface.wet != MeshSurface::Wet::Road || left_out(&surface)) continue;
                const gr::Mat4 world = item.placement * mesh.transform;
                const gr::Vec3 c = world.transform_point(mesh.center);
                if (std::fabs(c.x - mx) > half + mesh.radius || std::fabs(c.z - mz) > half + mesh.radius) continue;
                if (!in_reach(views.reach(), world, mesh.center, &surface, eye)) continue;
                if (!bound) {
                    const SDL_GPUBufferBinding vbuf{item.model->vertex_buffer(), 0};
                    SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
                    const SDL_GPUBufferBinding ibuf{item.model->index_buffer(), 0};
                    SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                    bound = true;
                }
                ShadowVertexUniforms vu{};
                for (int k = 0; k < 16; ++k) vu.light_vp[k] = down.m[size_t(k)], vu.model[k] = world.m[size_t(k)];
                SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
                for (const gt3r::scene::Primitive& p : mesh.primitives)
                    if (!(p.flags & gt3r::scene::kAlphaBlend) && p.index_count)
                        SDL_DrawGPUIndexedPrimitives(pass, p.index_count, 1, mesh.index_offset + p.first_index, mesh.vertex_offset, 0);
            }
        }
        SDL_EndGPURenderPass(pass);
        // The map from the heights.
        SDL_GPUColorTargetInfo ct{};
        ct.texture = puddle_map_, ct.load_op = SDL_GPU_LOADOP_DONT_CARE, ct.store_op = SDL_GPU_STOREOP_STORE; // (every texel written)
        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (!pass) return;
        PuddleMapUniforms u{};
        u.at[0] = mx - half, u.at[1] = mz - half, u.at[2] = kPuddleTexel, u.at[3] = float(kPuddleTexels);
        u.height[0] = bottom, u.height[1] = kBelow + kAbove, u.height[2] = eye.y;
        SDL_BindGPUGraphicsPipeline(pass, puddle_map_pipeline_);
        const SDL_GPUTextureSamplerBinding tb{puddle_height_, puddle_point_};
        SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
        SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
        puddle_drawn_ = true, puddle_at_[0] = mx, puddle_at_[1] = mz, puddle_ref_ = eye.y;
    }
    puddles_ready_ = true;
}

void ForwardRenderer::push_draw_lights(SDL_GPUCommandBuffer* cmd, const gr::Vec3& centre, float radius, int most) {
    // The lights of the grid's tiles under the mesh's sphere that reach it, nearest the eyes first, up to lights_draw_.
    struct List {
        uint32_t count[4] = {};
        uint32_t data[16 * LightGrid::kVec4s * 4] = {};
    } list;
    const LightGrid& g = grid_;
    constexpr int N = LightGrid::kSide;
    auto tile = [&](float v, float o) { return std::clamp(int(std::floor((v - o) / LightGrid::kTile)), 0, N - 1); };
    const int x0 = tile(centre.x - radius, g.origin_x), x1 = tile(centre.x + radius, g.origin_x);
    const int z0 = tile(centre.z - radius, g.origin_z), z1 = tile(centre.z + radius, g.origin_z);
    static thread_local std::vector<std::pair<float, uint32_t>> found;
    found.clear();
    if (!g.tiles.empty() && g.count > 0)
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) {
                const uint32_t word = g.tiles[size_t(z) * N + size_t(x)];
                const uint32_t n = word >> 24, start = uint32_t(N * N) + (word & 0xffffffu);
                for (uint32_t i = 0; i < n; ++i) {
                    const uint32_t k = g.tiles[start + i];
                    if (std::any_of(found.begin(), found.end(), [&](const auto& f) { return f.second == k; })) continue;
                    const uint32_t* a = &g.data[size_t(k) * LightGrid::kVec4s * 4];
                    float m[4];
                    std::memcpy(m, a, sizeof m);
                    const gr::Vec3 mid{m[0], m[1], m[2]};
                    if (gr::length(mid - centre) >= m[3] + radius) continue; // (out of the mesh's reach)
                    found.push_back({gr::length(mid - grid_eyes_), k});
                }
            }
    const size_t keep = std::min(found.size(), size_t(most));
    std::partial_sort(found.begin(), found.begin() + ptrdiff_t(keep), found.end());
    list.count[0] = uint32_t(keep);
    for (size_t i = 0; i < keep; ++i)
        std::memcpy(&list.data[i * LightGrid::kVec4s * 4], &g.data[size_t(found[i].second) * LightGrid::kVec4s * 4], LightGrid::kVec4s * 16);
    SDL_PushGPUFragmentUniformData(cmd, 3, &list, Uint32(sizeof(list.count) + keep * LightGrid::kVec4s * 16));
}

namespace {

// The eyes' fragment shader's forms (forward.frag, compile_shaders.py): each EyeLights' opaque and cut-out; theirs with
// RIPPLES (none for DrawLights) and CARS; LowLights' for the ground and whole (EyePipelines::ground, whole).
struct Spv {
    const unsigned char* code;
    size_t size;
};
#define OPENAC_SPV(name) Spv{shaders::name##_spv, sizeof(shaders::name##_spv)}
const Spv kEyeForms[5][2] = {{OPENAC_SPV(forward_frag), OPENAC_SPV(forward_frag_cutout)},
                             {OPENAC_SPV(forward_frag_low), OPENAC_SPV(forward_frag_cutout_low)},
                             {OPENAC_SPV(forward_frag_unlit), OPENAC_SPV(forward_frag_cutout_unlit)},
                             {OPENAC_SPV(forward_frag_draw), OPENAC_SPV(forward_frag_cutout_draw)},
                             {OPENAC_SPV(forward_frag_low_top), OPENAC_SPV(forward_frag_cutout_low_top)}};
const Spv kEyeRipples[5] = {OPENAC_SPV(forward_frag_ripples), OPENAC_SPV(forward_frag_low_ripples), OPENAC_SPV(forward_frag_unlit_ripples),
                            Spv{nullptr, 0}, OPENAC_SPV(forward_frag_low_top_ripples)};
const Spv kEyeCars[5][2] = {{OPENAC_SPV(forward_frag_car), OPENAC_SPV(forward_frag_cutout_car)},
                            {OPENAC_SPV(forward_frag_low_car), OPENAC_SPV(forward_frag_cutout_low_car)},
                            {OPENAC_SPV(forward_frag_unlit_car), OPENAC_SPV(forward_frag_cutout_unlit_car)},
                            {OPENAC_SPV(forward_frag_draw_car), OPENAC_SPV(forward_frag_cutout_draw_car)},
                            {OPENAC_SPV(forward_frag_low_top_car), OPENAC_SPV(forward_frag_cutout_low_top_car)}};
const Spv kEyeGround[2] = {OPENAC_SPV(forward_frag_low_ground), OPENAC_SPV(forward_frag_cutout_low_ground)};
const Spv kEyeWhole[2] = {OPENAC_SPV(forward_frag_low_whole), OPENAC_SPV(forward_frag_cutout_low_whole)};

} // namespace

void log_switches(const ShaderSwitches& s) {
    std::printf("the eyes' shaders made for the switches: %s light, shadows %s, reflection %s, wet %s, haze %s, exposure curves %d\n",
                s.linear == 2 ? "either" : s.linear ? "linear" : "display space", s.shadows ? "on" : "out", s.reflection ? "on" : "out",
                s.wet ? "on" : "out", s.haze ? "on" : "out", s.curves);
}

ShaderSwitches ForwardRenderer::switches_for(const Lighting& light) const {
    ShaderSwitches s;
    if (!specialized_) return s;
    s.linear = light.linear ? 1 : 0;
    s.shadows = shadows();
    s.reflection = reflection_options_.size > 0;
    s.wet = light.may_wet || light.wetness > 0 || light.water > 0 || light.puddles || light.car_wetness > 0;
    s.haze = light.may_haze || light.sun_haze > 0;
    // (A light exposed without saying so: every curve.)
    s.curves = !light.linear ? 0 : light.exposure > 0 && !light.may_curves ? 63 : light.may_curves;
    return s;
}

bool ForwardRenderer::make_eye_shaders(const ShaderSwitches& s, EyeShaders& out) {
    // (forward.frag's constant_id: kLinear 0, kShadows 1, kReflection 2, kWet 3, kHaze 4; 2 as compiled. expose.glsl's kCurves 5.)
    const std::vector<std::pair<uint32_t, int32_t>> values = {
        {0, s.linear}, {1, s.shadows ? 2 : 0}, {2, s.reflection ? 2 : 0}, {3, s.wet ? 2 : 0}, {4, s.haze ? 2 : 0}, {5, s.curves}};
    const auto make = [&](const Spv& spv, Uint32 uniform_buffers) -> SDL_GPUShader* {
        if (!spv.code) return nullptr;
        const std::vector<uint32_t> code = specialize_spirv(spv.code, spv.size, values);
        if (code.empty()) return nullptr;
        return eye_shader(ctx_, gr::ShaderCode{reinterpret_cast<const unsigned char*>(code.data()), code.size() * 4, nullptr, nullptr, nullptr, nullptr},
                          uniform_buffers);
    };
    for (int e = 0; e < kEyeLights; ++e) {
        const Uint32 buffers = e == DrawLights ? 4 : 3; // (each draw's own list: a fourth)
        for (int k = 0; k < 2; ++k) out.fs[e][k] = make(kEyeForms[e][k], buffers);
        out.ripples[e] = make(kEyeRipples[e], buffers);
        // (A car's form where both are made, else the cars draw without it.)
        for (int k = 0; k < 2; ++k) out.car[e][k] = make(kEyeCars[e][k], buffers);
        if (!out.car[e][0] || !out.car[e][1])
            for (SDL_GPUShader*& sh : out.car[e])
                if (sh) SDL_ReleaseGPUShader(ctx_.device(), sh), sh = nullptr;
    }
    for (int k = 0; k < 2; ++k) out.ground[k] = make(kEyeGround[k], 3), out.whole[k] = make(kEyeWhole[k], 3);
    for (const auto& form : out.fs)
        if (!form[0] || !form[1]) return false;
    return true;
}

void ForwardRenderer::release_eye_shaders(EyeShaders& shaders) {
    SDL_GPUDevice* d = ctx_.device();
    for (int e = 0; e < kEyeLights; ++e)
        for (SDL_GPUShader*& sh : {std::ref(shaders.fs[e][0]), std::ref(shaders.fs[e][1]), std::ref(shaders.ripples[e]), std::ref(shaders.car[e][0]),
                                   std::ref(shaders.car[e][1])})
            if (sh) SDL_ReleaseGPUShader(d, sh), sh = nullptr;
    for (SDL_GPUShader*& sh : {std::ref(shaders.ground[0]), std::ref(shaders.ground[1]), std::ref(shaders.whole[0]), std::ref(shaders.whole[1])})
        if (sh) SDL_ReleaseGPUShader(d, sh), sh = nullptr;
}

bool ForwardRenderer::build_switches(const ShaderSwitches& s) {
    if (!eye_vs_) return false;
    EyeShaders shaders;
    bool made = make_eye_shaders(s, shaders);
    if (made) {
        std::swap(eye_shaders_, shaders);
        EyeSet set;
        made = make_eye_set(set, target_.samples);
        release_eye_set(set);
        std::swap(eye_shaders_, shaders);
    }
    release_eye_shaders(shaders);
    return made;
}

uint64_t ForwardRenderer::shaders_id() {
    uint64_t h = 14695981039346656037ull; // (FNV-1a)
    const auto add = [&](const Spv& s) {
        for (size_t i = 0; i < s.size; ++i) h = (h ^ s.code[i]) * 1099511628211ull;
    };
    for (int e = 0; e < 5; ++e) {
        for (int k = 0; k < 2; ++k) add(kEyeForms[e][k]), add(kEyeCars[e][k]);
        add(kEyeRipples[e]);
    }
    for (int k = 0; k < 2; ++k) add(kEyeGround[k]), add(kEyeWhole[k]);
    add(OPENAC_SPV(forward_vert_multiview));
    return h;
}
#undef OPENAC_SPV

bool ForwardRenderer::specialize(const ShaderSwitches& s) {
    if (s == switches_ || !eye_vs_) return true;
    if (ready_.set.made && ready_.switches == s && ready_.set.samples == target_.samples) {
        std::swap(eye_shaders_, ready_.shaders), std::swap(switches_, ready_.switches);
        swap_eye_set(ready_.set);
        release_eye_set(spare_);
        log_switches(s);
        std::printf("  ready beside the last\n");
        return true;
    }
    const Uint64 begun = SDL_GetTicks();
    EyeShaders next;
    if (!make_eye_shaders(s, next)) {
        release_eye_shaders(next);
        LOG_WARN("forward renderer: the eyes' shaders for other switches cannot be made: %s", SDL_GetError());
        return false;
    }
    std::swap(eye_shaders_, next);
    EyeSet set;
    if (!make_eye_set(set, target_.samples)) {
        release_eye_set(set);
        std::swap(eye_shaders_, next);
        release_eye_shaders(next);
        LOG_WARN("forward renderer: the eyes' pipelines for other switches cannot be made: %s", SDL_GetError());
        return false;
    }
    swap_eye_set(set);
    release_eye_set(set);    // (the last ones: released when the frames drawn with them are done)
    release_eye_set(spare_); // (another count of samples': made again from these when wanted)
    release_eye_shaders(next);
    switches_ = s;
    log_switches(s);
    std::printf("  in %d ms\n", int(SDL_GetTicks() - begun));
    return true;
}

void ForwardRenderer::keep_ready(const Lighting& light) {
    if (!eye_vs_ || !specialized_ || light.next_curves == light.may_curves) return;
    ShaderSwitches s = switches_for(light);
    s.curves = light.next_curves;
    if (s == switches_ || (ready_.tried && ready_.switches == s)) return;
    release_eye_set(ready_.set), release_eye_shaders(ready_.shaders);
    ready_.switches = s, ready_.tried = true;
    if (!make_eye_shaders(s, ready_.shaders)) {
        release_eye_shaders(ready_.shaders);
        return;
    }
    std::swap(eye_shaders_, ready_.shaders);
    if (!make_eye_set(ready_.set, target_.samples)) release_eye_set(ready_.set);
    std::swap(eye_shaders_, ready_.shaders);
}

bool ForwardRenderer::make_eye_set(EyeSet& set, SDL_GPUSampleCount samples) {
    release_eye_set(set);
    const PipelineTarget pt{target_.color, target_.depth, samples, target_.views, target_.density_map, false};
    PipelineTarget marked = pt;
    marked.keep_alpha = true;
    for (int e = 0; e < kEyeLights; ++e) {
        EyePipelines& p = set.eyes[e];
        SDL_GPUShader *opaque = eye_shaders_.fs[e][0], *cut = eye_shaders_.fs[e][1];
        p.opaque = mesh_pipeline(eye_vs_, opaque, Opaque, pt);
        p.cutout = mesh_pipeline(eye_vs_, cut, Cutout, pt);
        p.blended = mesh_pipeline(eye_vs_, cut, Blended, pt);
        p.cutout_marked = mesh_pipeline(eye_vs_, cut, Cutout, marked);
        p.blended_marked = mesh_pipeline(eye_vs_, cut, Blended, marked);
        if (eye_shaders_.ripples[e]) p.rippling = mesh_pipeline(eye_vs_, eye_shaders_.ripples[e], Opaque, pt);
        const auto five = [&](EyePipelines::Five& f, SDL_GPUShader* op, SDL_GPUShader* cu) {
            if (!op || !cu) return;
            f.opaque = mesh_pipeline(eye_vs_, op, Opaque, pt);
            f.cutout = mesh_pipeline(eye_vs_, cu, Cutout, pt);
            f.blended = mesh_pipeline(eye_vs_, cu, Blended, pt);
            f.cutout_marked = mesh_pipeline(eye_vs_, cu, Cutout, marked);
            f.blended_marked = mesh_pipeline(eye_vs_, cu, Blended, marked);
        };
        five(p.car, eye_shaders_.car[e][0], eye_shaders_.car[e][1]);
        if (e == LowLights)
            five(p.ground, eye_shaders_.ground[0], eye_shaders_.ground[1]), five(p.whole, eye_shaders_.whole[0], eye_shaders_.whole[1]);
    }
    set.sky = sky_pipeline(pt);
    set.rain = rain_pipeline(pt, false);
    set.bolt = bolt_pipeline(pt);
    set.splash = rain_pipeline(pt, true);
    set.windscreen = windscreen_pipeline(pt);
    set.samples = samples;
    const EyePipelines& e = set.eyes[TileLights];
    set.made = e.opaque && e.cutout && e.blended;
    return set.made;
}

void ForwardRenderer::release_eye_set(EyeSet& set) {
    SDL_GPUDevice* d = ctx_.device();
    for (EyePipelines& e : set.eyes)
        for (SDL_GPUGraphicsPipeline** p : {&e.opaque, &e.cutout, &e.blended, &e.cutout_marked, &e.blended_marked, &e.rippling,
                                            &e.car.opaque, &e.car.cutout, &e.car.blended, &e.car.cutout_marked, &e.car.blended_marked,
                                            &e.ground.opaque, &e.ground.cutout, &e.ground.blended, &e.ground.cutout_marked, &e.ground.blended_marked,
                                            &e.whole.opaque, &e.whole.cutout, &e.whole.blended, &e.whole.cutout_marked, &e.whole.blended_marked})
            if (*p) SDL_ReleaseGPUGraphicsPipeline(d, *p), *p = nullptr;
    for (SDL_GPUGraphicsPipeline** p : {&set.sky, &set.rain, &set.splash, &set.windscreen, &set.bolt})
        if (*p) SDL_ReleaseGPUGraphicsPipeline(d, *p), *p = nullptr;
    set.made = false;
}

void ForwardRenderer::swap_eye_set(EyeSet& set) {
    std::swap(target_.samples, set.samples);
    for (int e = 0; e < kEyeLights; ++e) std::swap(eye_pipelines_[e], set.eyes[e]);
    std::swap(sky_, set.sky), std::swap(rain_, set.rain), std::swap(splash_, set.splash), std::swap(windscreen_, set.windscreen);
    std::swap(bolt_, set.bolt);
    const EyePipelines& e = set.eyes[TileLights];
    set.made = e.opaque && e.cutout && e.blended;
}

bool ForwardRenderer::prepare_samples(SDL_GPUSampleCount samples) {
    if (samples == target_.samples || (spare_.made && spare_.samples == samples)) return true;
    return eye_vs_ && make_eye_set(spare_, samples);
}

bool ForwardRenderer::use_samples(SDL_GPUSampleCount samples) {
    if (samples == target_.samples) return true;
    if (!prepare_samples(samples)) return false;
    swap_eye_set(spare_);
    return true;
}

ForwardRenderer::~ForwardRenderer() {
    SDL_GPUDevice* d = ctx_.device();
    if (black_) SDL_ReleaseGPUTexture(d, black_);
    if (wet_blank_) SDL_ReleaseGPUTexture(d, wet_blank_);
    release_eye_set(spare_);
    release_eye_set(ready_.set), release_eye_shaders(ready_.shaders);
    if (eye_vs_) SDL_ReleaseGPUShader(d, eye_vs_);
    release_eye_shaders(eye_shaders_);
    for (const EyePipelines& e : eye_pipelines_)
        for (SDL_GPUGraphicsPipeline* p : {e.opaque, e.cutout, e.blended, e.cutout_marked, e.blended_marked, e.rippling, e.car.opaque,
                                           e.car.cutout, e.car.blended, e.car.cutout_marked, e.car.blended_marked, e.ground.opaque,
                                           e.ground.cutout, e.ground.blended, e.ground.cutout_marked, e.ground.blended_marked,
                                           e.whole.opaque, e.whole.cutout, e.whole.blended, e.whole.cutout_marked, e.whole.blended_marked})
            if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (SDL_GPUGraphicsPipeline* p : {sky_, rain_, splash_, windscreen_, bolt_, shadow_opaque_, shadow_cutout_, motion_[0], motion_[1], motion_[2], motion_[3],
                                       reflection_pipeline_[0], reflection_pipeline_[1], reflection_pipeline_[2], cloud_pipeline_,
                                       mirror_temporal_[0], mirror_temporal_[1], edge_pipeline_[0], edge_pipeline_[1], low_pipeline_,
                                       low_steady_pipeline_, low_top_pipeline_, low_steady_top_pipeline_, low_fine_pipeline_,
                                       ground_fill_pipeline_, ground_motion_[0], ground_motion_[1], ground_motion_[2], ground_motion_[3],
                                       cover_motion_[0], cover_motion_[1], cover_motion_[2], cover_motion_[3],
                                       centre_motion_pipelines_[0], centre_motion_pipelines_[1], centre_motion_pipelines_[2], centre_motion_pipelines_[3], reproject_pipeline_, wet_lamps_pipeline_,
                                       puddle_height_pipeline_, puddle_map_pipeline_})
        if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (SDL_GPUTexture* t : {shadow_texture_, reflection_texture_, reflection_blank_, reflection_depth_, cloud_map_, moon_texture_, simulated_sky_, sky_blank_, cloud_light_, mirror_blank_,
                              edge_motion_, edge_near_, edge_across_, edge_depth_, low_lit_[0], low_lit_[1], low_towards_[0], low_towards_[1],
                              low_depth_[0], low_depth_[1], low_fresh_lit_, low_fresh_towards_, low_fresh_key_[0], low_fresh_key_[1], low_fresh_all_lit_,
                              low_fresh_all_towards_, low_eye_[0], low_eye_[1], low_key_[0], low_key_[1], low_source_, low_source_depth_,
                              low_fresh_depth_, ground_lit_, ground_towards_, ground_height_, ground_source_, ground_depth_,
                              centre_motion_, centre_depth_, wet_lamps_, puddle_height_, puddle_map_, cover_target_, cover_depth_})
        if (t) SDL_ReleaseGPUTexture(d, t);
    if (cover_fence_) SDL_WaitForGPUFences(d, true, &cover_fence_, 1), SDL_ReleaseGPUFence(d, cover_fence_);
    if (cover_download_) SDL_ReleaseGPUTransferBuffer(d, cover_download_);
    if (meter_fence_) SDL_WaitForGPUFences(d, true, &meter_fence_, 1), SDL_ReleaseGPUFence(d, meter_fence_);
    if (meter_download_) SDL_ReleaseGPUTransferBuffer(d, meter_download_);
    if (eye_meter_) SDL_ReleaseGPUTexture(d, eye_meter_);
    for (MirrorTarget& m : mirrors_) release_mirror(d, m);
    for (SDL_GPUBuffer* b : light_buffers_)
        if (b) SDL_ReleaseGPUBuffer(d, b);
    if (light_upload_) SDL_ReleaseGPUTransferBuffer(d, light_upload_);
    if (splash_ground_) SDL_ReleaseGPUBuffer(d, splash_ground_);
    if (splash_ground_upload_) SDL_ReleaseGPUTransferBuffer(d, splash_ground_upload_);
    for (int v = 0; v < 4; ++v)
        for (int k = 0; k < 3; ++k)
            for (SDL_GPUGraphicsPipeline* q : {mirror_pipeline_[v][k], mirror_multiview_[v][k]})
                if (q) SDL_ReleaseGPUGraphicsPipeline(d, q);
    if (mirror_point_) SDL_ReleaseGPUSampler(d, mirror_point_);
    if (cloud_light_upload_) SDL_ReleaseGPUTransferBuffer(d, cloud_light_upload_);
    for (SDL_GPUSampler* sm : {cloud_light_sampler_, shadow_sampler_, reflection_sampler_, reflection_levels_, mirror_repeat_, point_sampler_, low_sampler_, puddle_point_,
                             puddle_sampler_})
        if (sm) SDL_ReleaseGPUSampler(d, sm);
}

void ForwardRenderer::set_clouds(const Clouds& clouds) {
    SDL_GPUDevice* device = ctx_.device();
    clouds_ = false;
    if (clouds.quads.empty() || clouds.pictures.empty() || !reflection_sampler_) return;
    // The map: two channels where the device draws into and samples them (else four), sides of `size`.
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    const SDL_GPUTextureFormat format = SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, SDL_GPU_TEXTURETYPE_CUBE, usage)
                                            ? SDL_GPU_TEXTUREFORMAT_R8G8_UNORM
                                            : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const int size = std::clamp(clouds.size, 16, 4096);
    if (!cloud_map_ || cloud_size_ != size) {
        if (cloud_map_) SDL_ReleaseGPUTexture(device, cloud_map_);
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_CUBE;
        ci.format = format;
        ci.usage = usage;
        ci.width = ci.height = Uint32(size);
        ci.layer_count_or_depth = 6;
        ci.num_levels = 1;
        cloud_map_ = SDL_CreateGPUTexture(device, &ci);
        cloud_size_ = cloud_map_ ? size : 0;
    }
    if (!cloud_pipeline_) {
        SDL_GPUShader* vs = ctx_.create_shader(spirv(shaders::cloud_vert_spv, sizeof(shaders::cloud_vert_spv)), true, 0, 1);
        SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::cloud_frag_spv, sizeof(shaders::cloud_frag_spv)), false, 1, 0);
        if (vs && fs) {
            SDL_GPUColorTargetDescription color{};
            color.format = format;
            SDL_GPUColorTargetBlendState& b = color.blend_state;
            b.enable_blend = true;
            b.src_color_blendfactor = b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            b.dst_color_blendfactor = b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs;
            pi.fragment_shader = fs;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
            pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
            pi.target_info.color_target_descriptions = &color;
            pi.target_info.num_color_targets = 1;
            cloud_pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &pi);
        }
        for (SDL_GPUShader* sh : {vs, fs})
            if (sh) SDL_ReleaseGPUShader(device, sh);
    }
    if (!cloud_map_ || !cloud_pipeline_) {
        LOG_WARN("forward renderer: clouds: %s", SDL_GetError());
        return;
    }
    gr::Uploader up(device);
    std::vector<SDL_GPUTexture*> pictures;
    for (const Clouds::Picture& p : clouds.pictures)
        pictures.push_back(p.width && p.height && p.rgba.size() == size_t(p.width) * p.height
                               ? up.texture_rgba(p.width, p.height, p.rgba.data(), true)
                               : nullptr);
    bool ok = up.submit();
    SDL_GPUCommandBuffer* cmd = ok ? SDL_AcquireGPUCommandBuffer(device) : nullptr;
    for (int f = 0; f < 6 && cmd; ++f) {
        SDL_GPUColorTargetInfo ct{};
        ct.texture = cloud_map_;
        ct.layer_or_depth_plane = Uint32(f);
        ct.load_op = SDL_GPU_LOADOP_CLEAR; // (no clouds: all zero)
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (!pass) {
            ok = false;
            break;
        }
        SDL_BindGPUGraphicsPipeline(pass, cloud_pipeline_);
        CloudVertexUniforms u{};
        const gr::Mat4 vp = cube_face(f, {0, 0, 0}, 0.05f);
        for (int k = 0; k < 16; ++k) u.view_proj[k] = vp.m[size_t(k)];
        for (const Clouds::Quad& q : clouds.quads) {
            if (q.picture < 0 || size_t(q.picture) >= pictures.size() || !pictures[size_t(q.picture)]) continue;
            u.centre[0] = q.centre.x, u.centre[1] = q.centre.y, u.centre[2] = q.centre.z;
            u.right[0] = q.right.x, u.right[1] = q.right.y, u.right[2] = q.right.z;
            u.up[0] = q.up.x, u.up[1] = q.up.y, u.up[2] = q.up.z;
            SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u));
            const SDL_GPUTextureSamplerBinding pic{pictures[size_t(q.picture)], ctx_.sampler(true, true)};
            SDL_BindGPUFragmentSamplers(pass, 0, &pic, 1);
            SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
        }
        SDL_EndGPURenderPass(pass);
    }
    if (cmd) ok = SDL_SubmitGPUCommandBuffer(cmd) && ok;
    gr::note_gpu_submits(device, 1);
    for (SDL_GPUTexture* t : pictures) // (released once the GPU is done with them)
        if (t) SDL_ReleaseGPUTexture(device, t);
    if (!ok) LOG_WARN("forward renderer: clouds: %s", SDL_GetError());
    clouds_ = ok;
}

void ForwardRenderer::upload_simulated_sky(SDL_GPUCommandBuffer* cmd, const Lighting& light) {
    const std::vector<float>* from = light.sky.simulated;
    if (!from || from == simulated_from_) return;
    using A = light::Atmosphere;
    if (from->size() != size_t(A::kAcross) * A::kUp * A::kSuns * 4) return;
    simulated_from_ = from; // (tried once)
    SDL_GPUDevice* d = ctx_.device();
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_3D;
    ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    ci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.width = A::kAcross, ci.height = A::kUp, ci.layer_count_or_depth = A::kSuns, ci.num_levels = 1;
    if (!simulated_sky_) simulated_sky_ = SDL_CreateGPUTexture(d, &ci);
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = Uint32(from->size() * 2);
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(d, &ti);
    auto* at = tb && simulated_sky_ ? static_cast<Uint16*>(SDL_MapGPUTransferBuffer(d, tb, false)) : nullptr;
    if (!at) {
        LOG_WARN("forward renderer: the simulated sky: %s", SDL_GetError());
        if (tb) SDL_ReleaseGPUTransferBuffer(d, tb);
        return;
    }
    for (size_t i = 0; i < from->size(); ++i) at[i] = half_of((*from)[i]);
    SDL_UnmapGPUTransferBuffer(d, tb);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTextureTransferInfo src{tb, 0, A::kAcross, A::kUp};
    SDL_GPUTextureRegion dst{};
    dst.texture = simulated_sky_, dst.w = A::kAcross, dst.h = A::kUp, dst.d = A::kSuns;
    SDL_UploadToGPUTexture(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUTransferBuffer(d, tb);
}

void ForwardRenderer::upload_cloud_shadows(SDL_GPUCommandBuffer* cmd, const Lighting& light) {
    const CloudShadows* s = light.cloud_shadows;
    if (!s || s->texels().empty() || s->version() == cloud_light_version_) return;
    SDL_GPUDevice* d = ctx_.device();
    if (!cloud_light_) {
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D;
        ci.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
        ci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        ci.width = ci.height = CloudShadows::kSide, ci.layer_count_or_depth = ci.num_levels = 1;
        cloud_light_ = SDL_CreateGPUTexture(d, &ci);
        SDL_GPUSamplerCreateInfo si{};
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR; // (its sides repeating: the map goes round as the clouds go by)
        cloud_light_sampler_ = SDL_CreateGPUSampler(d, &si);
        SDL_GPUTransferBufferCreateInfo ti{};
        ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        ti.size = Uint32(s->texels().size());
        cloud_light_upload_ = SDL_CreateGPUTransferBuffer(d, &ti);
    }
    void* at = cloud_light_ && cloud_light_sampler_ && cloud_light_upload_ ? SDL_MapGPUTransferBuffer(d, cloud_light_upload_, true) : nullptr;
    if (!at) return;
    std::memcpy(at, s->texels().data(), s->texels().size());
    SDL_UnmapGPUTransferBuffer(d, cloud_light_upload_);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTextureTransferInfo src{cloud_light_upload_, 0, CloudShadows::kSide, CloudShadows::kSide};
    SDL_GPUTextureRegion dst{};
    dst.texture = cloud_light_, dst.w = dst.h = CloudShadows::kSide, dst.d = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, true);
    SDL_EndGPUCopyPass(copy);
    cloud_light_version_ = s->version();
}

void ForwardRenderer::update_clouds(SDL_GPUCommandBuffer* cmd, const Lighting& light, const Views& views) {
    upload_simulated_sky(cmd, light);
    upload_cloud_shadows(cmd, light);
    if (!light.sky.procedural) {
        if (cloud_cache_) cloud_cache_->update(cmd, {}, light, {}); // (nothing drawn: its count to 0)
        return;
    }
    if (!cloud_cache_) cloud_cache_ = std::make_unique<CloudCache>(ctx_);
    const gr::Vec3 eyes = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    cloud_cache_->update(cmd, *light.sky.procedural, light, eyes);
}

int ForwardRenderer::cloud_texels() const { return cloud_cache_ ? cloud_cache_->texels() : 0; }

void ForwardRenderer::create_shadow_resources() {
    SDL_GPUDevice* device = ctx_.device();
    const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    shadow_format_ = SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D_ARRAY, usage)
                         ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT
                         : SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    const bool on = shadow_options_.size > 0;
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ci.format = shadow_format_;
    ci.usage = usage;
    ci.width = ci.height = on ? Uint32(shadow_options_.size) : 1;
    ci.layer_count_or_depth = on ? Uint32(shadow_options_.cascades + 2) : 1; // and the moving and the travelling items' layers
    ci.num_levels = 1;
    ci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    shadow_texture_ = SDL_CreateGPUTexture(device, &ci);
    SDL_GPUSamplerCreateInfo si{};
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
    si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    si.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL; // lit where the point is no farther from the sun than the map's depth
    si.enable_compare = true;
    shadow_sampler_ = SDL_CreateGPUSampler(device, &si);
    if (!shadow_texture_ || !shadow_sampler_) {
        LOG_WARN("forward renderer: shadow map: %s", SDL_GetError());
        return;
    }
    if (!on) return;
    SDL_GPUShader* vs = ctx_.create_shader(spirv(shaders::shadow_vert_spv, sizeof(shaders::shadow_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::shadow_frag_spv, sizeof(shaders::shadow_frag_spv)), false, 0, 0);
    SDL_GPUShader* fs_cut = ctx_.create_shader(spirv(shaders::shadow_frag_cutout_spv, sizeof(shaders::shadow_frag_cutout_spv)), false, 1, 1);
    if (vs && fs && fs_cut) {
        SDL_GPUVertexBufferDescription vb{};
        vb.slot = 0;
        vb.pitch = sizeof(gt3r::scene::Vertex);
        vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        SDL_GPUVertexAttribute attrs[2] = {
            {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(gt3r::scene::Vertex, pos))},
            {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(gt3r::scene::Vertex, uv))},
        };
        for (bool cutout : {false, true}) {
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs;
            pi.fragment_shader = cutout ? fs_cut : fs;
            pi.vertex_input_state.vertex_buffer_descriptions = &vb;
            pi.vertex_input_state.num_vertex_buffers = 1;
            pi.vertex_input_state.vertex_attributes = attrs;
            pi.vertex_input_state.num_vertex_attributes = 2;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
            // Steep faces' depths pushed away from the sun (the receivers' normal offset does the rest).
            pi.rasterizer_state.enable_depth_bias = true;
            pi.rasterizer_state.depth_bias_slope_factor = 1.5f;
            pi.depth_stencil_state.enable_depth_test = true;
            pi.depth_stencil_state.enable_depth_write = true;
            pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
            pi.target_info.num_color_targets = 0;
            pi.target_info.has_depth_stencil_target = true;
            pi.target_info.depth_stencil_format = shadow_format_;
            SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(device, &pi);
            if (!p) LOG_WARN("forward renderer: shadow pipeline: %s", SDL_GetError());
            (cutout ? shadow_cutout_ : shadow_opaque_) = p;
        }
    }
    for (SDL_GPUShader* sh : {vs, fs, fs_cut})
        if (sh) SDL_ReleaseGPUShader(device, sh);
    if (!shadow_opaque_ || !shadow_cutout_) { // drawn without shadows
        for (SDL_GPUGraphicsPipeline** p : {&shadow_opaque_, &shadow_cutout_})
            if (*p) SDL_ReleaseGPUGraphicsPipeline(device, *p), *p = nullptr;
    }
}

void ForwardRenderer::world_changed(const gr::Vec3& lo, const gr::Vec3& hi) {
    // The lights on the ground's heights, for the levels it falls within.
    for (int level = 0; level < ground_made_levels_ && level < 6; ++level) {
        const float half = ground_half_ * float(1 << level);
        if (hi.x >= ground_at_[level][0] - half && lo.x <= ground_at_[level][0] + half && hi.z >= ground_at_[level][1] - half &&
            lo.z <= ground_at_[level][1] + half)
            ground_drawn_[level] = false;
    }
    // The puddles' map, where it falls within it.
    const float half = 0.5f * kPuddleTexels * kPuddleTexel;
    if (hi.x >= puddle_at_[0] - half && lo.x <= puddle_at_[0] + half && hi.z >= puddle_at_[1] - half && lo.z <= puddle_at_[1] + half)
        puddle_drawn_ = false;
    const gr::Vec3 e = shadow_frame_.eye;
    const float dx = std::max({lo.x - e.x, 0.0f, e.x - hi.x}), dy = std::max({lo.y - e.y, 0.0f, e.y - hi.y}),
                dz = std::max({lo.z - e.z, 0.0f, e.z - hi.z});
    const float away = std::sqrt(dx * dx + dy * dy + dz * dz);
    // A cascade's square reaches its distance and a quarter of it past the eyes' cell, its casters kCasterReach above.
    for (int i = 0; i < 3; ++i)
        if (away < shadow_options_.distance[i] * 1.5f + kCasterReach) shadow_frame_.turns.stale(i);
}

void ForwardRenderer::draw_shadows(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views, const Lighting& light,
                                   Stats* stats) {
    shadow_reach_ = views.reach();
    shadow_frame_.moving = shadow_frame_.travelling = -1;
    const float sunlight = light.sun_strength * std::max(light.sun_color.x, std::max(light.sun_color.y, light.sun_color.z));
    const bool moonlit = gr::dot(light.sky.glow, light.sky.glow) > 0;
    if (!shadows() || (shadow_options_.skip_dark && sunlight <= 0) || (moonlit && !shadow_options_.moon)) {
        // (The track's cascades drawn before are kept: they hold for their cells and the sun they were drawn for.)
        shadow_frame_.cascades = 0;
        return;
    }
    const int size = shadow_options_.size;
    const gr::Vec3 eye = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const gr::Vec3 l = gr::normalize(light.sun);
    const gr::Vec3 right = gr::normalize(gr::cross(std::fabs(l.y) > 0.99f ? gr::Vec3{0, 0, 1} : gr::Vec3{0, 1, 0}, l));
    const gr::Vec3 up = gr::cross(l, right);
    // The map's matrix for a box: across it `right` and `up`, its depth along -l.
    auto matrix = [&](const ShadowBox& b) {
        gr::Mat4 m;
        m.m.fill(0);
        const gr::Vec3 rows[3] = {b.right * (1.0f / b.half), b.up * (1.0f / b.half), b.l * (-1.0f / b.range)};
        const float offsets[3] = {-b.cx / b.half, -b.cy / b.half, b.top / b.range};
        for (int r = 0; r < 3; ++r) m.at(r, 0) = rows[r].x, m.at(r, 1) = rows[r].y, m.at(r, 2) = rows[r].z, m.at(r, 3) = offsets[r];
        m.at(3, 3) = 1;
        return m;
    };
    // The track's cascades: a square put a little ahead of the eyes, its half-size the reach and a step (a quarter of it), so the
    // eyes' whole reach stays inside while they are within a step of its middle. Drawn when they have gone most of that or
    // the sun has turned enough to see, at most one a frame once all are drawn (ShadowTurns): until it is, the eyes are
    // still about its reach from its old square's edge, and a point outside it takes the next cascade. Each in the basis of
    // the sun it was drawn for.
    const unsigned due = shadow_frame_.turns.due(eye, l, shadow_options_.distance, shadow_options_.cascades);
    for (int i = 0; i < shadow_options_.cascades; ++i) {
        if (!(due >> i & 1)) continue;
        const ShadowTurns::Cascade& c = shadow_frame_.turns.at(i);
        const float reach = shadow_options_.distance[i], step = reach * 0.25f;
        // (Put ahead of the eyes on whole texels, so what stands still keeps its shadow's edges from one to the next.)
        const float texel = 2.0f * (reach + step) / float(size);
        const auto on_texel = [&](float at) { return c.led ? std::floor(at / texel + 0.5f) * texel : at; };
        ShadowBox b{c.right, c.up, c.sun, on_texel(c.middle[0]), on_texel(c.middle[1]), reach + step, 0, 0};
        b.top = c.middle[2] + b.half + kCasterReach;
        b.range = 2.0f * b.half + kCasterReach;
        shadow_frame_.view_proj[i] = matrix(b);
        shadow_frame_.texel[i] = 2.0f * b.half / float(size);
        draw_shadow_layer(cmd, items, i, b, eye, Of::Track, stats);
        if (stats) ++stats->shadow_cascades;
    }
    shadow_frame_.cascades = shadow_options_.cascades;
    shadow_frame_.eye = eye;
    // The travelling items: a square around the eyes, its middle on whole texels, while one of them is in its reach.
    if (const float reach = shadow_options_.travelling; reach > 0) {
        const bool any = std::any_of(items.begin(), items.end(), [&](const Item& item) {
            return kind_of(item) == Of::Travelling && item.casts != Item::Casts::Never && item.casting(shadow_options_.light) &&
                   gr::length(item.placement.transform_point({0, 0, 0}) - eye) < reach + 10.0f;
        });
        if (any) {
            ShadowBox b{right, up, l, 0, 0, reach, 0, 0};
            const float texel = 2.0f * reach / float(size);
            b.cx = std::floor(gr::dot(eye, right) / texel) * texel, b.cy = std::floor(gr::dot(eye, up) / texel) * texel;
            b.top = gr::dot(eye, l) + reach + 5.0f;
            b.range = 2.0f * reach + 10.0f;
            const int layer = shadow_options_.cascades + 1;
            shadow_frame_.view_proj[layer] = matrix(b);
            shadow_frame_.texel[layer] = texel;
            draw_shadow_layer(cmd, items, layer, b, eye, Of::Travelling, stats);
            shadow_frame_.travelling = layer;
        }
    }
    // The moving items: a square across the sun's direction holding them as the sun sees them, whatever way they face (a
    // caster's shadow falls at its own place in the map however far it falls; only the depths reach on to the ground).
    // Their points: each model's box's corners (or its meshes' spheres' extremes where it has none). The square's
    // half-size comes from their radius about their middle across the ground and their half-height, each rounded up to
    // 5 cm, so the map's texel holds still as they turn and ride; its middle on whole texels from frame to frame. Items
    // that cast nothing (a car's ambient shadows) are not among them.
    std::vector<gr::Vec3> points;
    for (const Item& item : items) {
        if (!item.moves || item.hidden || item.mirrors_only || item.casts == Item::Casts::Never || !item.model || !item.model->valid())
            continue;
        const gr::Vec3 lo = item.box_lo, hi = item.box_hi;
        if (lo.x <= hi.x && lo.y <= hi.y && lo.z <= hi.z) {
            for (int k = 0; k < 8; ++k)
                points.push_back(item.placement.transform_point({k & 1 ? hi.x : lo.x, k & 2 ? hi.y : lo.y, k & 4 ? hi.z : lo.z}));
            continue;
        }
        for (const gr::GpuModel::MeshInfo& mesh : item.model->meshes()) {
            if (mesh.lod != 0) continue;
            const gr::Vec3 c = (item.placement * mesh.transform).transform_point(mesh.center);
            for (int k = 0; k < 6; ++k) {
                gr::Vec3 d{0, 0, 0};
                (k < 2 ? d.x : k < 4 ? d.y : d.z) = k % 2 ? mesh.radius : -mesh.radius;
                points.push_back(c + d);
            }
        }
    }
    if (points.empty()) return;
    gr::Vec3 lo = points[0], hi = points[0];
    for (const gr::Vec3& p : points)
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    const gr::Vec3 centre = (lo + hi) * 0.5f;
    float across = 0, height = 0; // the radius across the ground, the half-height
    for (const gr::Vec3& p : points)
        across = std::max(across, std::hypot(p.x - centre.x, p.z - centre.z)), height = std::max(height, std::fabs(p.y - centre.y));
    auto up5cm = [](float x) { return std::ceil(x * 20.0f) / 20.0f; };
    across = up5cm(across), height = up5cm(height);
    const float rise = std::fabs(l.y), lean = std::sqrt(std::max(1.0f - l.y * l.y, 0.0f));
    const float radius = gr::length(hi - lo) * 0.5f;
    const float spread = std::min(radius * lean / std::max(rise, 0.2f), 3.0f * radius);
    ShadowBox b{right, up, l, 0, 0, std::max(across, across * rise + height * lean), 0, 0};
    const float texel = 2.0f * b.half / float(size);
    b.cx = std::floor(gr::dot(centre, right) / texel) * texel, b.cy = std::floor(gr::dot(centre, up) / texel) * texel;
    b.top = gr::dot(centre, l) + radius + 1.0f;
    b.range = 2.0f * (radius + spread) + 2.0f;
    const int layer = shadow_options_.cascades;
    shadow_frame_.view_proj[layer] = matrix(b);
    shadow_frame_.texel[layer] = texel;
    draw_shadow_layer(cmd, items, layer, b, eye, Of::Moving, stats);
    shadow_frame_.moving = layer;
}

void ForwardRenderer::draw_shadow_layer(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, int layer, const ShadowBox& b,
                                        const gr::Vec3& eye, Of of, Stats* stats) {
    gr::Mat4 m = shadow_frame_.view_proj[layer];
    SDL_GPUDepthStencilTargetInfo dt{};
    dt.texture = shadow_texture_;
    dt.layer = Uint8(layer);
    dt.clear_depth = 1;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    dt.store_op = SDL_GPU_STOREOP_STORE;
    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, nullptr, 0, &dt);
    if (!pass) {
        LOG_WARN("forward renderer: shadow pass: %s", SDL_GetError());
        return;
    }
    for (bool cutout : {false, true}) {
        SDL_BindGPUGraphicsPipeline(pass, cutout ? shadow_cutout_ : shadow_opaque_);
        for (const Item& item : items) {
            if (kind_of(item) != of || !item.casting(shadow_options_.light) || item.mirrors_only || !item.model || !item.model->valid()) continue;
            const SDL_GPUBufferBinding vbuf{item.model->vertex_buffer(), 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
            const SDL_GPUBufferBinding ibuf{item.model->index_buffer(), 0};
            SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            const auto& meshes = item.model->meshes();
            const auto& textures = item.model->textures();
            for (size_t mi = 0; mi < meshes.size(); ++mi) {
                const gr::GpuModel::MeshInfo& mesh = meshes[mi];
                const bool stand_in = mesh.lod == kShadowMeshLod && shadow_options_.light;
                if ((mesh.lod != 0 && !stand_in) || !item.has(mi)) continue;
                const MeshSurface* surface = item.surfaces && mi < item.surfaces->size() ? &(*item.surfaces)[mi] : nullptr;
                if (surface && (!surface->casts_shadows || left_out(surface) || (surface->in_shadow_mesh && shadow_options_.light))) continue;
                bool any = false;
                for (const gt3r::scene::Primitive& p : mesh.primitives)
                    any = any || (!(p.flags & gt3r::scene::kAlphaBlend) && ((p.flags & gt3r::scene::kAlphaTest) != 0) == cutout);
                if (!any) continue;
                const gr::Mat4 world = item.placement * mesh.transform;
                const gr::Vec3 c = world.transform_point(mesh.center);
                const float x = std::fabs(gr::dot(c, b.right) - b.cx), y = std::fabs(gr::dot(c, b.up) - b.cy), z = b.top - gr::dot(c, b.l);
                // A mesh drawn only at some distances: cast while the eyes, anywhere in the map's square, may see it.
                const bool in_range = in_reach(shadow_reach_, world, mesh.center, surface, eye, b.half);
                if (!in_range || x > b.half + mesh.radius || y > b.half + mesh.radius || z < -mesh.radius || z > b.range + mesh.radius) {
                    if (stats && !cutout) ++stats->shadow_culled;
                    continue;
                }
                ShadowVertexUniforms vu{};
                for (int k = 0; k < 16; ++k) vu.light_vp[k] = m.m[size_t(k)], vu.model[k] = world.m[size_t(k)];
                SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
                for (const gt3r::scene::Primitive& p : mesh.primitives) {
                    if ((p.flags & gt3r::scene::kAlphaBlend) || ((p.flags & gt3r::scene::kAlphaTest) != 0) != cutout || !p.index_count)
                        continue;
                    if (cutout) {
                        const bool textured = p.texture >= 0 && size_t(p.texture) < textures.size() && textures[size_t(p.texture)].texture;
                        const gr::GpuModel::TextureInfo* t = textured ? &textures[size_t(p.texture)] : nullptr;
                        const SDL_GPUTextureSamplerBinding tb{t ? t->texture : ctx_.white_texture(),
                                                              ctx_.sampler(t && t->clamp_u, t && t->clamp_v, t && t->no_mips)};
                        SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
                        const float own = surface && surface->shadow_ref >= 0 ? surface->shadow_ref : p.alpha_ref;
                        const float ref[4] = {own >= 0 ? own : 0.5f, 0, 0, 0};
                        SDL_PushGPUFragmentUniformData(cmd, 0, ref, sizeof(ref));
                    }
                    SDL_DrawGPUIndexedPrimitives(pass, p.index_count, 1, mesh.index_offset + p.first_index, mesh.vertex_offset, 0);
                    if (stats) ++stats->shadow_draws, stats->shadow_triangles += p.index_count / 3;
                    tally_.add(Tally::Shadows, item, p.index_count / 3);
                }
            }
        }
    }
    SDL_EndGPURenderPass(pass);
}

void ForwardRenderer::draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const std::vector<Item>& items, const Views& views,
                           const Lighting& light, Stats* stats) {
    if (!valid()) return;
    moon_shadows_ = gr::dot(light.sky.glow, light.sky.glow) > 0;
    const int nviews = views.count > 1 ? 2 : 1;
    const Planes planes[2] = {Planes(views.view_proj[0]), Planes(views.view_proj[nviews - 1])};
    const gr::Vec3 centre = nviews > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    for (auto& q : queue_) q.clear();
    for (const Item& item : items) {
        if (!item.model || !item.model->valid() || item.mirrors_only) continue;
        for (const gr::GpuModel::MeshInfo& mesh : item.model->meshes()) {
            if (mesh.lod != 0 || !item.drawn(size_t(&mesh - item.model->meshes().data()))) continue;
            const gr::Mat4 world = item.placement * mesh.transform;
            const gr::Vec3 c = world.transform_point(mesh.center);
            const MeshSurface* surface = surface_of(item, &mesh);
            if (left_out(surface) || !in_reach(views.reach(), world, mesh.center, surface, centre)) {
                if (stats) ++stats->culled;
                continue;
            }
            bool visible = false;
            for (int v = 0; v < nviews && !visible; ++v) visible = !planes[v].sphere_outside(c, mesh.radius);
            if (!visible) {
                if (stats) ++stats->culled;
                continue;
            }
            bool has[3] = {};
            for (const gt3r::scene::Primitive& p : mesh.primitives)
                has[(p.flags & gt3r::scene::kAlphaBlend) ? Blended : (p.flags & gt3r::scene::kAlphaTest) ? Cutout : Opaque] = true;
            // The distance to the mesh's nearest point (its sphere's), for the order.
            const int mi = int(&mesh - item.model->meshes().data());
            const Queued q{&item, &mesh, world, std::max(gr::length(c - centre) - mesh.radius, 0.0f), mi, order_of(surface_of(item, &mesh), size_t(&item - items.data()), mi)};
            for (int k = 0; k < 3; ++k) {
                if (!has[k]) continue;
                if (k == Blended || queue_[k].empty() || !joins(queue_[k].back(), q)) {
                    queue_[k].push_back(q);
                    continue;
                }
                // Drawn with the last: their sphere about both, the distance to its nearest point.
                Queued& last = queue_[k].back();
                const gr::Vec3 a = last.centre(), b = world.transform_point(mesh.center);
                const float ra = last.radius(), rb = mesh.radius, d = gr::length(b - a);
                if (d + rb > ra) {
                    const float r = 0.5f * (d + ra + rb);
                    last.run_centre = d > 0 ? a + (b - a) * ((r - ra) / d) : a, last.run_radius = r;
                } else {
                    last.run_centre = a, last.run_radius = ra;
                }
                if (!last.run_count) last.run_count = last.mesh->primitives[0].index_count;
                last.run_count += mesh.primitives[0].index_count, last.run_last = mi;
                last.distance = std::min(last.distance, q.distance);
            }
        }
    }
    std::sort(queue_[Opaque].begin(), queue_[Opaque].end());
    std::sort(queue_[Cutout].begin(), queue_[Cutout].end());
    // Farthest first; where they tie (the eyes inside both: sheets over the ground, the groove's), in order: the later on
    // top. (The game's order there is not measured: docs/STREAMING.md.)
    std::sort(queue_[Blended].begin(), queue_[Blended].end(),
              [](const Queued& a, const Queued& b) { return a.distance != b.distance ? a.distance > b.distance : a.order < b.order; });
    push_shadow_uniforms(cmd, views, false, true);
    // (In u_mirror's place, the puddles' map: the mirrors bind their pictures there for themselves, draw_mesh.)
    const SDL_GPUTextureSamplerBinding bound_maps[3] = {
        {shadow_texture_, shadow_sampler_},
        {reflection_ready() ? reflection_texture_ : reflection_blank_, reflection_levels_},
        {puddles_ready_ ? puddle_map_ : mirror_blank_, puddles_ready_ ? puddle_sampler_ : reflection_sampler_}};
    // The shader leaving out the lights' code the pass does not run (forward.frag), where it was made.
    const EyePipelines* eyes = &eye_pipelines_[TileLights];
    const EyeLights form = lights_grid_[3] <= 0 ? NoLights : lights_draw_ > 0 && !grid_.tiles.empty() ? DrawLights : low_lights_for(views) ? (low_top_on_ ? LowTopLights : LowLights) : TileLights;
    const EyePipelines& chosen = eye_pipelines_[form];
    if (chosen.opaque && chosen.cutout && chosen.blended) eyes = &chosen;
    drawing_by_draw_ = eyes == &eye_pipelines_[DrawLights];
    // The moving items (the cars) from their draws' own lists where the rest take the lights at low resolution
    // (set_lights_car): that pipeline bound for them alone, the low one's shader without their loop.
    const EyePipelines& by_draw = eye_pipelines_[DrawLights];
    const bool cars = lights_car_ > 0 && (form == LowLights || form == LowTopLights) && eyes == &chosen && !grid_.tiles.empty() &&
                      by_draw.opaque && by_draw.cutout && by_draw.blended;
    // The meshes no light reaches without the lights' code (set_lights_cull_draws), in a round of their own before the
    // rest of their kind (one change of pipeline a kind; the blended keep their order and the lights: glass takes those
    // of what is behind it).
    const EyePipelines& unlit = eye_pipelines_[NoLights];
    const bool cull = lights_cull_draws_ && !cars && form == LowLights && eyes == &chosen && !grid_.tiles.empty() && unlit.opaque &&
                      unlit.cutout && unlit.cutout_marked;
    unlit_draws_ = lit_draws_ = 0;
    if (cull)
        for (Kind kind : {Opaque, Cutout}) {
            for (Queued& q : queue_[kind]) {
                q.lit = lit_by_grid(q.centre(), q.radius());
                ++(q.lit ? lit_draws_ : unlit_draws_);
            }
            std::stable_partition(queue_[kind].begin(), queue_[kind].end(), [](const Queued& q) { return !q.lit; });
        }
    // The cars' meshes first (set_cars_first), the opaque and cut-out ones: the nearest of all from the seat, so what
    // they cover is not shaded; and in their own form (car_form) the pipeline then changes once or twice a kind (the
    // nearest still first within each). The blended keep their order and change as they go.
    for (Kind kind : {Opaque, Cutout})
        if (cars_first_ || light.car_glints || light.car_wetness > 0)
            std::stable_partition(queue_[kind].begin(), queue_[kind].end(), [](const Queued& q) { return q.item->moves || q.item->travels; });
    // The lights at low resolution's lean forms (set_low_forms): the meshes on the ground in theirs, after the rest of
    // their kind (one change of pipeline a kind, and what stands on the ground covers it first).
    const bool lean = low_forms_ && form == LowLights && eyes == &chosen && chosen.ground.made(false);
    const auto grounded = [&](const Queued& q) {
        const MeshSurface* s = surface_of(*q.item, q.mesh);
        return lean && s && s->ground_lit && !q.item->moves && !q.item->travels;
    };
    if (lean)
        for (Kind kind : {Opaque, Cutout})
            std::stable_partition(queue_[kind].begin(), queue_[kind].end(), [&](const Queued& q) { return !grounded(q); });
    for (Kind kind : {Opaque, Cutout, Blended}) {
        if (kind == Blended) {
            draw_sky(cmd, pass, views, light, sky_, Eyes); // (its uniforms are slot 0's: each mesh pushes its own)
            draw_bolt(cmd, pass, views, light);            // (and the bolt's)
            draw_rain(cmd, pass, views, light);            // (so are the rain's)
        }
        const bool marked = mark_moving_ && eyes->cutout_marked && eyes->blended_marked;
        const EyePipelines* now = eyes; // (the set bound)
        const auto bind = [&](const EyePipelines* p) {
            now = p;
            // The cars' form, else LowLights' whole form (set_low_forms false) or the ground's, else the set's own.
            const EyePipelines::Five* f = car_form_bound_ && p->car.made(marked) ? &p->car
                                          : !low_forms_ && p->whole.made(marked)   ? &p->whole
                                          : ground_bound_ && p->ground.made(marked) ? &p->ground
                                                                                    : nullptr;
            SDL_BindGPUGraphicsPipeline(pass, kind == Opaque ? (rippling_bound_ ? p->rippling : f ? f->opaque : p->opaque)
                                              : kind == Cutout ? (marked ? (f ? f->cutout_marked : p->cutout_marked) : f ? f->cutout : p->cutout)
                                                               : (marked ? (f ? f->blended_marked : p->blended_marked) : f ? f->blended : p->blended));
            SDL_BindGPUFragmentSamplers(pass, 6, bound_maps, 3);
            slot8_mirror_ = false;
            bind_lights_low(pass, true);
            SDL_BindGPUFragmentStorageBuffers(pass, 0, light_buffers_, 2);
        };
        rippling_bound_ = car_form_bound_ = ground_bound_ = false;
        bind(eyes);
        bool car_bound = false;
        const gr::GpuModel* bound = nullptr; // (rebinding after a pipeline change keeps the buffers' state obvious)
        for (const Queued& q : queue_[kind]) {
            // A car's mesh in the cars' form (car_form), the rest not: bound as the queue goes in and out of them.
            bool rebind = car_form(q, light) != car_form_bound_;
            if (rebind) car_form_bound_ = !car_form_bound_, rippling_bound_ = false;
            if (cars && q.item->moves != car_bound) {
                car_bound = q.item->moves, drawing_by_draw_ = form_by_draw_car_ = car_bound;
                rippling_bound_ = rebind = false;
                bind(car_bound ? &by_draw : eyes);
            }
            if (cull && kind != Blended && (q.lit ? now != eyes : now != &unlit)) {
                rippling_bound_ = rebind = false;
                bind(q.lit ? eyes : &unlit);
            }
            // A mesh on the ground in its form, the rest not (lean): bound as the queue goes in and out of them.
            if (const bool g = grounded(q); lean && g != ground_bound_) ground_bound_ = g, rippling_bound_ = false, rebind = true;
            if (rebind) bind(now);
            // A wet road with the rain landing on it: its own shader, bound as the queue goes in and out of them.
            if (kind == Opaque && !car_bound && now->rippling) {
                if (const bool r = rippling(q, light); r != rippling_bound_) {
                    rippling_bound_ = r;
                    bind(now);
                }
            }
            if (q.item->model != bound) {
                bound = q.item->model;
                const SDL_GPUBufferBinding vbuf{bound->vertex_buffer(), 0};
                SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
                const SDL_GPUBufferBinding ibuf{bound->index_buffer(), 0};
                SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            }
            draw_mesh(cmd, pass, q, kind, views, light, stats);
            if (kind == Blended && windscreen_ && light.windscreen && light.windscreen->on) {
                const MeshSurface* s = surface_of(*q.item, q.mesh);
                if (s && s->windscreen) {
                    draw_windscreen(cmd, pass, q, views, light);
                    bind(now); // (the buffers stay bound)
                }
            }
        }
        if (car_bound) drawing_by_draw_ = form_by_draw_car_ = false;
        rippling_bound_ = car_form_bound_ = ground_bound_ = false;
    }
    drawing_by_draw_ = false;
}

bool ForwardRenderer::joins(const Queued& last, const Queued& q) const {
    if (!join_draws_ || last.item != q.item || q.item->moves || q.item->travels || q.item->glow) return false;
    const auto& meshes = q.item->model->meshes();
    const int end = last.run_last >= 0 ? last.run_last : last.index;
    if (q.index != end + 1) return false;
    if (last.mesh->primitives.size() != 1 || q.mesh->primitives.size() != 1) return false;
    const gr::GpuModel::MeshInfo& before = meshes[size_t(end)];
    if (!before.joins(*q.mesh)) return false;
    if (!std::equal(std::begin(last.world.m), std::end(last.world.m), std::begin(q.world.m))) return false;
    const gt3r::scene::Primitive &a = last.mesh->primitives[0], &b = q.mesh->primitives[0];
    const gt3r::scene::Material &ma = a.material, &mb = b.material;
    const auto same3 = [](const float* x, const float* y) { return x[0] == y[0] && x[1] == y[1] && x[2] == y[2]; };
    if (a.texture != b.texture || a.flags != b.flags || a.alpha_ref != b.alpha_ref || ma.valid != mb.valid || ma.shininess != mb.shininess ||
        !same3(ma.ambient, mb.ambient) || !same3(ma.diffuse, mb.diffuse) || !same3(ma.specular, mb.specular) || !same3(ma.emission, mb.emission))
        return false;
    const std::vector<MeshSurface>* s = q.item->surfaces;
    const MeshSurface* sa = s && size_t(last.index) < s->size() ? &(*s)[size_t(last.index)] : nullptr;
    const MeshSurface* sb = s && size_t(q.index) < s->size() ? &(*s)[size_t(q.index)] : nullptr;
    return sa && sb ? same_look(*sa, *sb) : sa == sb;
}

bool ForwardRenderer::rippling(const Queued& q, const Lighting& light) const {
    if (light.landing.at_once <= 0 || light.landing.life <= 0 || !puddles_ready_ || (light.wetness <= 0 && light.water <= 0)) return false;
    if (q.item->moves || q.item->travels) return false;
    const MeshSurface* s = surface_of(*q.item, q.mesh);
    return s && s->wet == MeshSurface::Wet::Road;
}

bool ForwardRenderer::low_lights_for(const Views& views) const {
    return lights_low_on_ && low_layers_ == std::max(views.count, 1) && low_drawn_w_ > 0 && low_drawn_h_ > 0;
}

void ForwardRenderer::push_shadow_uniforms(SDL_GPUCommandBuffer* cmd, const Views& views, bool none, bool eyes, int most_lights) {
    ShadowUniforms su{};
    if (eyes && ground_ready_ && low_lights_for(views)) {
        // A level from where it reaches on every side of the eyes (its middle up to a sixteenth of its side off them).
        su.ground[0] = float(ground_levels_), su.ground[1] = 1.0f / (0.875f * ground_half_), su.ground[2] = ground_eye_[0], su.ground[3] = ground_eye_[1];
        for (int level = 0; level < std::min(ground_levels_, 6); ++level) {
            const float half = ground_half_ * float(1 << level);
            su.ground_level[level][0] = ground_corner_[level][0], su.ground_level[level][1] = ground_corner_[level][1];
            su.ground_level[level][2] = 0.5f / half, su.ground_level[level][3] = ground_bottom_[level];
        }
        su.ground_more[0] = ground_test_, su.ground_more[1] = 200.0f, su.ground_more[2] = ground_rows_, su.ground_more[3] = ground_show_ ? 1.0f : 0.0f;
    }
    su.low_take[1] = float(std::max(most_lights, 0)); // (with low_take[0] 0; replaced below where it is 1)
    if (reflection_steady_ && reflection_ready() && reflection_options_.proxy > 0) {
        for (int f = 0; f < 6; ++f) {
            const gr::Vec3 d = reflection_centre_ - reflection_face_at_[f];
            su.cube_at[f][0] = d.x, su.cube_at[f][1] = d.y, su.cube_at[f][2] = d.z;
        }
        su.cube_at[0][3] = reflection_options_.proxy;
    }
    // The lights at low resolution: in the eyes' pass, when drawn for as many views as it has.
    su.low_take[3] = moon_shadows_ ? 1.0f : 0.0f;
    if (eyes && low_lights_for(views)) {
        su.low[0] = 1.0f / float(low_drawn_w_), su.low[1] = 1.0f / float(low_drawn_h_), su.low[2] = float(low_tex_w_), su.low[3] = float(low_tex_h_);
        su.low_take[0] = 1, su.low_take[1] = 1.5f * std::max(float(low_drawn_w_) / float(low_tex_w_), float(low_drawn_h_) / float(low_tex_h_));
    }
    for (int v = 0; v < 2; ++v) {
        const gr::Vec3& e = views.eye[views.count > 1 ? v : 0];
        su.eye[v][0] = e.x, su.eye[v][1] = e.y, su.eye[v][2] = e.z, su.eye[v][3] = 1;
    }
    for (int i = 0; i < 5; ++i)
        for (int k = 0; k < 16; ++k) su.view_proj[i][k] = shadow_frame_.view_proj[i].m[size_t(k)];
    for (int i = 0; i < 4; ++i) su.texel[i] = shadow_frame_.texel[i];
    const float reach = shadow_options_.distance[std::max(shadow_options_.cascades, 1) - 1];
    su.shadow[0] = float(shadow_frame_.cascades);
    su.shadow[1] = 1.0f / float(std::max(shadow_options_.size, 1));
    su.shadow[2] = reach * 0.85f, su.shadow[3] = reach;
    su.moving[0] = float(shadow_frame_.moving);
    su.travelling[0] = float(shadow_frame_.travelling);
    su.travelling[1] = shadow_frame_.travelling >= 0 ? shadow_frame_.texel[shadow_frame_.travelling] : 0;
    su.travelling[2] = shadow_options_.travelling * 0.8f, su.travelling[3] = shadow_options_.travelling;
    if (none) su.shadow[0] = 0, su.moving[0] = su.travelling[0] = -1;
    SDL_PushGPUFragmentUniformData(cmd, 1, &su, sizeof(su));
    const float no_mirror[2][16] = {};
    SDL_PushGPUFragmentUniformData(cmd, 2, no_mirror, sizeof(no_mirror));
}

void ForwardRenderer::draw_reflection(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views,
                                      const Lighting& light, Stats* stats) {
    if (!reflection_texture_) return;
    moon_shadows_ = gr::dot(light.sky.glow, light.sky.glow) > 0;
    reflection_steady_ = light.steady_reflections;
    // (Logged as it changes: whether the reflection is looked up as from where the car is now, and why not.)
    if (const int state = !reflection_steady_ ? 0 : reflection_options_.proxy <= 0 ? 1 : !reflection_ready() ? 2 : 3; state != reflection_said_) {
        static const char* const kSaid[] = {"as drawn (steady reflections off)", "as drawn (no proxy sphere)", "as drawn until its six faces are",
                                            "as from where the car is now"};
        LOG_INFO("reflection: looked up %s (%d faces a frame, %.0f m)", kSaid[state], reflection_options_.faces, double(reflection_options_.proxy));
        reflection_said_ = state;
    }
    // From the middle of the moving items' boxes (else the eyes'), taken again as each round of the six faces begins, or
    // each frame when looked up as from where the car is now (each face remembering its own; ReflectionOptions::proxy);
    // not those that cast nothing (a car's ambient shadows, on the ground).
    if (reflection_next_ == 0 || (reflection_steady_ && reflection_options_.proxy > 0)) {
        gr::Vec3 sum{0, 0, 0};
        int n = 0;
        for (const Item& item : items) {
            if (!item.moves || item.hidden || item.casts == Item::Casts::Never || !item.model || !item.model->valid()) continue;
            const gr::Vec3 lo = item.box_lo, hi = item.box_hi;
            sum = sum + item.placement.transform_point(lo.x <= hi.x ? (lo + hi) * 0.5f : gr::Vec3{0, 0, 0}), ++n;
        }
        reflection_centre_ = n ? sum * (1.0f / float(n)) : views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    }
    const gr::Vec3 c = reflection_centre_;
    // Each face drawn as cube_face() makes it: mirrored, so the pipelines' winding turns (`mirrored`).
    constexpr float kNear = 0.05f;
    const int faces = reflection_ready() ? std::clamp(reflection_options_.faces, 1, 6) : 6;
    for (int n = 0; n < faces; ++n) {
        const int f = reflection_next_;
        reflection_next_ = (reflection_next_ + 1) % 6;
        reflection_faces_ = std::min(reflection_faces_ + 1, 6);
        const gr::Mat4 vp = cube_face(f, c, kNear);
        reflection_face_at_[f] = c;
        Views face;
        face.view_proj[0] = face.view_proj[1] = vp;
        face.eye[0] = face.eye[1] = c;
        face.count = 1;
        // What it sees: the items that do not move, opaque and alpha-tested, each covering two texels or more (its
        // sphere's radius over its distance; a texel spans about 1.6 / size of a radian), within their draw distances.
        const Planes planes(vp);
        const float least = 1.6f / float(reflection_options_.size);
        for (auto& q : queue_) q.clear();
        for (const Item& item : items) {
            if (item.moves || item.travels || !item.model || !item.model->valid()) continue;
            for (const gr::GpuModel::MeshInfo& mesh : item.model->meshes()) {
                if (mesh.lod != 0 || !item.drawn(size_t(&mesh - item.model->meshes().data()))) continue;
                const gr::Mat4 world = item.placement * mesh.transform;
                const gr::Vec3 at = world.transform_point(mesh.center);
                const float far = gr::length(at - c);
                const MeshSurface* surface = surface_of(item, &mesh);
                if (left_out(surface) || (surface && !surface->drawn_at(gr::length(lod_point(world, mesh, surface) - c))) || mesh.radius < least * far || planes.sphere_outside(at, mesh.radius)) continue;
                bool has[2] = {};
                for (const gt3r::scene::Primitive& p : mesh.primitives)
                    if (!(p.flags & gt3r::scene::kAlphaBlend)) has[(p.flags & gt3r::scene::kAlphaTest) ? 1 : 0] = true;
                const int mi = int(&mesh - item.model->meshes().data());
                const Queued q{&item, &mesh, world, std::max(far - mesh.radius, 0.0f), mi, order_of(surface_of(item, &mesh), size_t(&item - items.data()), mi)};
                for (int k = 0; k < 2; ++k)
                    if (has[k]) queue_[k].push_back(q);
            }
        }
        SDL_GPUColorTargetInfo ct{};
        ct.texture = reflection_texture_;
        ct.layer_or_depth_plane = Uint32(f);
        ct.load_op = SDL_GPU_LOADOP_CLEAR; // (the sky covers what no mesh does)
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPUDepthStencilTargetInfo dt{};
        dt.texture = reflection_depth_;
        dt.clear_depth = 0; // reversed depth
        dt.load_op = SDL_GPU_LOADOP_CLEAR;
        dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
        dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
        if (!pass) {
            LOG_WARN("forward renderer: reflection pass: %s", SDL_GetError());
            return;
        }
        push_shadow_uniforms(cmd, face);
        int draws = 0;
        long long triangles = 0;
        draw_queued(cmd, pass, reflection_pipeline_, face, light, Cube, &draws, &triangles);
        if (stats) stats->reflection_draws += draws, stats->reflection_triangles += triangles;
        draw_sky(cmd, pass, face, light, reflection_pipeline_[2], Cube);
        SDL_EndGPURenderPass(pass);
    }
    SDL_GenerateMipmapsForGPUTexture(cmd, reflection_texture_); // (each face's own levels: blurred as a material's gloss asks)
}

void ForwardRenderer::draw_queued(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, SDL_GPUGraphicsPipeline* const pipelines[2],
                                  const Views& views, const Lighting& light, Into into, int* draws, long long* triangles) {
    const SDL_GPUTextureSamplerBinding bound_maps[3] = {
        {shadow_texture_, shadow_sampler_}, {reflection_blank_, reflection_sampler_}, {mirror_blank_, reflection_sampler_}};
    for (int k = 0; k < 2; ++k) {
        std::sort(queue_[k].begin(), queue_[k].end());
        SDL_BindGPUGraphicsPipeline(pass, pipelines[k]);
        SDL_BindGPUFragmentSamplers(pass, 6, bound_maps, 3);
        bind_lights_low(pass, false);
        SDL_BindGPUFragmentStorageBuffers(pass, 0, light_buffers_, 2);
        const gr::GpuModel* bound = nullptr;
        for (const Queued& q : queue_[k]) {
            if (q.item->model != bound) {
                bound = q.item->model;
                const SDL_GPUBufferBinding vbuf{bound->vertex_buffer(), 0};
                SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
                const SDL_GPUBufferBinding ibuf{bound->index_buffer(), 0};
                SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            }
            Stats own;
            draw_mesh(cmd, pass, q, k == 0 ? Opaque : Cutout, views, light, &own, into);
            *draws += own.draws, *triangles += own.triangles;
        }
    }
}

void ForwardRenderer::draw_mirror(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Mirror* from, const Views& views,
                                  const Lighting& light, Stats* stats) {
    for (MirrorTarget& m : mirrors_) m.drawn = false;
    if (++mirror_frame_ == 0) mirror_frame_ = 1;
    if (!from || !mirror_drawn_with(0, 1)) return;
    const Mirror& mirror = *from;
    const int nviews = views.count > 1 ? 2 : 1;
    const bool stereo = mirror.stereo && nviews == 2;
    const int layers = stereo ? 2 : 1;
    const Planes eyes[2] = {Planes(views.view_proj[0]), Planes(views.view_proj[nviews - 1])};
    const gr::Vec3 centre = nviews > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    const float far = std::max(mirror.far, 1.0f);
    constexpr float kNear = 0.1f;
    // The mirrors in the eyes' view (a moving item's: a car's): each calls `with` (item, mesh index, its world, its
    // surface).
    auto seen_mirrors = [&](auto&& with) {
        for (const Item& item : items) {
            if (!item.moves || item.mirrors_only || !item.surfaces || !item.model || !item.model->valid()) continue;
            const auto& meshes = item.model->meshes();
            for (size_t mi = 0; mi < meshes.size() && mi < item.surfaces->size(); ++mi) {
                const MeshSurface& s = (*item.surfaces)[mi];
                if (!s.mirror || meshes[mi].lod != 0 || !item.drawn(mi)) continue;
                const gr::Mat4 world = item.placement * meshes[mi].transform;
                const gr::Vec3 c = world.transform_point(meshes[mi].center);
                if (!s.drawn_at(gr::length(c - centre))) continue;
                bool seen = false;
                for (int v = 0; v < nviews && !seen; ++v) seen = !eyes[v].sphere_outside(c, meshes[mi].radius);
                if (seen && !with(item, int(mi), world, s)) return;
            }
        }
    };
    if (!mirror.perspective) {
        bool any = false;
        seen_mirrors([&](const Item&, int, const gr::Mat4&, const MeshSurface&) { return !(any = true); });
        if (!any) return;
        const int w = mirror_options_.width, h = std::max(w / 4, 1);
        MirrorTarget* t = mirror_picture(nullptr, -1, w, h, layers, mirror);
        if (!t) return;
        const float fovy = std::clamp(mirror.fov, 1.0f, 120.0f) * 3.14159265f / 180.0f;
        const gr::Vec3 at = mirror.from.transform_point({0, 0, 0});
        const gr::Vec3 back = mirror.from.transform_point({0, 0, -1}) - at, up = mirror.from.transform_point({0, 1, 0}) - at;
        Views view;
        for (int l = 0; l < 2; ++l) {
            // From each eye (stereo), looking the same way.
            const gr::Vec3 e = stereo ? views.eye[l] : at;
            view.view_proj[l] = gr::perspective(fovy, float(w) / float(h), kNear, far) * gr::look_at(e, e + back, up);
            view.eye[l] = e;
        }
        view.count = layers;
        draw_mirror_picture(cmd, *t, items, view, mirror, false, far, fovy / float(h), light, stats);
        t->eye[0] = view.eye[0], t->eye[1] = view.eye[layers - 1];
        return;
    }
    // Each mirror: the eye (or each eye) reflected through its plane, looking through it along its normal (towards
    // the eyes' side), the view fitted to its glass; its near plane the mirror's own (what is behind it is left out).
    // Its plane is aimed as a driver sets a mirror, from the driver's eyes (`mirror.from`): the one inside (within
    // 20 cm of the car's middle) straight back, one outside back and outward by half the angle it covers from there, so
    // its inner edge looks straight back past the car's side; level. (The models' mirrors face roughly back: drawn
    // from one view straight back, nothing aims them.)
    const gr::Vec3 seat = mirror.from.transform_point({0, 0, 0});
    seen_mirrors([&](const Item& item, int mi, const gr::Mat4& world, const MeshSurface& s) {
        if (s.mirror_half_w <= 0 || s.mirror_half_h <= 0) return true;
        auto vec = [](const float* f) { return gr::Vec3{f[0], f[1], f[2]}; };
        const gr::Vec3 c = world.transform_point(vec(s.mirror_centre));
        const gr::Vec3 o = world.transform_point({0, 0, 0});
        const gr::Vec3 r = world.transform_point(vec(s.mirror_right)) - o, u = world.transform_point(vec(s.mirror_up)) - o;
        // The car's frame (its item's: x to its left, z ahead).
        const gr::Vec3 car = item.placement.transform_point({0, 0, 0});
        const gr::Vec3 left = gr::normalize(item.placement.transform_point({1, 0, 0}) - car);
        const gr::Vec3 back = gr::normalize(car - item.placement.transform_point({0, 0, 1}));
        const float across = gr::dot(c - car, left);
        const float out = std::fabs(across) < 0.2f ? 0.0f : std::atan2(s.mirror_half_w, gr::length(c - seat));
        const gr::Vec3 aim = back * std::cos(out) + left * (across < 0 ? -std::sin(out) : std::sin(out));
        const gr::Vec3 n = gr::normalize(gr::normalize(seat - c) + aim);
        const gr::Vec3 corners[4] = {c - r * s.mirror_half_w - u * s.mirror_half_h, c + r * s.mirror_half_w - u * s.mirror_half_h,
                                     c - r * s.mirror_half_w + u * s.mirror_half_h, c + r * s.mirror_half_w + u * s.mirror_half_h};
        Views view;
        float tan_w = 0, tan_h = 0;
        for (int l = 0; l < layers; ++l) {
            const gr::Vec3 e = stereo ? views.eye[l] : centre;
            const float d = gr::dot(e - c, n);
            if (d < 0.02f) return true; // the eye behind the mirror's plane: it shows its own material
            const gr::Vec3 from = e - n * (2.0f * d);
            const gr::Vec3 side = gr::normalize(gr::cross(n, u)), rise = gr::cross(side, n);
            float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
            for (const gr::Vec3& p : corners) {
                const gr::Vec3 q = p - from;
                const float z = gr::dot(q, n), x = gr::dot(q, side) / z, y = gr::dot(q, rise) / z;
                lo[0] = std::min(lo[0], x), hi[0] = std::max(hi[0], x), lo[1] = std::min(lo[1], y), hi[1] = std::max(hi[1], y);
            }
            // (The glass's corners leave the aimed plane by a little: tan from each one's own depth.)
            view.view_proj[l] = gr::frustum(lo[0], hi[0], lo[1], hi[1], d, far) * gr::look_at(from, from + n, rise);
            view.eye[l] = from;
            tan_w = std::max(tan_w, hi[0] - lo[0]), tan_h = std::max(tan_h, hi[1] - lo[1]);
        }
        if (layers == 1) view.view_proj[1] = view.view_proj[0], view.eye[1] = view.eye[0];
        view.count = layers;
        // Its picture's longer side the width, the other in proportion.
        const int big = mirror_options_.width;
        const int w = tan_w >= tan_h ? big : std::clamp(int(std::lround(float(big) * tan_w / tan_h)), 16, big);
        const int h = tan_w >= tan_h ? std::clamp(int(std::lround(float(big) * tan_h / tan_w)), 16, big) : big;
        if (MirrorTarget* t = mirror_picture(item.model, mi, w, h, layers, mirror)) {
            draw_mirror_picture(cmd, *t, items, view, mirror, true, far, tan_h / float(h), light, stats);
            for (int l = 0; l < 2; ++l) t->eye[l] = stereo ? views.eye[l] : centre;
        }
        return true;
    });
}

void ForwardRenderer::draw_mirror_picture(SDL_GPUCommandBuffer* cmd, MirrorTarget& t, const std::vector<Item>& items, const Views& view,
                                          const Mirror& mirror, bool with_moving, float far, float least, const Lighting& light, Stats* stats) {
    // What it sees: the items that do not move (and with_moving, the moving ones but what Item::mirrors_only and
    // MeshSurface::in_mirrors leave out, and the mirrors), opaque and alpha-tested, in a layer's view, each covering
    // two texels or more, within their draw distances taken three times as far (so the plainer far versions stand in,
    // and what has none drops out sooner), but the ground's own (MeshSurface::ground): no holes in it.
    constexpr float kFarther = 3.0f;
    const int layers = view.count > 1 ? 2 : 1;
    const Planes planes[2] = {Planes(view.view_proj[0]), Planes(view.view_proj[layers - 1])};
    const gr::Vec3 eye = layers > 1 ? (view.eye[0] + view.eye[1]) * 0.5f : view.eye[0];
    for (auto& q : queue_) q.clear();
    for (const Item& item : items) {
        if (!item.model || !item.model->valid() || item.hidden) continue;
        if (item.moves && (!with_moving || !item.surfaces)) continue;
        if (item.mirrors_only && !with_moving) continue;
        for (const gr::GpuModel::MeshInfo& mesh : item.model->meshes()) {
            if (mesh.lod != 0 || !item.drawn(size_t(&mesh - item.model->meshes().data()))) continue;
            const MeshSurface* surface = surface_of(item, &mesh);
            if (surface && (surface->mirror || !surface->in_mirrors || left_out(surface))) continue;
            const gr::Mat4 world = item.placement * mesh.transform;
            const gr::Vec3 at = world.transform_point(mesh.center);
            const float distance = gr::length(at - eye);
            const float lod = surface ? gr::length(lod_point(world, mesh, surface) - eye) : 0;
            if ((surface && !surface->drawn_at(surface->ground ? lod : lod * kFarther)) ||
                mesh.radius < least * distance || distance - mesh.radius > far)
                continue;
            if (planes[0].sphere_outside(at, mesh.radius) && planes[1].sphere_outside(at, mesh.radius)) continue;
            bool has[2] = {};
            for (const gt3r::scene::Primitive& p : mesh.primitives)
                if (!(p.flags & gt3r::scene::kAlphaBlend)) has[(p.flags & gt3r::scene::kAlphaTest) ? 1 : 0] = true;
            const int mi = int(&mesh - item.model->meshes().data());
            const Queued q{&item, &mesh, world, std::max(distance - mesh.radius, 0.0f), mi, order_of(surface_of(item, &mesh), size_t(&item - items.data()), mi)};
            for (int k = 0; k < 2; ++k)
                if (has[k]) queue_[k].push_back(q);
        }
    }
    // Temporal antialiasing: what stands still drawn a part of a texel off its place.
    Views jittered = view;
    float share = 1;
    if (t.temporal) {
        const TemporalOptions& o = *mirror.temporal;
        float x = 0, y = 0;
        temporal_jitter(mirror_frame_, x, y);
        const float spread = t.samples > 1 ? std::min(o.spread, 0.5f) : 1.0f; // (one sample a texel: over all of it)
        x *= spread, y *= spread;
        jittered = moved_by(view, t.width, t.height, x, y);
        TemporalOptions over = o;
        over.spread = spread;
        share = temporal_share(over, x, y);
    }
    // Both layers in one pass where the device draws both views at once; else a pass each.
    const int variant = (t.samples > 1 ? kMirrorSamples : 0) | (t.temporal ? kMirrorTemporal : 0);
    const bool multiview = layers == 2 && mirror_multiview_[variant][0] && mirror_multiview_[variant][1] && mirror_multiview_[variant][2];
    for (int l = 0; l < (multiview ? 1 : layers); ++l) {
        SDL_GPUTexture* into = t.temporal ? t.raw : t.pictures[0];
        SDL_GPUColorTargetInfo ct{};
        ct.texture = t.samples > 1 ? t.color_ms : into;
        ct.layer_or_depth_plane = Uint32(l);
        ct.load_op = t.temporal ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE; // (the sky covers what no mesh does; but its alpha)
        ct.store_op = t.samples > 1 ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
        ct.resolve_texture = t.samples > 1 ? into : nullptr;
        ct.resolve_layer = Uint32(l);
        SDL_GPUDepthStencilTargetInfo dt{};
        dt.texture = t.depth;
        dt.layer = Uint8(l);
        dt.clear_depth = 0; // reversed depth
        dt.load_op = SDL_GPU_LOADOP_CLEAR;
        dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
        dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        SDL_GPURenderPass* pass = multiview ? SDL_BeginGPURenderPassWithViews(cmd, &ct, 1, &dt, 2) : SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
#else
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
#endif
        if (!pass) {
            LOG_WARN("forward renderer: a mirror's pass: %s", SDL_GetError());
            return;
        }
        Views one = jittered, still = view;
        if (!multiview)
            for (Views* v : {&one, &still}) v->view_proj[0] = v->view_proj[l], v->eye[0] = v->eye[l], v->count = 1;
        SDL_GPUGraphicsPipeline* const* pipelines = multiview ? mirror_multiview_[variant] : mirror_pipeline_[variant];
        push_shadow_uniforms(cmd, one, true, false, mirror_lights_);
        int draws = 0;
        long long triangles = 0;
        mirror_still_ = t.temporal ? &still : nullptr, mirror_bias_ = t.temporal ? mirror.temporal->texture_bias : 0.0f;
        mirror_coverage_ = t.samples > 1 && !t.temporal;
        draw_queued(cmd, pass, pipelines, one, light, MirrorPicture, &draws, &triangles);
        mirror_still_ = nullptr;
        if (stats) stats->mirror_draws += draws, stats->mirror_triangles += triangles;
        draw_sky(cmd, pass, one, light, pipelines[2], MirrorPicture);
        SDL_EndGPURenderPass(pass);
    }
    if (t.temporal) resolve_mirror(cmd, t, view, *mirror.temporal, share);
    for (int l = 0; l < 2; ++l) t.view_proj[l] = view.view_proj[std::min(l, layers - 1)];
    t.drawn = true;
}

const ForwardRenderer::MirrorTarget* ForwardRenderer::shown_mirror(const Queued& q) const {
    for (const MirrorTarget& m : mirrors_)
        if (m.drawn && (m.model == nullptr || (m.model == q.item->model && m.mesh == q.index))) return &m;
    return nullptr;
}

void ForwardRenderer::draw_mesh(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Queued& q, Kind kind, const Views& views,
                                const Lighting& light, Stats* stats, Into into) {
    const bool blend = kind == Blended;
    const bool cube = into != Eyes; // (no reflections, nor mirrors, of its own)
    VertexUniforms vu{};
    const bool mirror_marked = into == MirrorPicture && mirror_still_; // (temporal antialiasing's picture)
    const bool eyes_marked = into == Eyes && mark_moving_;
    const MeshSurface* glass = surface_of(*q.item, q.mesh);
    const bool mirror_glass = eyes_marked && q.item->moves && glass && glass->mirror && shown_mirror(q);
    const bool steady = (q.item->moves || (q.item->travels && mirror_marked)) && (mirror_marked || (eyes_marked && (!jitter_moving_ || mirror_glass)));
    const Views& drawn = !steady ? views : mirror_marked ? *mirror_still_ : still_;
    for (int v = 0; v < 2; ++v) {
        const int src = views.count > 1 ? v : 0;
        for (int k = 0; k < 16; ++k) vu.view_proj[v][k] = drawn.view_proj[src].m[size_t(k)];
        vu.eye_pos[v][0] = views.eye[src].x, vu.eye_pos[v][1] = views.eye[src].y, vu.eye_pos[v][2] = views.eye[src].z;
    }
    for (int k = 0; k < 16; ++k) vu.model[k] = q.world.m[size_t(k)];
    if (light.cloud_shadows && cloud_light_ && cloud_light_version_) {
        const CloudShadows::Place& c = light.cloud_shadows->place();
        vu.cloud_eyes[0] = c.eyes.x, vu.cloud_eyes[1] = c.eyes.y, vu.cloud_eyes[2] = c.eyes.z, vu.cloud_eyes[3] = 1.0f / (CloudShadows::kSide * CloudShadows::kTexel);
        vu.cloud_way[0] = c.aside_x, vu.cloud_way[1] = c.aside_z, vu.cloud_way[2] = c.u, vu.cloud_way[3] = c.v, vu.cloud_mean[0] = c.mean;
    }
    SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
    if (into == Eyes && drawing_by_draw_)
        push_draw_lights(cmd, q.centre(), q.radius(), form_by_draw_car_ ? lights_car_ : lights_draw_);
    if (stats) stats->meshes += q.run_last >= 0 ? q.run_last - q.index + 1 : 1;
    const gr::Vec3 sun = gr::normalize(light.sun);
    const auto& textures = q.item->model->textures();
    auto binding = [&](int texture, bool repeat) {
        if (texture == MeshSurface::kBlack) return SDL_GPUTextureSamplerBinding{black_, ctx_.sampler(false, false)};
        const bool textured = texture >= 0 && size_t(texture) < textures.size() && textures[size_t(texture)].texture;
        const gr::GpuModel::TextureInfo* t = textured ? &textures[size_t(texture)] : nullptr;
        return SDL_GPUTextureSamplerBinding{t ? t->texture : ctx_.white_texture(),
                                            ctx_.sampler(!repeat && t && t->clamp_u, !repeat && t && t->clamp_v, t && t->no_mips)};
    };
    const std::vector<MeshSurface>* surfaces = q.item->surfaces;
    const MeshSurface* own = surfaces && size_t(q.index) < surfaces->size() ? &(*surfaces)[size_t(q.index)] : nullptr;
    const MeshSurface* surface = own && own->layered() ? own : nullptr;
    // A mirror: its picture as it is (no light, details or reflection of its own), at its UVs (the shared one) or
    // where its points fall in it (its own reflection); the layer of the eye drawn (a pass of one view: the layer
    // drawn from nearest it).
    const MirrorTarget* mirror = !cube && own && own->mirror ? shown_mirror(q) : nullptr;
    int mirror_layer = -1;
    if (mirror) {
        own = surface = nullptr;
        if (views.count < 2)
            mirror_layer = mirror->layers > 1 && gr::length(views.eye[0] - mirror->eye[1]) < gr::length(views.eye[0] - mirror->eye[0]) ? 1 : 0;
        const SDL_GPUTextureSamplerBinding mb{mirror->pictures[mirror->shown], mirror->model ? reflection_sampler_ : mirror_repeat_};
        SDL_BindGPUFragmentSamplers(pass, 8, &mb, 1);
        slot8_mirror_ = true;
        float vp[2][16];
        for (int v = 0; v < 2; ++v)
            for (int k = 0; k < 16; ++k) vp[v][k] = mirror->view_proj[v].m[size_t(k)];
        SDL_PushGPUFragmentUniformData(cmd, 2, vp, sizeof(vp));
    }
    for (const gt3r::scene::Primitive& p : q.mesh->primitives) {
        const Kind k = (p.flags & gt3r::scene::kAlphaBlend) ? Blended : (p.flags & gt3r::scene::kAlphaTest) ? Cutout : Opaque;
        if (k != kind || p.index_count == 0) continue;
        SDL_GPUTextureSamplerBinding tb[6];
        tb[0] = binding(p.texture, false);
        const bool maps = own && own->maps >= 0; // in the mask's place (a material has one or the other)
        tb[1] = binding(maps ? own->maps : surface ? surface->mask : -1, false);
        for (int k = 0; k < 4; ++k) tb[2 + k] = binding(surface ? surface->detail[k] : -1, true); // details tile
        const bool emissive = own && own->emissive >= 0; // in detail a's place (a material with one has no mask)
        if (emissive) tb[5] = binding(own->emissive, false);
        SDL_BindGPUFragmentSamplers(pass, 0, tb, 6);
        const SDL_GPUTextureSamplerBinding nm = binding(surface && surface->detail_normals ? surface->detail_nm : -1, true);
        SDL_BindGPUFragmentSamplers(pass, 15, &nm, 1);
        gt3r::scene::Material m = p.material;
        if (mirror) {
            m.valid = true;
            m.ambient[0] = m.diffuse[0] = m.specular[0] = 0;
            m.emission[0] = m.emission[1] = m.emission[2] = 1; // the picture's own colour
        }
        FragmentUniforms fu{};
        fu.sun[0] = sun.x, fu.sun[1] = sun.y, fu.sun[2] = sun.z, fu.sun[3] = light.sun_strength;
        fu.ambient[0] = light.ambient.x, fu.ambient[1] = light.ambient.y, fu.ambient[2] = light.ambient.z;
        fu.material[0] = m.valid ? m.ambient[0] : 1.0f;
        fu.material[1] = m.valid ? m.diffuse[0] : 1.0f;
        fu.material[2] = m.valid ? m.specular[0] : 0.0f;
        fu.material[3] = m.valid ? m.shininess : 1.0f;
        fu.emission[0] = m.emission[0], fu.emission[1] = m.emission[1], fu.emission[2] = m.emission[2];
        if (!mirror && light.glow_adjust && own && own->adjust >= 0 && size_t(own->adjust) < light.glow_adjust->size()) {
            const GlowAdjust& a = (*light.glow_adjust)[size_t(own->adjust)];
            const gr::Vec3 mine{m.emission[0], m.emission[1], m.emission[2]};
            const gr::Vec3 on = a.own_on ? mine : a.on, off = a.own_off ? mine : a.off, e = off + (on - off) * a.share;
            fu.emission[0] = e.x, fu.emission[1] = e.y, fu.emission[2] = e.z;
            // (Its brightest channel held to 1, the rest in proportion; in the reflection map past it, for the cars.)
            fu.emissive[2] = into == Cube && light.car_glints ? (light.linear ? std::pow(kCubeGlowMost, 2.2f) : kCubeGlowMost) : 1.0f;
        }
        if (!mirror && q.item->glow && size_t(q.index) < q.item->glow->size())
            if (const std::array<float, 4>& g = (*q.item->glow)[size_t(q.index)]; g[3] > 0) fu.emission[0] = g[0], fu.emission[1] = g[1], fu.emission[2] = g[2];
        fu.emission[3] = (p.flags & gt3r::scene::kAlphaTest) ? (p.alpha_ref >= 0 ? p.alpha_ref : 0.5f) : -1.0f;
        fu.target[0] = output_power(light, into);
        fu.target[1] = blend ? 1.0f : 0.0f;
        fu.target[2] = (into == MirrorPicture ? mirror_coverage_ : !cube && target_.samples != SDL_GPU_SAMPLECOUNT_1) ? 1.0f : 0.0f;
        fu.target[3] = light.linear ? 1.0f : 0.0f;
        fu.layers[0] = !surface ? 0.0f : surface->variation ? 4.0f : surface->mask < 0 ? 1.0f : surface->at_uvs ? 3.0f : 2.0f;
        fu.layers[1] = surface ? surface->gain : 1.0f;
        // (A material the ambient light alone lights, a display's backlit picture, is lit alike everywhere.)
        const bool backlit = m.valid && m.diffuse[0] <= 0 && m.ambient[0] > 0;
        const gr::Vec3 cabin = backlit ? light.ambient : light.ambient * light.cabin_ambient + light.cabin_bounce;
        fu.cabin[0] = cabin.x, fu.cabin[1] = cabin.y, fu.cabin[2] = cabin.z;
        fu.layers[3] = !cube && reflection_ready() ? float(reflection_options_.size) : 0.0f; // (its side: the levels' blur)
        for (int k = 0; k < 4; ++k) fu.scale[k] = surface ? surface->scale[k] : 1.0f, fu.scale_v[k] = surface ? surface->scale_v[k] : 1.0f;
        if (surface && !surface->at_uvs) // (scale_v is the at-UVs details'; else z 1 turns the detail normal map on)
            fu.scale_v[0] = surface->nm_scale[0], fu.scale_v[1] = surface->nm_scale[1], fu.scale_v[2] = surface->detail_normals ? 1.0f : 0.0f;
        fu.sun_color[0] = light.sun_color.x, fu.sun_color[1] = light.sun_color.y, fu.sun_color[2] = light.sun_color.z;
        const Lighting::Sky& sky = light.sky;
        fu.horizon[0] = sky.horizon.x, fu.horizon[1] = sky.horizon.y, fu.horizon[2] = sky.horizon.z;
        fu.horizon[3] = light.fog_blend;
        fu.overhead[0] = sky.overhead.x, fu.overhead[1] = sky.overhead.y, fu.overhead[2] = sky.overhead.z;
        fu.sky_sun[0] = sky.sun.x, fu.sky_sun[1] = sky.sun.y, fu.sky_sun[2] = sky.sun.z;
        fu.sky_ambient[0] = sky.ambient.x, fu.sky_ambient[1] = sky.ambient.y, fu.sky_ambient[2] = sky.ambient.z;
        fu.sky_ambient[3] = sky.fog;
        fu.sky_sun[3] = own && !own->takes_shadows ? 1.0f : 0.0f;
        if (own && own->glare) {
            fu.material[2] = 0;
            fu.glare[0] = own->glare_c, fu.glare[1] = own->glare_exp, fu.glare[2] = own->glare_max, fu.glare[3] = own->glare_tarmac;
        }
        // The material's own reflection (below), or a wet track's: its numbers as rain leaves them (render/wet.h; the
        // cars' with Lighting::car_wetness: wet_car_material).
        WetMaterial wm;
        if (own && own->fresnel_max > 0) wm.fresnel_c = own->fresnel_c, wm.fresnel_exp = own->fresnel_exp, wm.fresnel_max = own->fresnel_max, wm.fresnel_alpha = true;
        const bool on_car = q.item->moves || q.item->travels;
        if (light.car_wetness > 0 && on_car && own && !mirror && !cube) {
            wm.ambient = fu.material[0], wm.diffuse = fu.material[1], wm.specular = fu.material[2], wm.exponent = fu.material[3];
            wet_car_material(wm, light.car_wetness);
            fu.material[0] = wm.ambient, fu.material[1] = wm.diffuse, fu.material[2] = wm.specular, fu.material[3] = wm.exponent;
        }
        if ((light.wetness > 0 || light.water > 0) && own && !mirror && !q.item->moves && !q.item->travels) {
            wm.ambient = fu.material[0], wm.diffuse = fu.material[1], wm.specular = fu.material[2], wm.exponent = fu.material[3];
            wm.glare_c = fu.glare[0], wm.glare_exp = fu.glare[1], wm.glare_max = fu.glare[2], wm.glare_tarmac = fu.glare[3];
            // A road's puddles (draw_puddles), in the eyes: the standing water gathered into them.
            float water = light.water;
            if (into == Eyes && puddles_ready_ && own->wet == MeshSurface::Wet::Road) {
                const PuddleShading ps = puddle_shading(wm, light.wetness, light.water);
                fu.puddle_at[0] = puddle_at_[0] - 0.5f * kPuddleTexels * kPuddleTexel, fu.puddle_at[1] = puddle_at_[1] - 0.5f * kPuddleTexels * kPuddleTexel;
                fu.puddle_at[2] = 1.0f / (kPuddleTexels * kPuddleTexel), fu.puddle_at[3] = puddle_ref_;
                fu.puddle_by[0] = ps.stands, fu.puddle_by[1] = ps.whole, fu.puddle_by[2] = ps.damp_gloss, fu.puddle_by[3] = ps.damp_color;
                fu.puddle_look[0] = ps.pool_color, fu.puddle_look[1] = ps.pool_exponent, fu.puddle_look[2] = ps.pool_water;
                fu.puddle_look[3] = ps.pool_specular * light.highlight;
                // The rain landing on it (drawn with its own shader: rippling()).
                if (const Lighting::Landing& g = light.landing; rippling_bound_ && kind == Opaque && g.at_once > 0 && g.life > 0) {
                    fu.glints[0] = g.at_once, fu.glints[1] = float(std::fmod(g.time / g.life, 4096.0)), fu.glints[2] = g.light, fu.glints[3] = g.cell;
                    fu.ripples[0] = g.near, fu.ripples[1] = g.tilt, fu.ripples[2] = g.radius, fu.ripples[3] = g.splash;
                }
                water = ps.film_water;
                if (slot8_mirror_) {
                    const SDL_GPUTextureSamplerBinding pb{puddle_map_, puddle_sampler_};
                    SDL_BindGPUFragmentSamplers(pass, 8, &pb, 1);
                    slot8_mirror_ = false;
                }
            }
            wet_material(wm, own->wet, light.wetness, water);
            fu.material[0] = wm.ambient, fu.material[1] = wm.diffuse, fu.material[2] = wm.specular, fu.material[3] = wm.exponent;
            fu.glare[0] = wm.glare_c, fu.glare[1] = wm.glare_exp, fu.glare[2] = wm.glare_max, fu.glare[3] = wm.glare_tarmac;
        }
        fu.material[2] *= light.highlight;
        for (int k : {0, 2, 3}) fu.glare[k] *= light.highlight;
        fu.overhead[3] = std::max(light.fog_distance, 1.0f);
        fu.fog[0] = light.fog.x, fu.fog[1] = light.fog.y, fu.fog[2] = light.fog.z, fu.fog[3] = light.fog_round ? 1.0f : 0.0f;
        fu.haze[3] = 0;
        if (light.sun_haze > 0) {
            const gr::Vec3 own = light.haze_colour, g = gr::dot(own, own) > 0 ? own : light::sun_glow(sky), way = gr::dot(sky.glow, sky.glow) > 0 ? gr::normalize(sky.glow) : gr::normalize(light.sun);
            const float most = std::max({g.x, g.y, g.z});
            if (most > 0) fu.haze[0] = 0.95f * g.x / most, fu.haze[1] = 0.95f * g.y / most, fu.haze[2] = 0.95f * g.z / most, fu.haze[3] = 0.85f * light.sun_haze * most * (1 - sky.fog);
            fu.haze_way[0] = way.x, fu.haze_way[1] = way.y, fu.haze_way[2] = way.z;
        }
        if (exposed(light, into)) fu.haze_way[3] = light.exposure, fu.layers[2] = light.exposure_curve, fu.car[3] = light.exposure_hue, fu.cabin[3] = light.exposure_toe;
        fu.maps[0] = maps ? 1.0f : 0.0f;
        fu.maps[1] = !mirror ? 0.0f : mirror->model ? 2.0f : 1.0f;
        fu.maps[2] = float(mirror_layer);
        fu.maps[3] = into == Cube && reflection_steady_ ? 3.0f
                     : mirror_marked ? (q.item->moves || q.item->travels ? -1.0f : 2.0f) : !eyes_marked || !q.item->moves ? 1.0f : mirror_glass && jitter_moving_ ? 0.4375f : 0.0f;
        fu.sun_color[3] = steady ? 0.0f : mirror_marked ? mirror_bias_ : eyes_marked ? texture_bias_ : 0.0f;
        if (wm.fresnel_max > 0 && !cube) {
            fu.fresnel[0] = wm.fresnel_c, fu.fresnel[1] = wm.fresnel_exp, fu.fresnel[2] = wm.fresnel_max;
            fu.fresnel[3] = blend || !wm.fresnel_alpha ? 0.0f : 1.0f;
        }
        if (!cube) {
            fu.water[0] = wm.water, fu.water[1] = wm.water_specular * light.highlight;
            fu.water[2] = wm.water > 0 && wet_lamps_ready_ && !on_car ? 1.0f : 0.0f; // (the lamps it mirrors: render/wet_lamps.h)
            fu.car[0] = on_car && light.car_glints ? kCarGlintMost : 1.0f, fu.car[1] = on_car && light.car_glints ? 1.0f : 0.0f;
            // (A lamp's glass, whose glow is times its colour, not darker: its light the same in the rain.)
            fu.car[2] = fu.emission[0] > 0 || fu.emission[1] > 0 || fu.emission[2] > 0 ? 0.0f : wm.darker;
        } else {
            fu.car[0] = 1;
        }
        fu.emissive[0] = !emissive ? 0.0f : own->emissive_red ? 2.0f : 1.0f;
        fu.emissive[1] = own && own->emissive_plain ? 1.0f : 0.0f;
        fu.emissive[3] = q.item->moves || q.item->travels ? 1.0f : 0.0f; // (off the ground: the lights on it not looked up)
        if (!mirror) std::copy(std::begin(lights_grid_), std::end(lights_grid_), fu.lights);
        // (The rain landing's numbers only to its own shader: the others' block ends before them.)
        SDL_PushGPUFragmentUniformData(cmd, 0, &fu, rippling_bound_ ? sizeof(fu) : Uint32(offsetof(FragmentUniforms, glints)));
        const Uint32 count = q.run_count ? q.run_count : p.index_count; // (joined: the meshes after it too)
        SDL_DrawGPUIndexedPrimitives(pass, count, 1, q.mesh->index_offset + p.first_index, q.mesh->vertex_offset, 0);
        tally_.add(into == Cube ? Tally::Reflection : into == MirrorPicture ? Tally::Mirrors : Tally::Eyes, *q.item, count / 3);
        if (stats) {
            ++stats->draws, stats->triangles += count / 3;
            if (!cube) {
                const float d = q.distance, r = q.mesh->radius, degrees = std::atan2(r, d + r) * 57.29578f;
                stats->by_distance[d < 300 ? 0 : d < 1000 ? 1 : d < 3000 ? 2 : 3] += p.index_count / 3;
                stats->by_size[degrees < 0.1f ? 0 : degrees < 0.4f ? 1 : degrees < 1.6f ? 2 : 3] += p.index_count / 3;
            }
        }
    }
}

bool ForwardRenderer::create_motion_pipelines(SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, int views) {
    if (motion_[0] && motion_formats_[0] == color && motion_formats_[1] == depth && motion_views_ == views) return true;
    SDL_GPUDevice* device = ctx_.device();
    for (SDL_GPUGraphicsPipeline*& p : motion_)
        if (p) SDL_ReleaseGPUGraphicsPipeline(device, p), p = nullptr;
#ifndef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views > 1) {
        LOG_WARN("forward renderer: this build's SDL has no multiview (space warp's motion)");
        return false;
    }
#endif
    {
    SDL_GPUShader* vs = views > 1 ? ctx_.create_shader(spirv(shaders::motion_vert_multiview_spv, sizeof(shaders::motion_vert_multiview_spv)), true, 0, 1)
                                  : ctx_.create_shader(spirv(shaders::motion_vert_spv, sizeof(shaders::motion_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::motion_frag_spv, sizeof(shaders::motion_frag_spv)), false, 0, 1);
    SDL_GPUShader* fs_cut = ctx_.create_shader(spirv(shaders::motion_frag_cutout_spv, sizeof(shaders::motion_frag_cutout_spv)), false, 1, 1);
    if (vs && fs && fs_cut) {
        SDL_GPUVertexBufferDescription vb{};
        vb.slot = 0;
        vb.pitch = sizeof(gt3r::scene::Vertex);
        vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        SDL_GPUVertexAttribute attrs[2] = {
            {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, Uint32(offsetof(gt3r::scene::Vertex, pos))},
            {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, Uint32(offsetof(gt3r::scene::Vertex, uv))},
        };
        SDL_GPUColorTargetDescription target{};
        target.format = color;
        for (int cutout = 0; cutout < 2; ++cutout) {
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs;
            pi.fragment_shader = cutout ? fs_cut : fs;
            pi.vertex_input_state.vertex_buffer_descriptions = &vb;
            pi.vertex_input_state.num_vertex_buffers = 1;
            pi.vertex_input_state.vertex_attributes = attrs;
            pi.vertex_input_state.num_vertex_attributes = 2;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            // As draw() culls: what is not drawn has no motion (the outside of tinted windows, seen from the seat).
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_BACK;
            pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
            pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
            pi.depth_stencil_state.enable_depth_test = true;
            pi.depth_stencil_state.enable_depth_write = true;
            pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // reversed depth
            pi.target_info.color_target_descriptions = &target;
            pi.target_info.num_color_targets = 1;
            pi.target_info.has_depth_stencil_target = true;
            pi.target_info.depth_stencil_format = depth;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
            if (views > 1) {
                pi.props = SDL_CreateProperties();
                SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, 2);
            }
#endif
            motion_[cutout] = SDL_CreateGPUGraphicsPipeline(device, &pi);
            if (!motion_[cutout]) LOG_WARN("forward renderer: motion pipeline: %s", SDL_GetError());
            SDL_GPUColorTargetDescription thin_target = target;
            thin_target.blend_state.enable_color_write_mask = true;
            thin_target.blend_state.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
            pi.target_info.color_target_descriptions = &thin_target;
            pi.depth_stencil_state.enable_depth_write = false;
            motion_[2 + cutout] = SDL_CreateGPUGraphicsPipeline(device, &pi);
            if (!motion_[2 + cutout]) LOG_WARN("forward renderer: motion pipeline (thin): %s", SDL_GetError());
            if (pi.props) SDL_DestroyProperties(pi.props);
        }
    }
    for (SDL_GPUShader* sh : {vs, fs, fs_cut})
        if (sh) SDL_ReleaseGPUShader(device, sh);
    }
    motion_formats_[0] = color, motion_formats_[1] = depth, motion_views_ = views;
    return motion_[0] && motion_[1] && motion_[2] && motion_[3];
}

void ForwardRenderer::draw_motion(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const std::vector<Item>& items, const Views& views,
                                  const Views& last_views, const gr::Mat4& carry, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth,
                                  float y_sign, float eyes_per_texel) {
    const int nviews = views.count > 1 ? 2 : 1;
    if (!create_motion_pipelines(color, depth, nviews)) return;
    const float bias = -std::log2(std::max(eyes_per_texel, 1.0f));
    const Planes planes[2] = {Planes(views.view_proj[0]), Planes(views.view_proj[nviews - 1])};
    const gr::Vec3 centre = (views.eye[0] + views.eye[nviews - 1]) * 0.5f;
    MotionVertexUniforms vu{};
    for (int v = 0; v < 2; ++v)
        for (int k = 0; k < 16; ++k)
            vu.view_proj[v][k] = views.view_proj[v].m[size_t(k)], vu.last_view_proj[v][k] = last_views.view_proj[v].m[size_t(k)];
    // Drawn cut out by their pictures' alpha: alpha-tested and blended materials. A blended one without a threshold
    // counts where its alpha is at least kOpaque, or its alpha (or its color times it) differs by kDetail across the texel.
    constexpr float kOpaque = 0.6f, kDetail = 0.25f;
    const auto cut_out = [](const gt3r::scene::Primitive& p) { return (p.flags & (gt3r::scene::kAlphaTest | gt3r::scene::kAlphaBlend)) != 0; };
    // The world's thin parts after the rest (MeshSurface::thin_tail): their motion over what is behind them, its depth kept.
    const auto thin_tail = [&](const Item& item, const gr::GpuModel::MeshInfo& mesh) -> Uint32 {
        const MeshSurface* s = surface_of(item, &mesh);
        return motion_thin_apart_ && s && !s->ground && !item.moves && !item.travels && mesh.primitives.size() == 1 ? s->thin_tail : 0u;
    };
    for (int round = 0; round < 4; ++round) {
        const int cutout = round & 1;
        const bool thin_round = round >= 2;
        if (thin_round && (motion_ground_ || !motion_thin_apart_)) break; // (the ground's heights: under the wires, the road)
        SDL_BindGPUGraphicsPipeline(pass, motion_[round]);
        for (size_t n = 0; n < items.size(); ++n) {
            const Item& item = items[n];
            if (!item.model || !item.model->valid() || item.mirrors_only || item.hidden) continue;
            if (motion_items_ != MotionItems::All && (motion_items_ == MotionItems::Carried) != (item.moves && !item.travels)) continue;
            if (motion_ground_ && (cutout || item.moves)) continue; // (the ground: what is under trees, not their tops)
            if (thin_round && (item.moves || item.travels)) continue;
            const auto& meshes = item.model->meshes();
            const auto& textures = item.model->textures();
            const bool had = n < last_at_.size() && last_at_[n].model == item.model;
            // A turning wheel: kept without its turn (Item::spins), which this frame's puts back.
            const gr::Mat4 was = !had ? item.placement : item.spins ? carry * last_at_[n].at * item.spin : carry * last_at_[n].at;
            const SDL_GPUBufferBinding vbuf{item.model->vertex_buffer(), 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
            const SDL_GPUBufferBinding ibuf{item.model->index_buffer(), 0};
            SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            // A draw held back while the next mesh may join it (set_join_draws: side by side, one primitive each, drawn
            // alike), the item's static meshes only.
            struct Held {
                MotionVertexUniforms vu;
                float params[8];
                SDL_GPUTextureSamplerBinding tb{};
                bool textured = false;
                Uint32 first = 0, count = 0;
                Sint32 vertex_offset = 0;
                size_t mesh = 0;
                bool open = false, joinable = false;
            } held;
            MotionVertexUniforms pushed{};
            bool any_pushed = false;
            const auto flush = [&] {
                if (!held.open) return;
                if (!any_pushed || std::memcmp(&pushed, &held.vu, sizeof(pushed)) != 0) // (a mesh's primitives share it)
                    SDL_PushGPUVertexUniformData(cmd, 0, &held.vu, sizeof(held.vu)), pushed = held.vu, any_pushed = true;
                if (held.textured) SDL_BindGPUFragmentSamplers(pass, 0, &held.tb, 1);
                SDL_PushGPUFragmentUniformData(cmd, 0, held.params, sizeof(held.params));
                SDL_DrawGPUIndexedPrimitives(pass, held.count, 1, held.first, held.vertex_offset, 0);
                tally_.add(Tally::Motion, item, held.count / 3);
                held.open = false;
            };
            const bool may_join = join_draws_ && !item.moves && !item.travels;
            for (size_t mi = 0; mi < meshes.size(); ++mi) {
                const gr::GpuModel::MeshInfo& mesh = meshes[mi];
                if (mesh.lod != 0 || !item.drawn(mi)) continue;
                const Uint32 tail = std::min(thin_tail(item, mesh), mesh.primitives.empty() ? 0u : mesh.primitives[0].index_count);
                if (thin_round ? tail == 0 : !mesh.primitives.empty() && tail == mesh.primitives[0].index_count) continue;
                const gr::Mat4 world = item.placement * mesh.transform;
                bool any = false;
                for (const gt3r::scene::Primitive& p : mesh.primitives)
                    any = any || cut_out(p) == (cutout != 0);
                if (!any) continue;
                const gr::Vec3 c = world.transform_point(mesh.center);
                if (const MeshSurface* surface = surface_of(item, &mesh);
                    left_out(surface) || !in_reach(views.reach(), world, mesh.center, surface, centre)) continue;
                if (planes[0].sphere_outside(c, mesh.radius) && planes[1].sphere_outside(c, mesh.radius)) continue;
                if (cutout && motion_cutout_reach_ > 0 && !item.moves && !item.travels && gr::length(c - centre) - mesh.radius > motion_cutout_reach_)
                    continue; // (far foliage: the ground behind it moves alike)
                const gr::Mat4 before = was * mesh.transform;
                for (int k = 0; k < 16; ++k) vu.model[k] = world.m[size_t(k)], vu.last_model[k] = before.m[size_t(k)];
                // The depth's mark for temporal antialiasing (a mirror's only near the eyes, where it is told by its size).
                const MeshSurface* own = surface_of(item, &mesh);
                bool mirror = false;
                if (mark_moving_ && jitter_moving_ && item.moves && own && own->mirror && gr::length(c - centre) + mesh.radius < 5.0f)
                    for (const MirrorTarget& m : mirrors_)
                        mirror = mirror || (m.drawn && (!m.model || (m.model == item.model && m.mesh == int(&mesh - item.model->meshes().data()))));
                const float depth_mark = !motion_depth_in_w_ ? 0.0f : !mark_moving_ || !item.moves ? 1.0f : mirror ? -1024.0f : -1.0f;
                for (const gt3r::scene::Primitive& p : mesh.primitives) {
                    if (cut_out(p) != (cutout != 0) || !p.index_count) continue;
                    // Blended: with an alpha threshold of its own, cut out by it (as it is drawn: a windshield's dark band);
                    // else where its picture hides more than it shows (an open car's smoked deflector, whose outline would
                    // bend with the road behind it), or has detail within the texel (a head-up display's figures, a
                    // windshield's dots), not where it is even and clear (side windows: 0.35 to 0.55).
                    const bool detail = (p.flags & gt3r::scene::kAlphaBlend) && p.alpha_ref < 0;
                    // (A blended one's low threshold is not what hides the world: a windshield's dust at 0.13 passes 0.05.)
                    const bool blended = (p.flags & gt3r::scene::kAlphaBlend) != 0;
                    const float threshold = detail ? kOpaque : p.alpha_ref < 0 ? 0.5f : blended ? std::max(p.alpha_ref, 0.5f) : p.alpha_ref;
                    const float params[8] = {y_sign, threshold, depth_mark, detail ? kDetail : 0.0f, bias, 0.0f, 0.0f, 0.0f};
                    SDL_GPUTextureSamplerBinding tb{};
                    if (cutout) {
                        const bool textured = p.texture >= 0 && size_t(p.texture) < textures.size() && textures[size_t(p.texture)].texture;
                        if (detail && !textured) continue; // (a plain blended color: even, glass)
                        const gr::GpuModel::TextureInfo* t = textured ? &textures[size_t(p.texture)] : nullptr;
                        tb = {t ? t->texture : ctx_.white_texture(), ctx_.sampler(t && t->clamp_u, t && t->clamp_v, t && t->no_mips)};
                    }
                    // (Of a mesh with thin parts, its own range this round: the rest first, the thin ones after.)
                    const Uint32 from = p.first_index + (thin_round ? p.index_count - tail : 0), many = thin_round ? tail : p.index_count - tail;
                    if (!many) continue;
                    const bool single = may_join && mesh.primitives.size() == 1 && tail == 0;
                    if (held.open && held.joinable && single && held.mesh + 1 == mi && meshes[held.mesh].joins(mesh) &&
                        mesh.index_offset + from == held.first + held.count && mesh.vertex_offset == held.vertex_offset &&
                        std::memcmp(&held.vu, &vu, sizeof(vu)) == 0 && std::memcmp(held.params, params, sizeof(params)) == 0 &&
                        (!cutout || (held.tb.texture == tb.texture && held.tb.sampler == tb.sampler))) {
                        held.count += many, held.mesh = mi; // (drawn with the held one)
                        continue;
                    }
                    flush();
                    held.vu = vu, std::copy(std::begin(params), std::end(params), held.params);
                    held.tb = tb, held.textured = cutout != 0;
                    held.first = mesh.index_offset + from, held.count = many, held.vertex_offset = mesh.vertex_offset;
                    held.mesh = mi, held.open = true, held.joinable = single;
                }
            }
            flush();
        }
    }
    last_at_.clear();
    for (const Item& item : items) last_at_.push_back(place_of(item));
}

void ForwardRenderer::restart_motion(const std::vector<Item>& items) {
    last_at_.clear();
    for (const Item& item : items) last_at_.push_back(place_of(item));
}

bool ForwardRenderer::draw_motion_centre(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& centre,
                                         const Views& last_centre, const gr::Mat4& carry, int w, int h, SDL_GPUTextureFormat depth,
                                         float y_sign, float eyes_per_texel) {
    SDL_GPUDevice* device = ctx_.device();
    if (!centre_motion_ || centre_w_ != w || centre_h_ != h || centre_depth_format_ != depth) {
        for (SDL_GPUTexture*& t : {std::ref(centre_motion_), std::ref(centre_depth_)})
            if (t) SDL_ReleaseGPUTexture(device, t), t = nullptr;
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D;
        ci.width = Uint32(w), ci.height = Uint32(h), ci.layer_count_or_depth = 1, ci.num_levels = 1;
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        centre_motion_ = SDL_CreateGPUTexture(device, &ci);
        ci.format = depth, ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        centre_depth_ = SDL_CreateGPUTexture(device, &ci);
        centre_w_ = w, centre_h_ = h, centre_depth_format_ = depth;
        if (!centre_motion_ || !centre_depth_) {
            LOG_WARN("forward renderer: the centre's motion targets: %s", SDL_GetError());
            for (SDL_GPUTexture*& t : {std::ref(centre_motion_), std::ref(centre_depth_)})
                if (t) SDL_ReleaseGPUTexture(device, t), t = nullptr;
            return false;
        }
    }
    SDL_GPUColorTargetInfo mt{};
    mt.texture = centre_motion_;
    mt.load_op = SDL_GPU_LOADOP_CLEAR, mt.clear_color = {0, 0, 0, 0}, mt.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo md{};
    md.texture = centre_depth_, md.clear_depth = 0, md.load_op = SDL_GPU_LOADOP_CLEAR, md.store_op = SDL_GPU_STOREOP_DONT_CARE;
    md.stencil_load_op = SDL_GPU_LOADOP_CLEAR, md.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &mt, 1, &md);
    if (!pass) return false;
    // Its own pipelines (one view; the eyes' are two), the world's items alone, their depth in w; where each item was
    // the last frame kept for the eyes' draw_motion after it.
    std::swap(motion_, centre_motion_pipelines_), std::swap(motion_formats_, centre_motion_formats_), std::swap(motion_views_, centre_motion_views_);
    const bool in_w = motion_depth_in_w_;
    const std::vector<Was> last = last_at_;
    motion_depth_in_w_ = true, motion_items_ = MotionItems::World;
    draw_motion(cmd, pass, items, centre, last_centre, carry, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, depth, y_sign, eyes_per_texel);
    motion_depth_in_w_ = in_w, motion_items_ = MotionItems::All, last_at_ = last;
    std::swap(motion_, centre_motion_pipelines_), std::swap(motion_formats_, centre_motion_formats_), std::swap(motion_views_, centre_motion_views_);
    SDL_EndGPURenderPass(pass);
    centre_views_[0] = centre, centre_views_[1] = last_centre;
    return true;
}

bool ForwardRenderer::can_reproject_motion() {
    if (!centre_motion_ || edge_views_ != 2 || !create_edge_pipelines()) return false;
    SDL_GPUDevice* device = ctx_.device();
    if (!reproject_pipeline_ || reproject_depth_ != edge_depth_format_) {
        if (reproject_pipeline_) SDL_ReleaseGPUGraphicsPipeline(device, reproject_pipeline_), reproject_pipeline_ = nullptr;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        SDL_GPUShader* vs = ctx_.create_shader(spirv(shaders::motion_edges_vert_multiview_spv, sizeof(shaders::motion_edges_vert_multiview_spv)), true, 0, 0);
        SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::motion_from_centre_frag_spv, sizeof(shaders::motion_from_centre_frag_spv)), false, 1, 1);
        if (vs && fs) {
            SDL_GPUColorTargetDescription target{};
            target.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs, pi.fragment_shader = fs;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
            pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
            pi.depth_stencil_state.enable_depth_test = true;
            pi.depth_stencil_state.enable_depth_write = false;
            pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // (at depth 0: where nothing is drawn)
            pi.target_info.color_target_descriptions = &target;
            pi.target_info.num_color_targets = 1;
            pi.target_info.has_depth_stencil_target = true;
            pi.target_info.depth_stencil_format = edge_depth_format_;
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, 2);
            reproject_pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &pi);
            SDL_DestroyProperties(pi.props);
            if (!reproject_pipeline_) LOG_WARN("forward renderer: the motion from the centre's pipeline: %s", SDL_GetError());
        }
        for (SDL_GPUShader* sh : {vs, fs})
            if (sh) SDL_ReleaseGPUShader(device, sh);
#endif
        reproject_depth_ = edge_depth_format_;
    }
    return reproject_pipeline_ != nullptr;
}

bool ForwardRenderer::reproject_motion(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& eyes, const Views& last_eyes,
                                       float start, float y_sign) {
    if (!can_reproject_motion()) return false;
    struct {
        float to_centre[2][16], eye_now[2][16], eye_last[2][16], centre_from[2][16], params[4], size[4];
    } u{};
    // About the eyes' middle: the world's own coordinates are too large to invert closely, kilometres from a map's middle.
    const gr::Mat4 at_eyes = gr::translate(centre_views_[0].eye[0]);
    const gr::Mat4 centre_now = centre_views_[0].view_proj[0] * at_eyes;
    const gr::Mat4 from[2] = {gr::inverse(centre_now), gr::inverse(centre_views_[1].view_proj[0] * at_eyes)};
    for (int v = 0; v < 2; ++v) {
        const gr::Mat4 now = eyes.view_proj[v] * at_eyes, last = last_eyes.view_proj[v] * at_eyes, to = centre_now * gr::inverse(now);
        for (int k = 0; k < 16; ++k)
            u.to_centre[v][k] = to.m[size_t(k)], u.eye_now[v][k] = now.m[size_t(k)], u.eye_last[v][k] = last.m[size_t(k)],
            u.centre_from[v][k] = from[v].m[size_t(k)];
    }
    constexpr float kMostSteps = 16;
    u.params[0] = start, u.params[1] = kMostSteps, u.params[2] = y_sign;
    u.size[0] = float(centre_w_), u.size[1] = float(centre_h_), u.size[2] = float(edge_w_), u.size[3] = float(edge_h_);
    SDL_BindGPUGraphicsPipeline(pass, reproject_pipeline_);
    const SDL_GPUTextureSamplerBinding tb{centre_motion_, point_sampler_};
    SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
    SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    return true;
}

SDL_GPURenderPass* ForwardRenderer::begin_motion_edges(SDL_GPUCommandBuffer* cmd, int w, int h, int views, SDL_GPUTextureFormat depth) {
    SDL_GPUDevice* device = ctx_.device();
    views = views > 1 ? 2 : 1;
#ifndef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views > 1) return nullptr;
#endif
    const auto release_edges = [&] {
        for (SDL_GPUTexture*& t : {std::ref(edge_motion_), std::ref(edge_near_), std::ref(edge_across_), std::ref(edge_depth_)})
            if (t) SDL_ReleaseGPUTexture(device, t), t = nullptr;
    };
    if (!edge_motion_ || edge_w_ != w || edge_h_ != h || edge_views_ != views || edge_depth_format_ != depth) {
        release_edges();
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        ci.width = Uint32(w), ci.height = Uint32(h), ci.layer_count_or_depth = Uint32(views), ci.num_levels = 1;
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        edge_motion_ = SDL_CreateGPUTexture(device, &ci);
        edge_near_ = SDL_CreateGPUTexture(device, &ci);
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
        edge_across_ = SDL_CreateGPUTexture(device, &ci);
        ci.format = depth;
        ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        edge_depth_ = SDL_CreateGPUTexture(device, &ci);
        edge_w_ = w, edge_h_ = h, edge_views_ = views, edge_depth_format_ = depth;
        if (!edge_motion_ || !edge_near_ || !edge_across_ || !edge_depth_) {
            LOG_WARN("forward renderer: steady edges' targets: %s", SDL_GetError());
            release_edges();
            return nullptr;
        }
    }
    SDL_GPUColorTargetInfo mt{};
    mt.texture = edge_motion_;
    mt.load_op = SDL_GPU_LOADOP_CLEAR;
    mt.clear_color = {0, 0, 0, 0};
    mt.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo md{};
    md.texture = edge_depth_;
    md.clear_depth = 0;
    md.load_op = SDL_GPU_LOADOP_CLEAR;
    md.store_op = SDL_GPU_STOREOP_DONT_CARE;
    md.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    md.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = nullptr;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views > 1) pass = SDL_BeginGPURenderPassWithViews(cmd, &mt, 1, &md, 2);
    else
#endif
        pass = SDL_BeginGPURenderPass(cmd, &mt, 1, &md);
    motion_depth_in_w_ = pass != nullptr;
    return pass;
}

bool ForwardRenderer::create_edge_pipelines() {
    if (edge_pipeline_[0] && edge_pipeline_depth_ == edge_depth_format_ && edge_pipeline_views_ == edge_views_) return true;
    SDL_GPUDevice* device = ctx_.device();
    const int views = edge_views_;
    for (SDL_GPUGraphicsPipeline*& pl : edge_pipeline_)
        if (pl) SDL_ReleaseGPUGraphicsPipeline(device, pl), pl = nullptr;
    SDL_GPUShader* vs =
        views > 1 ? ctx_.create_shader(spirv(shaders::motion_edges_vert_multiview_spv, sizeof(shaders::motion_edges_vert_multiview_spv)), true, 0, 0)
                  : ctx_.create_shader(spirv(shaders::motion_edges_vert_spv, sizeof(shaders::motion_edges_vert_spv)), true, 0, 0);
    SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::motion_edges_frag_spv, sizeof(shaders::motion_edges_frag_spv)), false, 3, 1);
    SDL_GPUShader* fs_across =
        ctx_.create_shader(spirv(shaders::motion_edges_frag_across_spv, sizeof(shaders::motion_edges_frag_across_spv)), false, 1, 1);
    if (vs && fs && fs_across) {
        // [0]: down, into the runtime's targets (the depth written: always); [1]: across, into edge_near_ and
        // edge_across_, no depth.
        for (int mid = 0; mid < 2; ++mid) {
            SDL_GPUColorTargetDescription target[2] = {};
            target[0].format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
            target[1].format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs;
            pi.fragment_shader = mid ? fs_across : fs;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
            pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
            pi.target_info.color_target_descriptions = target;
            pi.target_info.num_color_targets = mid ? 2 : 1;
            if (!mid) {
                pi.depth_stencil_state.enable_depth_test = true;
                pi.depth_stencil_state.enable_depth_write = true;
                pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
                pi.target_info.has_depth_stencil_target = true;
                pi.target_info.depth_stencil_format = edge_depth_format_;
            }
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
            if (views > 1) {
                pi.props = SDL_CreateProperties();
                SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, 2);
            }
#endif
            edge_pipeline_[mid] = SDL_CreateGPUGraphicsPipeline(device, &pi);
            if (pi.props) SDL_DestroyProperties(pi.props);
        }
    }
    for (SDL_GPUShader* sh : {vs, fs, fs_across})
        if (sh) SDL_ReleaseGPUShader(device, sh);
    edge_pipeline_depth_ = edge_depth_format_, edge_pipeline_views_ = views;
    if (!edge_pipeline_[0] || !edge_pipeline_[1]) LOG_WARN("forward renderer: steady edges' pipelines: %s", SDL_GetError());
    if (!point_sampler_) {
        SDL_GPUSamplerCreateInfo si{};
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_NEAREST;
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        point_sampler_ = SDL_CreateGPUSampler(device, &si);
    }
    return edge_pipeline_[0] && edge_pipeline_[1] && point_sampler_;
}

float carried_spread(const gr::Mat4& held, int w, int h, float reach, float nearest) {
    constexpr float kUnknown = 1e6f; // (somewhere behind the last eyes: no bound)
    constexpr int kAcross = 5;       // places looked at, a side
    // A point's carried motion at `x`, `y` (normalized device coordinates) and `depth`, in texels.
    const auto motion = [&](float x, float y, float depth, float& mx, float& my) {
        const auto& m = held.m;
        const float lw = m[3] * x + m[7] * y + m[11] * depth + m[15];
        if (lw <= 0) return false;
        mx = (x - (m[0] * x + m[4] * y + m[8] * depth + m[12]) / lw) * float(w) * 0.5f;
        my = (y - (m[1] * x + m[5] * y + m[9] * depth + m[13]) / lw) * float(h) * 0.5f;
        return true;
    };
    // Along a sight the motion runs straight from that of the farthest to that of the nearest, so two things differ the
    // most at those ends; over the picture it changes slowly.
    float most = 0;
    for (int j = 0; j < kAcross; ++j)
        for (int i = 0; i < kAcross; ++i) {
            const float x = float(i) / float(kAcross - 1) * 2 - 1, y = float(j) / float(kAcross - 1) * 2 - 1;
            float ax[2], ay[2];
            for (int k = 0; k < 2; ++k)
                if (!motion(x, y, k ? nearest : 0.0f, ax[k], ay[k])) return kUnknown;
            for (int n = 0; n < 18; ++n) {
                const float sx = float(n / 2 % 3 - 1) * reach * 2 / float(w), sy = float(n / 6 - 1) * reach * 2 / float(h);
                float bx, by;
                if (!motion(x + sx, y + sy, n & 1 ? nearest : 0.0f, bx, by)) return kUnknown;
                for (int k = 0; k < 2; ++k) most = std::max(most, std::hypot(bx - ax[k], by - ay[k]));
            }
        }
    return most * 1.05f + 0.05f; // (the places between, and half floats' rounding)
}

bool ForwardRenderer::end_motion_edges(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, SDL_GPUTexture* motion, SDL_GPUTexture* depth,
                                       const MotionEdges& edges) {
    SDL_EndGPURenderPass(pass);
    motion_depth_in_w_ = false;
    if (!create_edge_pipelines()) return false;
    const int views = edge_views_;
    // Across an edge in depth of at least kBehind times (the road and scenery past a mirror or the dashboard; not the
    // gauges behind a turning steering wheel, whose own detail would be dragged along with it): the slower side reaches
    // over the other, or (edges.slower false) a thing within kNearField of the eyes (reversed depth: near_plane /
    // distance) over what is behind it.
    constexpr float kNearField = 3.0f, kBehind = 1.5f;
    // The motion's texels for each of the runtime's (the motion drawn larger: its distances in its own texels).
    const float per = edges.out_w > 0 && edges.out_w < edge_w_ ? float(edge_w_) / float(edges.out_w) : 1.0f;
    struct {
        float params[4], limit[4], held[2][16], drawn[4];
    } u{{kBehind, float(std::clamp(edges.margin, 1, 16)) * per, std::max(edges.reach, 0.0f), edges.near_plane / kNearField},
        {std::max(edges.limit, 0.0f) * per, edges.y_sign, edges.depth_in_w ? 1.0f : 0.0f, edges.slower ? 1.0f : 0.0f},
        {},
        {}};
    for (int v = 0; v < 2 && (edges.limit > 0 || edges.slower); ++v) {
        // About the eye: the world's own coordinates are too large to invert closely.
        const int from = std::min(v, views - 1);
        const gr::Mat4 at_eye = gr::translate(edges.views.eye[from]);
        const gr::Mat4 held = edges.last_views.view_proj[from] * edges.carried * at_eye * gr::inverse(edges.views.view_proj[from] * at_eye);
        for (int k = 0; k < 16; ++k) u.held[v][k] = held.m[size_t(k)];
        constexpr float kNearest = 0.2f; // metres: hardly anything is nearer the eyes
        u.drawn[2 + v] = carried_spread(held, edge_w_, edge_h_, u.params[1] + 1, std::min(edges.near_plane / kNearest, 1.0f));
    }
    const auto run = [&](bool across, SDL_GPUTexture* to, SDL_GPUTexture* to_depth) {
        SDL_GPUColorTargetInfo mt[2] = {};
        mt[0].texture = to;
        mt[1].texture = edge_across_;
        for (SDL_GPUColorTargetInfo& t : mt) {
            t.load_op = SDL_GPU_LOADOP_DONT_CARE; // each texel written
            t.store_op = SDL_GPU_STOREOP_STORE;
        }
        SDL_GPUDepthStencilTargetInfo md{};
        md.texture = to_depth;
        md.load_op = SDL_GPU_LOADOP_DONT_CARE;
        md.store_op = SDL_GPU_STOREOP_STORE;
        md.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
        md.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        const Uint32 targets = across ? 2 : 1;
        SDL_GPURenderPass* out = nullptr;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views > 1) out = SDL_BeginGPURenderPassWithViews(cmd, mt, targets, to_depth ? &md : nullptr, 2);
        else
#endif
            out = SDL_BeginGPURenderPass(cmd, mt, targets, to_depth ? &md : nullptr);
        if (!out) return false;
        SDL_BindGPUGraphicsPipeline(out, edge_pipeline_[across ? 1 : 0]);
        const SDL_GPUTextureSamplerBinding tb[3] = {
            {edge_motion_, point_sampler_}, {edge_near_, point_sampler_}, {edge_across_, point_sampler_}};
        SDL_BindGPUFragmentSamplers(out, 0, tb, across ? 1 : 3);
        u.drawn[0] = float(across || per == 1.0f ? edge_w_ : edges.out_w), u.drawn[1] = float(across || per == 1.0f ? edge_h_ : edges.out_h);
        SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
        SDL_DrawGPUPrimitives(out, 3, 1, 0, 0);
        SDL_EndGPURenderPass(out);
        return true;
    };
    return run(true, edge_near_, nullptr) && run(false, motion, depth);
}

void ForwardRenderer::bind_lights_low(SDL_GPURenderPass* pass, bool eyes) {
    const SDL_GPUTextureSamplerBinding clouds{cloud_light_ ? cloud_light_ : ctx_.white_texture(), cloud_light_sampler_ ? cloud_light_sampler_ : ctx_.sampler(false, false)};
    SDL_BindGPUVertexSamplers(pass, 0, &clouds, 1); // (forward.vert's)
    const bool on = eyes && lights_low_on_ && low_lit_[low_now_] && low_sampler_ && point_sampler_;
    const int k = low_now_;
    const bool ground = on && ground_ready_;
    const SDL_GPUTextureSamplerBinding tb[6] = {{on ? low_lit_[k] : mirror_blank_, on ? low_sampler_ : reflection_sampler_},
                                                {on ? low_towards_[k] : mirror_blank_, on ? low_sampler_ : reflection_sampler_},
                                                {on ? (low_top_on_ ? low_eye_[k] : low_depth_[k]) : mirror_blank_, on ? point_sampler_ : reflection_sampler_},
                                                {ground ? ground_lit_ : mirror_blank_, ground ? low_sampler_ : reflection_sampler_},
                                                {ground ? ground_towards_ : mirror_blank_, ground ? low_sampler_ : reflection_sampler_},
                                                {ground ? ground_height_ : mirror_blank_, ground ? low_sampler_ : reflection_sampler_}};
    SDL_BindGPUFragmentSamplers(pass, 9, tb, 6);
    SDL_GPUTexture* const wet = eyes && wet_lamps_ready_ ? wet_lamps_ : wet_blank_;
    SDL_BindGPUFragmentStorageTextures(pass, 0, &wet, 1);
}

namespace {
float from_half(Uint16 h) {
    const int e = (h >> 10) & 31, f = h & 1023;
    const float v = e == 0 ? std::ldexp(float(f), -24) : std::ldexp(float(f | 1024), e - 25);
    return (h & 0x8000) ? -v : v;
}
} // namespace

bool ForwardRenderer::request_cover(const std::vector<Item>& items, float x0, float z0, float cell, int side, float low, float high) {
    if (cover_fence_ || side <= 0 || cell <= 0 || !(high > low)) return false;
    const float range = high - low;
    SDL_GPUDevice* device = ctx_.device();
    // Not on the OpenGL ES fallback (its shaders' format private): its reads back are of 8-bit colors alone.
    if (SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_PRIVATE) return false;
    if (!cover_target_ || cover_made_side_ != side) {
        for (SDL_GPUTexture** t : {&cover_target_, &cover_depth_})
            if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
        if (cover_download_) SDL_ReleaseGPUTransferBuffer(device, cover_download_), cover_download_ = nullptr;
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D, ci.width = ci.height = Uint32(side), ci.layer_count_or_depth = 1, ci.num_levels = 1;
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        cover_target_ = SDL_CreateGPUTexture(device, &ci);
        ci.format = ctx_.depth_format(), ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        cover_depth_ = SDL_CreateGPUTexture(device, &ci);
        SDL_GPUTransferBufferCreateInfo ti{};
        ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, ti.size = Uint32(side * side * 8);
        cover_download_ = SDL_CreateGPUTransferBuffer(device, &ti);
        if (!cover_target_ || !cover_depth_ || !cover_download_) {
            LOG_WARN("forward renderer: the drawn world's cover: %s", SDL_GetError());
            return false;
        }
        cover_made_side_ = side;
    }
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    if (!cmd) return false;
    SDL_GPUColorTargetInfo ct{};
    ct.texture = cover_target_, ct.load_op = SDL_GPU_LOADOP_CLEAR, ct.clear_color = {0, 0, 0, 0}, ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dt{};
    dt.texture = cover_depth_, dt.clear_depth = 0, dt.load_op = SDL_GPU_LOADOP_CLEAR, dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
    dt.stencil_load_op = SDL_GPU_LOADOP_CLEAR, dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    if (SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt)) {
        // Straight down over the grid: clip x along the world's x, y against its z, z the height from `low` (1 at
        // the top: reversed depth, the topmost kept). Each texel a cell, rasterized at its middle.
        const float half = cell * float(side) / 2, mx = x0 + half, mz = z0 + half;
        gr::Mat4 m;
        for (int k = 0; k < 16; ++k) m.m[size_t(k)] = 0;
        m.at(0, 0) = 1 / half, m.at(0, 3) = -mx / half;
        m.at(1, 2) = -1 / half, m.at(1, 3) = mz / half;
        m.at(2, 1) = 1 / range, m.at(2, 3) = -low / range;
        m.at(3, 3) = 1;
        Views over{};
        over.count = 1, over.view_proj[0] = over.view_proj[1] = m, over.eye[0] = over.eye[1] = {mx, high, mz};
        // As the ground's heights (prepare_ground): its own motion pipelines, the world's still, opaque meshes alone.
        std::swap(motion_, cover_motion_), std::swap(motion_formats_, cover_motion_formats_), std::swap(motion_views_, cover_motion_views_);
        const bool in_w = motion_depth_in_w_, mark = mark_moving_;
        const std::vector<Was> last = last_at_;
        motion_depth_in_w_ = true, mark_moving_ = false, motion_ground_ = true;
        draw_motion(cmd, pass, items, over, over, gr::Mat4{}, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, ctx_.depth_format(), 1.0f, 1.0f);
        motion_depth_in_w_ = in_w, mark_moving_ = mark, motion_ground_ = false, last_at_ = last;
        std::swap(motion_, cover_motion_), std::swap(motion_formats_, cover_motion_formats_), std::swap(motion_views_, cover_motion_views_);
        SDL_EndGPURenderPass(pass);
    }
    if (SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd)) {
        SDL_GPUTextureRegion src{};
        src.texture = cover_target_, src.w = src.h = Uint32(side), src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = cover_download_;
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);
    }
    cover_fence_ = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    cover_side_ = side, cover_x_ = x0, cover_z_ = z0, cover_cell_ = cell, cover_low_ = low, cover_range_ = range;
    return cover_fence_ != nullptr;
}

bool ForwardRenderer::take_cover(std::vector<float>& heights, float& x0, float& z0, float& cell, int& side) {
    SDL_GPUDevice* device = ctx_.device();
    if (!cover_fence_ || !SDL_QueryGPUFence(device, cover_fence_)) return false;
    SDL_ReleaseGPUFence(device, cover_fence_), cover_fence_ = nullptr;
    const auto* p = static_cast<const Uint16*>(SDL_MapGPUTransferBuffer(device, cover_download_, false));
    if (!p) return false;
    heights.resize(size_t(cover_side_) * size_t(cover_side_));
    // Its first row the grid's (clip y +1 at z0: the target's top row).
    for (size_t k = 0; k < heights.size(); ++k) {
        const float w = from_half(p[k * 4 + 3]);
        heights[k] = w > 0 ? cover_low_ + w * cover_range_ : -1e30f;
    }
    SDL_UnmapGPUTransferBuffer(device, cover_download_);
    x0 = cover_x_, z0 = cover_z_, cell = cover_cell_, side = cover_side_;
    return true;
}

bool ForwardRenderer::make_meter_download() {
    if (meter_download_) return true;
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, ti.size = Uint32(std::max(kMeterSide * kMeterSide * 6, kEyeMeterSide * kEyeMeterSide) * 8);
    meter_download_ = SDL_CreateGPUTransferBuffer(ctx_.device(), &ti);
    return meter_download_ != nullptr;
}

bool ForwardRenderer::request_eye_meter() {
    SDL_GPUDevice* device = ctx_.device();
    if (meter_fence_ || (SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_PRIVATE)) return false; // (as request_cover)
    if (!eye_meter_taken_) {
        eye_meter_wanted_ = true;
        return false;
    }
    eye_meter_taken_ = false;
    if (!make_meter_download()) return false;
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    if (!cmd) return false;
    if (SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd)) {
        SDL_GPUTextureRegion src{};
        src.texture = eye_meter_, src.mip_level = Uint32(kEyeMeterLevels - 1), src.w = src.h = Uint32(kEyeMeterSide), src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = meter_download_;
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);
    }
    meter_fence_ = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    gr::note_gpu_submits(device, 1);
    meter_of_eye_ = true;
    return meter_fence_ != nullptr;
}

void ForwardRenderer::meter_eye(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* picture, int w, int h, const Views& views, const Lighting& light) {
    if (!eye_meter_wanted_ || !cmd || !picture || w <= 0 || h <= 0) return;
    eye_meter_wanted_ = false;
    constexpr Uint32 kSide = Uint32(kEyeMeterSide << (kEyeMeterLevels - 1));
    if (!eye_meter_) {
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D, ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        ci.width = ci.height = kSide, ci.layer_count_or_depth = 1, ci.num_levels = Uint32(kEyeMeterLevels);
        eye_meter_ = SDL_CreateGPUTexture(ctx_.device(), &ci);
        if (!eye_meter_) return;
    }
    // (A texel of it from four pixels, then the mean of 8 x 8: some thousand pixels a texel read back, enough for a mean.)
    SDL_GPUBlitInfo b{};
    b.source.texture = picture, b.source.w = Uint32(w), b.source.h = Uint32(h);
    b.destination.texture = eye_meter_, b.destination.w = b.destination.h = kSide;
    b.load_op = SDL_GPU_LOADOP_DONT_CARE, b.filter = SDL_GPU_FILTER_LINEAR;
    SDL_BlitGPUTexture(cmd, &b);
    SDL_GenerateMipmapsForGPUTexture(cmd, eye_meter_);
    const bool shown = exposed(light, Eyes);
    eye_meter_from_ = {gr::inverse(views.view_proj[0]), views.eye[0], shown ? light.exposure : 0.0f, shown ? light.exposure_curve : 0.0f, output_power(light, Eyes), light.exposure_toe};
    eye_meter_taken_ = true;
}

bool ForwardRenderer::take_eye_meter(std::vector<gr::Vec3>& texels, EyeMeter& from) {
    SDL_GPUDevice* device = ctx_.device();
    if (!meter_of_eye_ || !meter_fence_ || !SDL_QueryGPUFence(device, meter_fence_)) return false;
    SDL_ReleaseGPUFence(device, meter_fence_), meter_fence_ = nullptr, meter_of_eye_ = false;
    const auto* p = static_cast<const Uint16*>(SDL_MapGPUTransferBuffer(device, meter_download_, false));
    if (!p) return false;
    from = eye_meter_from_;
    texels.resize(size_t(kEyeMeterSide * kEyeMeterSide));
    const auto at = [&](size_t k) { return std::pow(std::max(from_half(p[k]), 0.0f), 1.0f / from.power); };
    for (size_t k = 0; k < texels.size(); ++k) texels[k] = {at(k * 4), at(k * 4 + 1), at(k * 4 + 2)};
    SDL_UnmapGPUTransferBuffer(device, meter_download_);
    return true;
}

bool ForwardRenderer::request_meter() {
    if (meter_fence_ || !reflection_ready() || !reflection_texture_) return false;
    SDL_GPUDevice* device = ctx_.device();
    if (SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_PRIVATE) return false; // (as request_cover)
    int level = 0;
    while ((reflection_options_.size >> level) > kMeterSide) ++level;
    const int side = reflection_options_.size >> level;
    const Uint32 face = Uint32(side * side) * SDL_GPUTextureFormatTexelBlockSize(reflection_format_);
    if (!make_meter_download()) return false;
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    if (!cmd) return false;
    if (SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd)) {
        for (int f = 0; f < 6; ++f) {
            SDL_GPUTextureRegion src{};
            src.texture = reflection_texture_, src.mip_level = Uint32(level), src.layer = Uint32(f);
            src.w = src.h = Uint32(side), src.d = 1;
            SDL_GPUTextureTransferInfo dst{};
            dst.transfer_buffer = meter_download_, dst.offset = face * Uint32(f);
            SDL_DownloadFromGPUTexture(copy, &src, &dst);
        }
        SDL_EndGPUCopyPass(copy);
    }
    meter_fence_ = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    gr::note_gpu_submits(device, 1);
    meter_side_ = side;
    return meter_fence_ != nullptr;
}

bool ForwardRenderer::take_meter(std::vector<gr::Vec3>& texels, int& side) {
    SDL_GPUDevice* device = ctx_.device();
    if (meter_of_eye_ || !meter_fence_ || !SDL_QueryGPUFence(device, meter_fence_)) return false;
    SDL_ReleaseGPUFence(device, meter_fence_), meter_fence_ = nullptr;
    const void* p = SDL_MapGPUTransferBuffer(device, meter_download_, false);
    if (!p) return false;
    side = meter_side_;
    texels.resize(size_t(6 * side * side));
    const bool half = reflection_format_ == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    const auto at = [&](size_t k) { return half ? from_half(static_cast<const Uint16*>(p)[k]) : float(static_cast<const Uint8*>(p)[k]) / 255.0f; };
    for (size_t k = 0; k < texels.size(); ++k) texels[k] = {at(k * 4), at(k * 4 + 1), at(k * 4 + 2)};
    SDL_UnmapGPUTransferBuffer(device, meter_download_);
    return true;
}

bool ForwardRenderer::prepare_ground(SDL_GPUCommandBuffer* cmd, const Views& views, const std::vector<Item>& items,
                                     SDL_GPUTextureFormat depth_format) {
    ground_ready_ = false;
    if (ground_levels_ <= 0 || views.count < 1 || !low_sampler_ || !point_sampler_ || lights_grid_[3] <= 0) return false;
    SDL_GPUDevice* device = ctx_.device();
    SDL_GPUTexture** const all[5] = {&ground_lit_, &ground_towards_, &ground_height_, &ground_source_, &ground_depth_};
    if (!ground_lit_ || ground_made_levels_ != ground_levels_ || ground_made_size_ != ground_size_ || ground_depth_format_ != depth_format) {
        for (SDL_GPUTexture** t : all)
            if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        ci.width = ci.height = Uint32(ground_size_), ci.layer_count_or_depth = Uint32(ground_levels_), ci.num_levels = 1;
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        ground_lit_ = SDL_CreateGPUTexture(device, &ci), ground_towards_ = SDL_CreateGPUTexture(device, &ci);
        ground_source_ = SDL_CreateGPUTexture(device, &ci);
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
        ground_height_ = SDL_CreateGPUTexture(device, &ci);
        ci.type = SDL_GPU_TEXTURETYPE_2D, ci.layer_count_or_depth = 1;
        ci.format = depth_format, ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        ground_depth_ = SDL_CreateGPUTexture(device, &ci);
        ground_made_levels_ = ground_levels_, ground_made_size_ = ground_size_, ground_depth_format_ = depth_format;
        for (bool& d : ground_drawn_) d = false;
        bool made = true;
        for (SDL_GPUTexture** t : all) made = made && *t;
        if (!made) {
            LOG_WARN("forward renderer: the lights on the ground's maps: %s", SDL_GetError());
            for (SDL_GPUTexture** t : all)
                if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
            ground_levels_ = 0, ground_failed_ = true;
            return false;
        }
    }
    if (!ground_fill_pipeline_) {
        SDL_GPUShader* vs = ctx_.create_shader(spirv(shaders::light_low_vert_spv, sizeof(shaders::light_low_vert_spv)), true, 0, 0);
        SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::light_low_frag_ground_spv, sizeof(shaders::light_low_frag_ground_spv)), false, 1, 1, 2);
        if (vs && fs) {
            SDL_GPUColorTargetDescription target[3] = {};
            target[0].format = target[1].format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
            target[2].format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs, pi.fragment_shader = fs;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
            pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
            pi.target_info.color_target_descriptions = target, pi.target_info.num_color_targets = 3;
            ground_fill_pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &pi);
        }
        for (SDL_GPUShader* sh : {vs, fs})
            if (sh) SDL_ReleaseGPUShader(device, sh);
        if (!ground_fill_pipeline_) {
            LOG_WARN("forward renderer: the lights on the ground's pipeline: %s", SDL_GetError());
            ground_levels_ = 0, ground_failed_ = true;
            return false;
        }
    }
    const gr::Vec3 eye = (views.eye[0] + views.eye[std::min(views.count, 2) - 1]) * 0.5f;
    constexpr float kBelow = 100, kAbove = 100; // the heights a level's map holds about the eyes when drawn
    for (int level = 0; level < ground_levels_; ++level) {
        const float half = ground_half_ * float(1 << level), side = 2 * half;
        // Its middle on a grid of an eighth of its side (whole texels): drawn again when the eyes move onto another.
        const float step = side / 8;
        const float mx = std::floor(eye.x / step + 0.5f) * step, mz = std::floor(eye.z / step + 0.5f) * step;
        // Straight down over it: clip x along the world's x, y against its z (so not mirrored), z the height from its
        // bottom (1 at its top: reversed depth).
        const auto down = [&](float bottom) {
            gr::Mat4 m;
            for (int k = 0; k < 16; ++k) m.m[size_t(k)] = 0;
            m.at(0, 0) = 1 / half, m.at(0, 3) = -mx / half;
            m.at(1, 2) = -1 / half, m.at(1, 3) = mz / half;
            m.at(2, 1) = 1 / (kBelow + kAbove), m.at(2, 3) = -bottom / (kBelow + kAbove);
            m.at(3, 3) = 1;
            return m;
        };
        if (!ground_drawn_[level] || ground_at_[level][0] != mx || ground_at_[level][1] != mz) {
            const float bottom = eye.y - kBelow;
            SDL_GPUColorTargetInfo ct{};
            ct.texture = ground_source_, ct.layer_or_depth_plane = Uint32(level);
            ct.load_op = SDL_GPU_LOADOP_CLEAR, ct.clear_color = {0, 0, 0, 0}, ct.store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPUDepthStencilTargetInfo dt{};
            dt.texture = ground_depth_, dt.clear_depth = 0, dt.load_op = SDL_GPU_LOADOP_CLEAR, dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
            dt.stencil_load_op = SDL_GPU_LOADOP_CLEAR, dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
            SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
            if (!pass) return false;
            Views over{};
            over.count = 1, over.view_proj[0] = over.view_proj[1] = down(bottom), over.eye[0] = over.eye[1] = eye;
            // Its own motion pipelines (one view; the eyes' are two), the world's still meshes alone, their depth in w.
            std::swap(motion_, ground_motion_), std::swap(motion_formats_, ground_motion_formats_), std::swap(motion_views_, ground_motion_views_);
            const bool in_w = motion_depth_in_w_, mark = mark_moving_;
            const std::vector<Was> last = last_at_;
            motion_depth_in_w_ = true, mark_moving_ = false, motion_ground_ = true;
            draw_motion(cmd, pass, items, over, over, gr::Mat4{}, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, depth_format, 1.0f, 1.0f);
            motion_depth_in_w_ = in_w, mark_moving_ = mark, motion_ground_ = false, last_at_ = last;
            std::swap(motion_, ground_motion_), std::swap(motion_formats_, ground_motion_formats_), std::swap(motion_views_, ground_motion_views_);
            SDL_EndGPURenderPass(pass);
            ground_drawn_[level] = true, ground_at_[level][0] = mx, ground_at_[level][1] = mz, ground_bottom_[level] = bottom;
        }
        // Its lights, each frame: light_low.frag at its texels, from the height drawn there.
        const float bottom = ground_bottom_[level];
        const gr::Vec3 ref{mx, bottom, mz};
        LightLowUniforms u{};
        const gr::Mat4 inv = gr::inverse(down(bottom) * gr::translate(ref));
        for (int k = 0; k < 16; ++k) u.from_clip[0][k] = u.from_clip[1][k] = inv.m[size_t(k)];
        u.eye[0][0] = u.eye[1][0] = ref.x, u.eye[0][1] = u.eye[1][1] = ref.y, u.eye[0][2] = u.eye[1][2] = ref.z, u.eye[0][3] = u.eye[1][3] = 1;
        for (int i = 0; i < 4; ++i) u.lights[i] = lights_grid_[i];
        u.history[1] = float(level);
        // (set_ground_cull) Each eye's four sides about `ref`, a plane a column of to_last, and the margin: two texels.
        if (ground_cull_) {
            for (int v = 0; v < 2; ++v) {
                const Planes planes(views.view_proj[std::min(v, views.count - 1)]);
                for (int i = 0; i < 4; ++i) {
                    const float* q = planes.p[i];
                    u.to_last[v][i * 4 + 0] = q[0], u.to_last[v][i * 4 + 1] = q[1], u.to_last[v][i * 4 + 2] = q[2];
                    u.to_last[v][i * 4 + 3] = float(double(q[3]) + double(q[0]) * ref.x + double(q[1]) * ref.y + double(q[2]) * ref.z);
                }
            }
            u.history[2] = 1, u.history[3] = 4 * half / float(ground_size_);
        }
        SDL_GPUColorTargetInfo ct[3] = {};
        SDL_GPUTexture* const t[3] = {ground_lit_, ground_towards_, ground_height_};
        for (int i = 0; i < 3; ++i)
            ct[i].texture = t[i], ct[i].layer_or_depth_plane = Uint32(level), ct[i].load_op = SDL_GPU_LOADOP_DONT_CARE,
            ct[i].store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, ct, 3, nullptr);
        if (!pass) return false;
        SDL_BindGPUGraphicsPipeline(pass, ground_fill_pipeline_);
        const SDL_GPUTextureSamplerBinding source{ground_source_, point_sampler_};
        SDL_BindGPUFragmentSamplers(pass, 0, &source, 1);
        SDL_BindGPUFragmentStorageBuffers(pass, 0, light_buffers_, 2);
        SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
        ground_corner_[level][0] = mx - half, ground_corner_[level][1] = mz - half;
    }
    ground_eye_[0] = eye.x, ground_eye_[1] = eye.z;
    ground_ready_ = true;
    return true;
}

SDL_GPURenderPass* ForwardRenderer::begin_lights_depth(SDL_GPUCommandBuffer* cmd, int w, int h, int views, SDL_GPUTextureFormat depth) {
    SDL_GPUDevice* device = ctx_.device();
    views = views > 1 ? 2 : 1;
#ifndef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views > 1) return nullptr;
#endif
    low_source_drawn_ = false;
    if (w < 1 || h < 1) return nullptr;
    if (!low_source_ || low_source_w_ != w || low_source_h_ != h || low_source_views_ != views || low_source_format_ != depth) {
        for (SDL_GPUTexture** t : {&low_source_, &low_source_depth_})
            if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        ci.width = Uint32(w), ci.height = Uint32(h), ci.layer_count_or_depth = Uint32(views), ci.num_levels = 1;
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        low_source_ = SDL_CreateGPUTexture(device, &ci);
        ci.format = depth;
        ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        low_source_depth_ = SDL_CreateGPUTexture(device, &ci);
        low_source_w_ = w, low_source_h_ = h, low_source_views_ = views, low_source_format_ = depth;
        if (!low_source_ || !low_source_depth_) {
            LOG_WARN("forward renderer: the lights' own depth targets: %s", SDL_GetError());
            for (SDL_GPUTexture** t : {&low_source_, &low_source_depth_})
                if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
            low_source_w_ = low_source_h_ = low_source_views_ = 0;
            return nullptr;
        }
    }
    SDL_GPUColorTargetInfo mt{};
    mt.texture = low_source_;
    mt.load_op = SDL_GPU_LOADOP_CLEAR;
    mt.clear_color = {0, 0, 0, 0};
    mt.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo md{};
    md.texture = low_source_depth_;
    md.clear_depth = 0;
    md.load_op = SDL_GPU_LOADOP_CLEAR;
    md.store_op = SDL_GPU_STOREOP_DONT_CARE;
    md.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    md.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = nullptr;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
    if (views > 1) pass = SDL_BeginGPURenderPassWithViews(cmd, &mt, 1, &md, 2);
    else
#endif
        pass = SDL_BeginGPURenderPass(cmd, &mt, 1, &md);
    motion_depth_in_w_ = pass != nullptr;
    return pass;
}

bool ForwardRenderer::draw_lights_low(SDL_GPUCommandBuffer* cmd, const Views& views, int drawn_w, int drawn_h) {
    lights_low_on_ = false;
    // What they are added up at: begin_lights_depth's pass this frame, else the motion's.
    const bool own = low_source_drawn_ && low_source_;
    low_source_drawn_ = false;
    SDL_GPUTexture* const source = own ? low_source_ : edge_motion_;
    const int source_w = own ? low_source_w_ : edge_w_, source_h = own ? low_source_h_ : edge_h_;
    if (!source || lights_grid_[3] <= 0 || views.count < 1) return false;
    SDL_GPUDevice* device = ctx_.device();
    const int layers = own ? low_source_views_ : edge_views_;
    if (layers != std::min(views.count, 2)) return false;
    // Its targets, as what they are added up at.
    SDL_GPUTexture** const all[17] = {&low_lit_[0],       &low_lit_[1],       &low_towards_[0],    &low_towards_[1],
                                      &low_depth_[0],     &low_depth_[1],     &low_fresh_lit_,     &low_fresh_towards_,
                                      &low_eye_[0],       &low_eye_[1],       &low_key_[0],        &low_key_[1],
                                      &low_fresh_key_[0], &low_fresh_key_[1], &low_fresh_all_lit_, &low_fresh_all_towards_,
                                      &low_fresh_depth_};
    // Held at a finer grid (set_lights_low_fine), not with a light left out.
    const bool wants_top = low_top_pipeline_ && low_steady_top_pipeline_ && low_top_ > 0.0f;
    const int fine_x = wants_top ? 1 : low_fine_[0], fine_y = wants_top ? 1 : low_fine_[1];
    if (!low_lit_[0] || low_w_ != source_w || low_h_ != source_h || low_layers_ != layers || low_made_fine_[0] != fine_x ||
        low_made_fine_[1] != fine_y) {
        for (SDL_GPUTexture** t : all)
            if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        ci.width = Uint32(source_w), ci.height = Uint32(source_h), ci.layer_count_or_depth = Uint32(layers), ci.num_levels = 1;
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        for (int k = 0; k < 2; ++k) low_lit_[k] = SDL_CreateGPUTexture(device, &ci), low_towards_[k] = SDL_CreateGPUTexture(device, &ci);
        low_fresh_lit_ = SDL_CreateGPUTexture(device, &ci), low_fresh_towards_ = SDL_CreateGPUTexture(device, &ci);
        low_fresh_all_lit_ = SDL_CreateGPUTexture(device, &ci), low_fresh_all_towards_ = SDL_CreateGPUTexture(device, &ci);
        // The depth as half a float: the eyes take a texel within 2% of their depth, and a half's steps are a
        // thousandth of it.
        // (Beside it, the share of the light that is the player's car's own.)
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
        low_fresh_depth_ = SDL_CreateGPUTexture(device, &ci);
        // What the eyes read, at the finer grid where held there.
        ci.width = Uint32(source_w * fine_x), ci.height = Uint32(source_h * fine_y);
        for (int k = 0; k < 2; ++k) low_depth_[k] = SDL_CreateGPUTexture(device, &ci);
        ci.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        for (int k = 0; k < 2; ++k)
            SDL_ReleaseGPUTexture(device, low_lit_[k]), SDL_ReleaseGPUTexture(device, low_towards_[k]),
                low_lit_[k] = SDL_CreateGPUTexture(device, &ci), low_towards_[k] = SDL_CreateGPUTexture(device, &ci);
        ci.width = Uint32(source_w), ci.height = Uint32(source_h);
        // With a light left out: for the eyes, that depth and the light (its number, as a float: whole to 2^24); the
        // key, the depth as half a float beside the light, and its mark.
        ci.format = SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT;
        for (int k = 0; k < 2; ++k) low_eye_[k] = SDL_CreateGPUTexture(device, &ci);
        ci.format = SDL_GPU_TEXTUREFORMAT_R32G32_UINT;
        for (int k = 0; k < 2; ++k) low_key_[k] = SDL_CreateGPUTexture(device, &ci), low_fresh_key_[k] = SDL_CreateGPUTexture(device, &ci);
        low_w_ = source_w, low_h_ = source_h, low_layers_ = layers, low_history_ = low_keys_ = false;
        low_made_fine_[0] = fine_x, low_made_fine_[1] = fine_y, low_tex_w_ = source_w * fine_x, low_tex_h_ = source_h * fine_y;
        bool made = true;
        for (SDL_GPUTexture** t : all) made = made && *t;
        if (!made) {
            LOG_WARN("forward renderer: the lights at low resolution's targets: %s", SDL_GetError());
            for (SDL_GPUTexture** t : all)
                if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
            low_w_ = low_h_ = low_layers_ = low_tex_w_ = low_tex_h_ = 0;
            return false;
        }
    }
    if (!low_pipeline_ && low_pipeline_views_ == layers) return false; // (refused once: not tried each frame)
    if (!low_pipeline_ || low_pipeline_views_ != layers) {
        for (SDL_GPUGraphicsPipeline** p : {&low_pipeline_, &low_steady_pipeline_, &low_top_pipeline_, &low_steady_top_pipeline_, &low_fine_pipeline_})
            if (*p) SDL_ReleaseGPUGraphicsPipeline(device, *p), *p = nullptr;
        SDL_GPUShader* vs =
            layers > 1 ? ctx_.create_shader(spirv(shaders::light_low_vert_multiview_spv, sizeof(shaders::light_low_vert_multiview_spv)), true, 0, 0)
                       : ctx_.create_shader(spirv(shaders::light_low_vert_spv, sizeof(shaders::light_low_vert_spv)), true, 0, 0);
        SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::light_low_frag_spv, sizeof(shaders::light_low_frag_spv)), false, 1, 1, 2);
        SDL_GPUShader* steady =
            ctx_.create_shader(spirv(shaders::light_low_steady_frag_spv, sizeof(shaders::light_low_steady_frag_spv)), false, 7, 1);
        SDL_GPUShader* fs_top = ctx_.create_shader(spirv(shaders::light_low_frag_top_spv, sizeof(shaders::light_low_frag_top_spv)), false, 2, 1, 2);
        SDL_GPUShader* steady_top =
            ctx_.create_shader(spirv(shaders::light_low_steady_top_frag_spv, sizeof(shaders::light_low_steady_top_frag_spv)), false, 9, 1);
        SDL_GPUShader* fine = ctx_.create_shader(spirv(shaders::light_low_fine_frag_spv, sizeof(shaders::light_low_fine_frag_spv)), false, 7, 1);
        if (vs && fs) {
            SDL_GPUColorTargetDescription target[5] = {};
            SDL_GPUGraphicsPipelineCreateInfo pi{};
            pi.vertex_shader = vs;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
            pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
            pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
            pi.target_info.color_target_descriptions = target;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
            if (layers > 1) {
                pi.props = SDL_CreateProperties();
                SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, 2);
            }
#endif
            const auto make = [&](SDL_GPUShader* shader, std::initializer_list<SDL_GPUTextureFormat> formats) -> SDL_GPUGraphicsPipeline* {
                if (!shader) return nullptr;
                Uint32 n = 0;
                for (SDL_GPUTextureFormat f : formats) target[n++].format = f;
                pi.fragment_shader = shader;
                pi.target_info.num_color_targets = n;
                SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(device, &pi);
                if (!p) LOG_WARN("forward renderer: a pipeline of the lights at low resolution: %s", SDL_GetError());
                return p;
            };
            constexpr SDL_GPUTextureFormat rgba = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
            low_pipeline_ = make(fs, {rgba, rgba, SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT});
            low_steady_pipeline_ = make(steady, {rgba, rgba});
            low_top_pipeline_ = make(fs_top, {rgba, rgba, SDL_GPU_TEXTUREFORMAT_R32G32_UINT, rgba, rgba});
            low_steady_top_pipeline_ = make(steady_top, {rgba, rgba, SDL_GPU_TEXTUREFORMAT_R32G32_UINT, SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT});
            low_fine_pipeline_ = make(fine, {rgba, rgba, SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT});
            if (pi.props) SDL_DestroyProperties(pi.props);
        }
        for (SDL_GPUShader* sh : {vs, fs, steady, fs_top, steady_top, fine})
            if (sh) SDL_ReleaseGPUShader(device, sh);
        low_pipeline_views_ = layers;
        if (!low_pipeline_) {
            LOG_WARN("forward renderer: the lights at low resolution's pipeline: %s", SDL_GetError());
            return false;
        }
    }
    if (!low_sampler_) {
        SDL_GPUSamplerCreateInfo si{};
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        low_sampler_ = SDL_CreateGPUSampler(device, &si);
    }
    if (!point_sampler_) {
        SDL_GPUSamplerCreateInfo si{};
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_NEAREST;
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        point_sampler_ = SDL_CreateGPUSampler(device, &si);
    }
    if (!low_sampler_ || !point_sampler_) return false;
    // Held steady (light_low_steady.frag): this frame's added up at a point of each texel (the next of eight spread over
    // it, Halton's 2 and 3), then blended into the last frame's.
    // With a light left out (set_lights_low_top; light_low.frag TOP, light_low_steady_top.frag), that light is put back
    // there where a texel beside it left out another: that pass runs for it alone where they are not held steady.
    const bool top = low_top_pipeline_ && low_steady_top_pipeline_ && low_top_ > 0.0f;
    if (top != low_top_on_) low_history_ = low_keys_ = false; // (the last frame's held in the other's targets)
    // Held at a finer grid (set_lights_low_fine; its targets made so above): light_low_fine.frag in
    // light_low_steady.frag's place, even with each frame's alone (then filtered up to the fine grid).
    const bool fine = !top && (low_made_fine_[0] > 1 || low_made_fine_[1] > 1);
    if (fine && !low_fine_pipeline_) return false;
    const bool blend = (top ? low_steady_top_pipeline_ : fine ? low_fine_pipeline_ : low_steady_pipeline_) && low_share_ < 1.0f;
    const bool steady = blend || top || fine;
    if (!blend) low_history_ = false;
    const int now = low_history_ ? 1 - low_now_ : low_now_, was = 1 - now;
    // The fresh keys flip each frame the light is left out, the last frame's read by light_low.frag.
    const int key_now = low_key_now_ = top && low_keys_ ? 1 - low_key_now_ : low_key_now_, key_was = 1 - key_now;
    LightLowUniforms u{};
    for (int v = 0; v < 2; ++v) {
        // About the eye: the world's own coordinates are too large to invert closely.
        const int from = std::min(v, layers - 1);
        const gr::Mat4 inv = gr::inverse(views.view_proj[from] * gr::translate(views.eye[from]));
        for (int k = 0; k < 16; ++k) u.from_clip[v][k] = inv.m[size_t(k)];
        u.eye[v][0] = views.eye[from].x, u.eye[v][1] = views.eye[from].y, u.eye[v][2] = views.eye[from].z, u.eye[v][3] = 1;
    }
    for (int i = 0; i < 4; ++i) u.lights[i] = lights_grid_[i];
    if (blend) {
        const auto halton = [](unsigned i, unsigned base) {
            float f = 1, r = 0;
            for (; i > 0; i /= base) f /= float(base), r += f * float(i % base);
            return r;
        };
        const unsigned i = low_frame_++ % 8u + 1u;
        u.jitter[0] = halton(i, 2) - 0.5f, u.jitter[1] = halton(i, 3) - 0.5f;
    }
    u.jitter[2] = top ? low_top_ : 0.0f;
    if (top && low_keys_)
        for (int v = 0; v < 2; ++v) {
            const int from = std::min(v, layers - 1);
            const gr::Mat4 m = low_last_view_proj_[from] * gr::translate(low_last_eye_[from]) * gr::translate(views.eye[from] - low_last_eye_[from]);
            for (int k = 0; k < 16; ++k) u.to_last[v][k] = m.m[size_t(k)];
        }
    u.history[0] = top && low_keys_ ? 1.0f : 0.0f;
    const auto draw = [&](SDL_GPUGraphicsPipeline* pipeline, SDL_GPUColorTargetInfo* ct, Uint32 targets,
                          const SDL_GPUTextureSamplerBinding* tb, Uint32 samplers, const void* uniforms, Uint32 size, bool lights) {
        for (Uint32 i = 0; i < targets; ++i) ct[i].load_op = SDL_GPU_LOADOP_DONT_CARE, ct[i].store_op = SDL_GPU_STOREOP_STORE; // (each texel written)
        SDL_GPURenderPass* pass = nullptr;
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (layers > 1) pass = SDL_BeginGPURenderPassWithViews(cmd, ct, targets, nullptr, 2);
        else
#endif
            pass = SDL_BeginGPURenderPass(cmd, ct, targets, nullptr);
        if (!pass) return false;
        SDL_BindGPUGraphicsPipeline(pass, pipeline);
        SDL_BindGPUFragmentSamplers(pass, 0, tb, samplers);
        if (lights) SDL_BindGPUFragmentStorageBuffers(pass, 0, light_buffers_, 2);
        SDL_PushGPUFragmentUniformData(cmd, 0, uniforms, size);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
        return true;
    };
    SDL_GPUColorTargetInfo ct[5] = {};
    ct[0].texture = steady ? low_fresh_lit_ : low_lit_[now], ct[1].texture = steady ? low_fresh_towards_ : low_towards_[now];
    if (top) {
        ct[2].texture = low_fresh_key_[key_now], ct[3].texture = low_fresh_all_lit_, ct[4].texture = low_fresh_all_towards_;
        const SDL_GPUTextureSamplerBinding motion[2] = {{source, point_sampler_}, {low_fresh_key_[key_was], point_sampler_}};
        if (!draw(low_top_pipeline_, ct, 5, motion, 2, &u, sizeof(u), true)) return false;
    } else {
        ct[2].texture = fine ? low_fresh_depth_ : low_depth_[now];
        const SDL_GPUTextureSamplerBinding motion = {source, point_sampler_};
        if (!draw(low_pipeline_, ct, 3, &motion, 1, &u, sizeof(u), true)) return false;
    }
    if (steady) {
        LightSteadyUniforms s{};
        std::memcpy(s.from_clip, u.from_clip, sizeof(s.from_clip));
        for (int v = 0; v < 2; ++v) {
            // The last frame's clip space about its own eye, from this one's: the eyes' small move apart.
            const int from = std::min(v, layers - 1);
            const gr::Mat4 m = low_last_view_proj_[from] * gr::translate(low_last_eye_[from]) *
                               gr::translate(views.eye[from] - low_last_eye_[from]);
            for (int k = 0; k < 16; ++k) s.to_last[v][k] = m.m[size_t(k)];
        }
        // Where the same point about the player's car was: about this frame's eye -> about the car (its middle) -> the
        // last frame's placement -> the last frame's clip space (each step's translation small).
        const bool car = low_car_given_ && low_last_car_given_;
        if (car) {
            const gr::Vec3 now_at = low_car_.transform_point({0, 0, 0}), was_at = low_last_car_.transform_point({0, 0, 0});
            gr::Mat4 now_turn = low_car_, was_turn = low_last_car_;
            for (int r = 0; r < 3; ++r) now_turn.at(r, 3) = 0, was_turn.at(r, 3) = 0;
            const gr::Mat4 turn = was_turn * gr::inverse(now_turn);
            for (int v = 0; v < 2; ++v) {
                const int from = std::min(v, layers - 1);
                const gr::Mat4 m = low_last_view_proj_[from] * gr::translate(low_last_eye_[from]) * gr::translate(was_at - low_last_eye_[from]) *
                                   turn * gr::translate(views.eye[from] - now_at);
                for (int k = 0; k < 16; ++k) s.to_car[v][k] = m.m[size_t(k)];
            }
        }
        s.params[0] = low_share_, s.params[1] = blend && low_history_ ? 1.0f : 0.0f, s.params[2] = car ? 1.0f : 0.0f;
        SDL_GPUColorTargetInfo st[4] = {};
        st[0].texture = low_lit_[now], st[1].texture = low_towards_[now];
        if (top) {
            st[2].texture = low_key_[now], st[3].texture = low_eye_[now];
            const SDL_GPUTextureSamplerBinding tb[9] = {
                {source, point_sampler_},          {low_fresh_lit_, point_sampler_},    {low_fresh_towards_, point_sampler_},
                {low_fresh_key_[key_now], point_sampler_}, {low_lit_[was], point_sampler_},     {low_towards_[was], point_sampler_},
                {low_key_[was], point_sampler_},   {low_fresh_all_lit_, point_sampler_}, {low_fresh_all_towards_, point_sampler_}};
            if (!draw(low_steady_top_pipeline_, st, 4, tb, 9, &s, sizeof(s), false)) return false;
        } else if (fine) {
            LightFineUniforms fu{};
            std::memcpy(fu.from_clip, s.from_clip, sizeof(fu.from_clip));
            std::memcpy(fu.to_last, s.to_last, sizeof(fu.to_last));
            std::memcpy(fu.to_car, s.to_car, sizeof(fu.to_car));
            std::memcpy(fu.params, s.params, sizeof(fu.params));
            fu.fine[0] = u.jitter[0], fu.fine[1] = u.jitter[1], fu.fine[2] = float(low_made_fine_[0]), fu.fine[3] = float(low_made_fine_[1]);
            st[2].texture = low_depth_[now];
            const SDL_GPUTextureSamplerBinding tb[7] = {{source, point_sampler_},             {low_fresh_lit_, point_sampler_},
                                                        {low_fresh_towards_, point_sampler_}, {low_fresh_depth_, point_sampler_},
                                                        {low_lit_[was], point_sampler_},      {low_towards_[was], point_sampler_},
                                                        {low_depth_[was], point_sampler_}};
            if (!draw(low_fine_pipeline_, st, 3, tb, 7, &fu, sizeof(fu), false)) return false;
        } else {
            const SDL_GPUTextureSamplerBinding tb[7] = {{source, point_sampler_},             {low_fresh_lit_, point_sampler_},
                                                        {low_fresh_towards_, point_sampler_}, {low_depth_[now], point_sampler_},
                                                        {low_lit_[was], point_sampler_},      {low_towards_[was], point_sampler_},
                                                        {low_depth_[was], point_sampler_}};
            if (!draw(low_steady_pipeline_, st, 2, tb, 7, &s, sizeof(s), false)) return false;
        }
        for (int v = 0; v < 2; ++v) low_last_view_proj_[v] = views.view_proj[std::min(v, layers - 1)], low_last_eye_[v] = views.eye[std::min(v, layers - 1)];
        low_last_car_ = low_car_, low_last_car_given_ = low_car_given_;
    }
    low_now_ = now, low_history_ = blend, low_keys_ = top, low_top_on_ = top, low_car_given_ = false;
    lights_low_on_ = true, low_drawn_w_ = drawn_w, low_drawn_h_ = drawn_h;
    return true;
}
} // namespace openac::render
