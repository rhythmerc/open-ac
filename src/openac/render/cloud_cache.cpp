#include "openac/render/cloud_cache.h"

#include "openac/render/shaders/generated/cloud_march_frag.h"
#include "openac/render/shaders/generated/sky_vert.h"

#include "base/log.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace openac::render {

namespace {

gr::ShaderCode spirv(const unsigned char* code, size_t size) { return {code, size, nullptr, nullptr, nullptr, nullptr}; }

struct SkyVertexUniforms {
    float inverse_view_proj[2][16];
};

struct CloudMarchUniforms {
    float weather[4];
    float layer[4];
    float map[4];
    float shape[4];
    float detail[4];
    float to_light[4];
    float light[4];
    float ambient_top[4];
    float ambient_bottom[4];
    float haze[4];
    float frame[4];
};

// How the weather's light lights the clouds (display space, fitted by eye, docs/CLOUDS.md): the light (the sun's or
// the moon's) times kLight; the sky's light on the layer's top, kAmbient of the ambient light and kSkyLight of the
// sky's colour half way up, and kFloor of that on its floor.
constexpr float kLight = 0.22f, kAmbient = 0.18f, kSkyLight = 0.2f, kFloor = 0.5f;
constexpr float kBrightest = 3.5f;
constexpr int kSteps = 12;           // through the layer
constexpr float kFarthest = 80000;   // metres marched at most (about 1 degree above the horizon)
constexpr float kHaze = 1 / 30000.0f; // far clouds into the horizon's colour: most of the way 30 km out
constexpr float kWear = 0.35f;       // how far the detail wears the heaps' edges
// Each band drawn again goes into what it held by this share (a running mean of the steps' starts, which move each
// time), so the march's few steps smooth out over a few refreshes; a jump takes the new alone.
constexpr float kKeepNew = 0.25f;

// The next mip level of RGBA8 texels: each the mean of the 2 x 2 (x 2) below it.
std::vector<uint32_t> halved(const std::vector<uint32_t>& t, int side, bool cube) {
    const int h = side / 2, depth = cube ? h : 1;
    std::vector<uint32_t> out(size_t(h) * size_t(h) * size_t(depth));
    for (int z = 0; z < depth; ++z)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < h; ++x) {
                unsigned sum[4] = {};
                for (int k = 0; k < (cube ? 8 : 4); ++k) {
                    const size_t at = (size_t(2 * z + (k >> 2)) * size_t(side) + size_t(2 * y + ((k >> 1) & 1))) * size_t(side) + size_t(2 * x + (k & 1));
                    for (int c = 0; c < 4; ++c) sum[c] += (t[at] >> (8 * c)) & 255u;
                }
                uint32_t v = 0;
                for (int c = 0; c < 4; ++c) v |= ((sum[c] + (cube ? 4u : 2u)) / (cube ? 8u : 4u)) << (8 * c);
                out[(size_t(z) * size_t(h) + size_t(y)) * size_t(h) + size_t(x)] = v;
            }
    return out;
}
int levels_of(int side) {
    int n = 1;
    while (side > 1) side /= 2, ++n;
    return n;
}

gr::Vec3 min1(const gr::Vec3& v) { return {std::min(v.x, 1.0f), std::min(v.y, 1.0f), std::min(v.z, 1.0f)}; }
void put(float out[4], const gr::Vec3& v, float w = 0) { out[0] = v.x, out[1] = v.y, out[2] = v.z, out[3] = w; }

} // namespace

CloudCache::CloudCache(gr::GpuContext& ctx) : ctx_(ctx) {}

CloudCache::~CloudCache() {
    SDL_GPUDevice* d = ctx_.device();
    for (SDL_GPUTexture* t : {cube_, shape_, map_})
        if (t) SDL_ReleaseGPUTexture(d, t);
    if (repeat_) SDL_ReleaseGPUSampler(d, repeat_);
    if (pipeline_) SDL_ReleaseGPUGraphicsPipeline(d, pipeline_);
}

bool CloudCache::make(const CloudSky& sky) {
    SDL_GPUDevice* device = ctx_.device();
    const int size = std::clamp(sky.size, 16, 2048);
    if (!cube_ || size_ != size) {
        if (cube_) SDL_ReleaseGPUTexture(device, cube_), cube_ = nullptr;
        // Half floats where the device draws into and samples them (the clouds' light goes past white), else bytes.
        const SDL_GPUTextureUsageFlags usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        format_ = SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTURETYPE_CUBE, usage)
                      ? SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT
                      : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUTextureCreateInfo ci{};
        ci.type = SDL_GPU_TEXTURETYPE_CUBE;
        ci.format = format_;
        ci.usage = usage;
        ci.width = ci.height = Uint32(size);
        ci.layer_count_or_depth = 6;
        ci.num_levels = 1;
        cube_ = SDL_CreateGPUTexture(device, &ci);
        size_ = cube_ ? size : 0;
        drawn_ = false;
        if (pipeline_) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_), pipeline_ = nullptr; // (its format may differ)
    }
    if (!repeat_) {
        SDL_GPUSamplerCreateInfo si{};
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
        si.max_lod = 16;
        repeat_ = SDL_CreateGPUSampler(device, &si);
    }
    if (!pipeline_ && cube_) {
        SDL_GPUShader* vs = ctx_.create_shader(spirv(shaders::sky_vert_spv, sizeof(shaders::sky_vert_spv)), true, 0, 1);
        SDL_GPUShader* fs = ctx_.create_shader(spirv(shaders::cloud_march_frag_spv, sizeof(shaders::cloud_march_frag_spv)), false, 2, 1);
        if (vs && fs) {
            SDL_GPUColorTargetDescription color{};
            color.format = format_;
            SDL_GPUColorTargetBlendState& b = color.blend_state; // (kKeepNew)
            b.enable_blend = true;
            b.src_color_blendfactor = b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_CONSTANT_COLOR;
            b.dst_color_blendfactor = b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR;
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
            pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &pi);
        }
        for (SDL_GPUShader* sh : {vs, fs})
            if (sh) SDL_ReleaseGPUShader(device, sh);
    }
    return cube_ && repeat_ && pipeline_;
}

bool CloudCache::upload(SDL_GPUCommandBuffer* cmd, const CloudTextures& t) {
    SDL_GPUDevice* device = ctx_.device();
    for (SDL_GPUTexture** tex : {&shape_, &map_})
        if (*tex) SDL_ReleaseGPUTexture(device, *tex), *tex = nullptr;
    textures_id_ = 0;
    if (t.shape.empty() || t.map.empty()) return false;
    // Each texture with its mip levels (made here: far clouds read coarser levels, or their noise shimmers).
    struct Level {
        SDL_GPUTexture* texture;
        int level, side;
        bool cube;
        std::vector<uint32_t> texels;
    };
    std::vector<Level> levels;
    SDL_GPUTextureCreateInfo ci{};
    ci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.type = SDL_GPU_TEXTURETYPE_3D;
    ci.width = ci.height = ci.layer_count_or_depth = Uint32(t.shape_size);
    ci.num_levels = Uint32(levels_of(t.shape_size));
    shape_ = SDL_CreateGPUTexture(device, &ci);
    ci.type = SDL_GPU_TEXTURETYPE_2D;
    ci.width = ci.height = Uint32(t.map_size);
    ci.layer_count_or_depth = 1;
    ci.num_levels = Uint32(levels_of(t.map_size));
    map_ = SDL_CreateGPUTexture(device, &ci);
    if (!shape_ || !map_) return false;
    for (int l = 0, side = t.shape_size; side >= 1; ++l, side /= 2)
        levels.push_back({shape_, l, side, true, l == 0 ? t.shape : halved(levels.back().texels, side * 2, true)});
    const size_t first_map = levels.size();
    for (int l = 0, side = t.map_size; side >= 1; ++l, side /= 2)
        levels.push_back({map_, l, side, false, l == 0 ? t.map : halved(levels.back().texels, side * 2, false)});
    (void)first_map;
    size_t bytes = 0;
    for (const Level& l : levels) bytes += l.texels.size() * 4;
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = Uint32(bytes);
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device, &ti);
    unsigned char* mapped = tb ? static_cast<unsigned char*>(SDL_MapGPUTransferBuffer(device, tb, false)) : nullptr;
    if (!mapped) {
        if (tb) SDL_ReleaseGPUTransferBuffer(device, tb);
        return false;
    }
    size_t at = 0;
    for (const Level& l : levels) std::memcpy(mapped + at, l.texels.data(), l.texels.size() * 4), at += l.texels.size() * 4;
    SDL_UnmapGPUTransferBuffer(device, tb);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    at = 0;
    for (const Level& l : levels) {
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = tb;
        src.offset = Uint32(at);
        src.pixels_per_row = src.rows_per_layer = Uint32(l.side);
        SDL_GPUTextureRegion dst{};
        dst.texture = l.texture;
        dst.mip_level = Uint32(l.level);
        dst.w = dst.h = Uint32(l.side);
        dst.d = l.cube ? Uint32(l.side) : 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, false);
        at += l.texels.size() * 4;
    }
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUTransferBuffer(device, tb); // (once the GPU is done with it)
    textures_id_ = t.id, t_shape_side_ = t.shape_size, t_map_side_ = t.map_size;
    return true;
}

void CloudCache::update(SDL_GPUCommandBuffer* cmd, const CloudSky& sky, const Lighting& light, const gr::Vec3& eyes) {
    texels_ = 0;
    if (failed_ || !cmd || !sky.textures) return;
    if (!make(sky)) {
        LOG_WARN("procedural clouds: %s", SDL_GetError());
        failed_ = true;
        return;
    }
    bool all = !drawn_;
    if (textures_id_ != sky.textures->id) {
        if (!upload(cmd, *sky.textures)) {
            LOG_WARN("procedural clouds: their noise: %s", SDL_GetError());
            failed_ = true;
            return;
        }
        all = true;
    }
    const Lighting::Sky& s = light.sky;
    const gr::Vec3 to_light = gr::dot(s.cloud_light_dir, s.cloud_light_dir) > 0 ? gr::normalize(s.cloud_light_dir) : gr::normalize(light.sun);
    // A jump (not a drift): the weather changed (but its wind and rain), the light turned more than 2 degrees or changed by a
    // fifth in a frame (the clock set, not running), the eyes moved a kilometre (a new place).
    CloudWeather w = sky.weather, was = weather_;
    w.wind = was.wind, w.wind_heading = was.wind_heading, w.rain = was.rain;
    const float light_change = gr::length(s.cloud_light - light_) / std::max(gr::length(light_), 0.05f);
    if (!(w == was) || gr::dot(to_light, to_light_) < 0.99939f || light_change > 0.2f || gr::length(eyes - eyes_) > 1000) all = true;
    weather_ = sky.weather, to_light_ = to_light, light_ = s.cloud_light, eyes_ = eyes;

    CloudMarchUniforms u{};
    const CloudWeather& cw = sky.weather;
    u.weather[0] = cw.coverage, u.weather[1] = cw.type, u.weather[2] = cw.density * kCloudExtinction, u.weather[3] = float(kSteps);
    u.layer[0] = cw.base, u.layer[1] = std::max(cw.thickness, 1.0f), u.layer[2] = CloudTextures::kPlanet, u.layer[3] = kFarthest;
    const CloudSky::Offsets o = sky.offsets(double(eyes.x), double(eyes.z));
    u.map[0] = o.map[0], u.map[1] = o.map[1], u.map[2] = 1 / CloudTextures::kMapPeriod;
    u.shape[0] = o.shape[0], u.shape[1] = o.shape[1], u.shape[2] = 1 / CloudTextures::kShapePeriod;
    u.detail[0] = o.detail[0], u.detail[1] = o.detail[1], u.detail[2] = 1 / CloudTextures::kDetailPeriod, u.detail[3] = kWear;
    put(u.to_light, to_light);
    // (A low sun's colour is far brighter than a high one's in AC's weathers, 9 against 3.3 in 3_clear's: the clouds
    // take it at most as bright as kBrightest, its hue kept, or a sunset's would be white.)
    const float brightest = std::max({s.cloud_light.x, s.cloud_light.y, s.cloud_light.z});
    put(u.light, s.cloud_light * (kLight * (brightest > kBrightest ? kBrightest / brightest : 1.0f)));
    const gr::Vec3 sky_light = min1((s.horizon + s.overhead) * 0.75f); // (sky.glsl: 1.5 x the horizon's going to overhead's)
    const gr::Vec3 top = s.ambient * kAmbient + sky_light * kSkyLight;
    put(u.ambient_top, top);
    put(u.ambient_bottom, top * kFloor);
    put(u.haze, min1(s.horizon * 1.5f), kHaze);
    // The steps' start moves each refresh (by the golden ratio's share), so their mean smooths.
    ++refreshes_;
    u.frame[0] = all ? 0.0f : std::fmod(0.618034f * float(refreshes_ % 1024), 1.0f);
    u.frame[1] = 1.5707963f / float(size_); // a texel's angle across, radians
    u.frame[2] = float(t_shape_side_);
    u.frame[3] = float(t_map_side_);

    const int slices = std::clamp(sky.slices, 1, size_);
    const int total = 6 * slices, count = all ? total : 6;
    const int first = all ? 0 : next_band_;
    next_band_ = all ? 0 : (next_band_ + count) % total;
    const SDL_GPUTextureSamplerBinding textures[2] = {{map_, repeat_}, {shape_, repeat_}};
    for (int k = 0; k < count;) {
        // The bands from here on in the same face, together.
        const int band = (first + k) % total, face = band / slices, from = band % slices;
        const int to = from + std::min(count - k, slices - from);
        k += to - from;
        // The face straight down (-y) has none: drawn (cleared) the first time alone.
        if (face == 3 && drawn_) continue;
        const int row0 = from * size_ / slices, row1 = to * size_ / slices;
        SDL_GPUColorTargetInfo ct{};
        ct.texture = cube_;
        ct.layer_or_depth_plane = Uint32(face);
        ct.load_op = drawn_ ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        if (!pass) return;
        SDL_BindGPUGraphicsPipeline(pass, pipeline_);
        const float keep = all ? 1.0f : kKeepNew;
        SDL_SetGPUBlendConstants(pass, SDL_FColor{keep, keep, keep, keep});
        const SDL_Rect scissor{0, row0, size_, row1 - row0};
        SDL_SetGPUScissor(pass, &scissor);
        SkyVertexUniforms vu{};
        const gr::Mat4 inv = gr::inverse(cube_face(face, {0, 0, 0}, 0.05f));
        for (int v = 0; v < 2; ++v)
            for (int i = 0; i < 16; ++i) vu.inverse_view_proj[v][i] = inv.m[size_t(i)];
        SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
        SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u));
        SDL_BindGPUFragmentSamplers(pass, 0, textures, 2);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
        texels_ += size_ * (row1 - row0);
    }
    if (all) drawn_ = true;
}

} // namespace openac::render
