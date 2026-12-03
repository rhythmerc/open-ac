#include "openac/render/forward.h"

#include "openac/render/shaders/generated/forward_frag.h"
#include "openac/render/shaders/generated/forward_vert.h"
#include "openac/render/shaders/generated/forward_vert_multiview.h"
#include "openac/render/shaders/generated/shadow_frag.h"
#include "openac/render/shaders/generated/shadow_frag_cutout.h"
#include "openac/render/shaders/generated/shadow_vert.h"

#include "base/log.h"
#include "scene/model.h"

#include <algorithm>
#include <cmath>

namespace openac::render {

namespace gr = gt3r::render;

namespace {

struct VertexUniforms {
    float view_proj[2][16];
    float model[16];
    float eye_pos[2][4];
};

struct FragmentUniforms {
    float sun[4];
    float ambient[4];
    float material[4];
    float emission[4];
    float target[4];
    float layers[4];
    float scale[4];
};

struct ShadowUniforms {
    float view_proj[3][16];
    float texel[4];
    float shadow[4];
};

struct ShadowVertexUniforms {
    float light_vp[16];
    float model[16];
};

// Towards the sun, metres: how far past a cascade's sphere its map takes casters in (a tall stand's shadow falls far).
constexpr float kCasterReach = 150.0f;

// inverse(view_proj) applied to a clip-space point (x, y, z, 1), divided by w.
gr::Vec3 unproject(const gr::Mat4& inv, float x, float y, float z) {
    float r[4];
    for (int k = 0; k < 4; ++k) r[k] = inv.at(k, 0) * x + inv.at(k, 1) * y + inv.at(k, 2) * z + inv.at(k, 3);
    return {r[0] / r[3], r[1] / r[3], r[2] / r[3]};
}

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

} // namespace

ForwardRenderer::ForwardRenderer(gr::GpuContext& ctx, const Target& target, const ShadowOptions& shadows)
    : ctx_(ctx), target_(target), shadow_options_(shadows) {
    shadow_options_.cascades = std::clamp(shadow_options_.cascades, 1, 3);
    shadow_options_.size = std::max(shadow_options_.size, 0);
    create_shadow_resources();
    const bool mv = target.views > 1;
    SDL_GPUShader* vs = mv ? ctx.create_shader(spirv(shaders::forward_vert_multiview_spv, sizeof(shaders::forward_vert_multiview_spv)), true, 0, 1)
                           : ctx.create_shader(spirv(shaders::forward_vert_spv, sizeof(shaders::forward_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx.create_shader(spirv(shaders::forward_frag_spv, sizeof(shaders::forward_frag_spv)), false, 7, 2);
    if (!vs || !fs) {
        if (vs) SDL_ReleaseGPUShader(ctx.device(), vs);
        if (fs) SDL_ReleaseGPUShader(ctx.device(), fs);
        return;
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
    for (bool blend : {false, true}) {
        SDL_GPUColorTargetDescription color{};
        color.format = target.color;
        if (blend) {
            SDL_GPUColorTargetBlendState& b = color.blend_state;
            b.enable_blend = true;
            b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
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
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; // (the models' winding is not checked yet)
        pi.multisample_state.sample_count = target.samples;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = !blend;
        pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // reversed depth
        pi.target_info.color_target_descriptions = &color;
        pi.target_info.num_color_targets = 1;
        pi.target_info.has_depth_stencil_target = true;
        pi.target_info.depth_stencil_format = target.depth;
        if (mv) {
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER // (the VR builds' SDL: the engine's multiview patch)
            pi.props = SDL_CreateProperties();
            SDL_SetNumberProperty(pi.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, target.views);
#else
            LOG_WARN("forward renderer: this build's SDL has no multiview");
            break;
#endif
        }
        SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(ctx.device(), &pi);
        if (pi.props) SDL_DestroyProperties(pi.props);
        if (!p) LOG_WARN("forward renderer: pipeline: %s", SDL_GetError());
        (blend ? blended_ : opaque_) = p;
    }
    SDL_ReleaseGPUShader(ctx.device(), vs);
    SDL_ReleaseGPUShader(ctx.device(), fs);
}

ForwardRenderer::~ForwardRenderer() {
    SDL_GPUDevice* d = ctx_.device();
    for (SDL_GPUGraphicsPipeline* p : {opaque_, blended_, shadow_opaque_, shadow_cutout_})
        if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    if (shadow_texture_) SDL_ReleaseGPUTexture(d, shadow_texture_);
    if (shadow_sampler_) SDL_ReleaseGPUSampler(d, shadow_sampler_);
}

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
    ci.layer_count_or_depth = on ? Uint32(shadow_options_.cascades) : 1;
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

void ForwardRenderer::draw_shadows(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views, const Lighting& light,
                                   Stats* stats) {
    shadow_frame_.cascades = 0;
    if (!shadows()) return;
    const int nviews = views.count > 1 ? 2 : 1;
    const int size = shadow_options_.size;
    // Each view's near-plane corners and its forward axis: a slice of the view from depth a to b has its corners
    // along the rays from the eye through these.
    gr::Vec3 corner[2][4], forward[2];
    for (int v = 0; v < nviews; ++v) {
        const gr::Mat4 inv = gr::inverse(views.view_proj[v]);
        const Planes planes(views.view_proj[v]);
        forward[v] = gr::normalize({planes.p[5][0], planes.p[5][1], planes.p[5][2]}); // the near plane's inside: ahead
        for (int k = 0; k < 4; ++k) corner[v][k] = unproject(inv, (k & 1) ? 1.0f : -1.0f, (k & 2) ? 1.0f : -1.0f, 1.0f);
    }
    const gr::Vec3 l = gr::normalize(light.sun);
    const gr::Vec3 right = gr::normalize(gr::cross(std::fabs(l.y) > 0.99f ? gr::Vec3{0, 0, 1} : gr::Vec3{0, 1, 0}, l));
    const gr::Vec3 up = gr::cross(l, right);
    float near = 0;
    for (int i = 0; i < shadow_options_.cascades; ++i) {
        const float far = shadow_options_.distance[i];
        // The sphere around the slice [near, far] of every view.
        gr::Vec3 pts[16];
        int n = 0;
        gr::Vec3 centre{};
        for (int v = 0; v < nviews; ++v)
            for (int k = 0; k < 4; ++k) {
                const gr::Vec3 ray = corner[v][k] - views.eye[v];
                const float depth = std::max(gr::dot(ray, forward[v]), 1e-6f);
                for (float d : {std::max(near, depth), far}) {
                    pts[n] = views.eye[v] + ray * (d / depth);
                    centre = centre + pts[n++];
                }
            }
        centre = centre * (1.0f / float(n));
        float radius = 0;
        for (int k = 0; k < n; ++k) radius = std::max(radius, gr::length(pts[k] - centre));
        radius = std::ceil(radius * 4.0f) / 4.0f; // steady from frame to frame while the view only turns
        near = far;
        // The map's frame: across it `right` and `up`, its depth along -l; the centre moved by whole texels so the
        // map's texels stay where they are on the ground as the view moves.
        const float texel = 2.0f * radius / float(size);
        const float cx = std::floor(gr::dot(centre, right) / texel) * texel, cy = std::floor(gr::dot(centre, up) / texel) * texel;
        const float top = gr::dot(centre, l) + radius + kCasterReach, range = 2.0f * radius + kCasterReach;
        gr::Mat4 m;
        m.m.fill(0);
        const gr::Vec3 rows[3] = {right * (1.0f / radius), up * (1.0f / radius), l * (-1.0f / range)};
        const float offsets[3] = {-cx / radius, -cy / radius, top / range};
        for (int r = 0; r < 3; ++r) {
            m.at(r, 0) = rows[r].x, m.at(r, 1) = rows[r].y, m.at(r, 2) = rows[r].z, m.at(r, 3) = offsets[r];
        }
        m.at(3, 3) = 1;
        shadow_frame_.view_proj[i] = m;
        shadow_frame_.texel[i] = texel;

        SDL_GPUDepthStencilTargetInfo dt{};
        dt.texture = shadow_texture_;
        dt.layer = Uint8(i);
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
                if (!item.model || !item.model->valid()) continue;
                const SDL_GPUBufferBinding vbuf{item.model->vertex_buffer(), 0};
                SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
                const SDL_GPUBufferBinding ibuf{item.model->index_buffer(), 0};
                SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                const auto& meshes = item.model->meshes();
                const auto& textures = item.model->textures();
                for (size_t mi = 0; mi < meshes.size(); ++mi) {
                    const gr::GpuModel::MeshInfo& mesh = meshes[mi];
                    if (mesh.lod != 0) continue;
                    if (item.surfaces && mi < item.surfaces->size() && !(*item.surfaces)[mi].casts_shadows) continue;
                    bool any = false;
                    for (const gt3r::scene::Primitive& p : mesh.primitives)
                        any = any || (!(p.flags & gt3r::scene::kAlphaBlend) && ((p.flags & gt3r::scene::kAlphaTest) != 0) == cutout);
                    if (!any) continue;
                    const gr::Mat4 world = item.placement * mesh.transform;
                    const gr::Vec3 c = world.transform_point(mesh.center);
                    const float x = std::fabs(gr::dot(c, right) - cx), y = std::fabs(gr::dot(c, up) - cy), z = top - gr::dot(c, l);
                    if (x > radius + mesh.radius || y > radius + mesh.radius || z < -mesh.radius || z > range + mesh.radius) {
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
                            const float ref[4] = {p.alpha_ref >= 0 ? p.alpha_ref : 0.5f, 0, 0, 0};
                            SDL_PushGPUFragmentUniformData(cmd, 0, ref, sizeof(ref));
                        }
                        SDL_DrawGPUIndexedPrimitives(pass, p.index_count, 1, mesh.index_offset + p.first_index, mesh.vertex_offset, 0);
                        if (stats) ++stats->shadow_draws;
                    }
                }
            }
        }
        SDL_EndGPURenderPass(pass);
        shadow_frame_.cascades = i + 1;
    }
}

void ForwardRenderer::draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const std::vector<Item>& items, const Views& views,
                           const Lighting& light, Stats* stats) {
    if (!valid()) return;
    const int nviews = views.count > 1 ? 2 : 1;
    const Planes planes[2] = {Planes(views.view_proj[0]), Planes(views.view_proj[nviews - 1])};
    const gr::Vec3 centre = nviews > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    opaque_queue_.clear();
    blended_queue_.clear();
    for (const Item& item : items) {
        if (!item.model || !item.model->valid()) continue;
        for (const gr::GpuModel::MeshInfo& mesh : item.model->meshes()) {
            if (mesh.lod != 0) continue;
            const gr::Mat4 world = item.placement * mesh.transform;
            const gr::Vec3 c = world.transform_point(mesh.center);
            bool visible = false;
            for (int v = 0; v < nviews && !visible; ++v) visible = !planes[v].sphere_outside(c, mesh.radius);
            if (!visible) {
                if (stats) ++stats->culled;
                continue;
            }
            bool opaque = false, blended = false;
            for (const gt3r::scene::Primitive& p : mesh.primitives)
                ((p.flags & gt3r::scene::kAlphaBlend) ? blended : opaque) = true;
            const Queued q{&item, &mesh, world, gr::length(c - centre), int(&mesh - item.model->meshes().data())};
            if (opaque) opaque_queue_.push_back(q);
            if (blended) blended_queue_.push_back(q);
        }
    }
    std::sort(blended_queue_.begin(), blended_queue_.end(), [](const Queued& a, const Queued& b) { return a.distance > b.distance; });
    ShadowUniforms su{};
    for (int i = 0; i < shadow_frame_.cascades; ++i) {
        for (int k = 0; k < 16; ++k) su.view_proj[i][k] = shadow_frame_.view_proj[i].m[size_t(k)];
        su.texel[i] = shadow_frame_.texel[i];
    }
    const float reach = shadow_options_.distance[std::max(shadow_options_.cascades, 1) - 1];
    su.shadow[0] = float(shadow_frame_.cascades);
    su.shadow[1] = 1.0f / float(std::max(shadow_options_.size, 1));
    su.shadow[2] = reach * 0.85f, su.shadow[3] = reach;
    SDL_PushGPUFragmentUniformData(cmd, 1, &su, sizeof(su));
    const SDL_GPUTextureSamplerBinding shadow_binding{shadow_texture_, shadow_sampler_};
    const gr::GpuModel* bound = nullptr;
    for (bool blend : {false, true}) {
        SDL_BindGPUGraphicsPipeline(pass, blend ? blended_ : opaque_);
        SDL_BindGPUFragmentSamplers(pass, 6, &shadow_binding, 1);
        bound = nullptr; // (rebinding after a pipeline change keeps the buffers' state obvious)
        for (const Queued& q : blend ? blended_queue_ : opaque_queue_) {
            if (q.item->model != bound) {
                bound = q.item->model;
                const SDL_GPUBufferBinding vbuf{bound->vertex_buffer(), 0};
                SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
                const SDL_GPUBufferBinding ibuf{bound->index_buffer(), 0};
                SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            }
            draw_mesh(cmd, pass, q, blend, views, light, stats);
        }
    }
}

void ForwardRenderer::draw_mesh(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Queued& q, bool blend, const Views& views,
                                const Lighting& light, Stats* stats) {
    VertexUniforms vu{};
    for (int v = 0; v < 2; ++v) {
        const int src = views.count > 1 ? v : 0;
        for (int k = 0; k < 16; ++k) vu.view_proj[v][k] = views.view_proj[src].m[size_t(k)];
        vu.eye_pos[v][0] = views.eye[src].x, vu.eye_pos[v][1] = views.eye[src].y, vu.eye_pos[v][2] = views.eye[src].z;
    }
    for (int k = 0; k < 16; ++k) vu.model[k] = q.world.m[size_t(k)];
    SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
    if (stats) ++stats->meshes;
    const gr::Vec3 sun = gr::normalize(light.sun);
    const auto& textures = q.item->model->textures();
    auto binding = [&](int texture, bool repeat) {
        const bool textured = texture >= 0 && size_t(texture) < textures.size() && textures[size_t(texture)].texture;
        const gr::GpuModel::TextureInfo* t = textured ? &textures[size_t(texture)] : nullptr;
        return SDL_GPUTextureSamplerBinding{t ? t->texture : ctx_.white_texture(),
                                            ctx_.sampler(!repeat && t && t->clamp_u, !repeat && t && t->clamp_v, t && t->no_mips)};
    };
    const std::vector<MeshSurface>* surfaces = q.item->surfaces;
    const MeshSurface* surface = surfaces && size_t(q.index) < surfaces->size() ? &(*surfaces)[size_t(q.index)] : nullptr;
    if (surface && !surface->layered()) surface = nullptr;
    for (const gt3r::scene::Primitive& p : q.mesh->primitives) {
        if (((p.flags & gt3r::scene::kAlphaBlend) != 0) != blend || p.index_count == 0) continue;
        SDL_GPUTextureSamplerBinding tb[6];
        tb[0] = binding(p.texture, false);
        tb[1] = binding(surface ? surface->mask : -1, false);
        for (int k = 0; k < 4; ++k) tb[2 + k] = binding(surface ? surface->detail[k] : -1, true); // details tile
        SDL_BindGPUFragmentSamplers(pass, 0, tb, 6);
        const gt3r::scene::Material& m = p.material;
        FragmentUniforms fu{};
        fu.sun[0] = sun.x, fu.sun[1] = sun.y, fu.sun[2] = sun.z, fu.sun[3] = light.sun_strength;
        fu.ambient[0] = light.ambient.x, fu.ambient[1] = light.ambient.y, fu.ambient[2] = light.ambient.z;
        fu.material[0] = m.valid ? m.ambient[0] : 1.0f;
        fu.material[1] = m.valid ? m.diffuse[0] : 1.0f;
        fu.material[2] = m.valid ? m.specular[0] : 0.0f;
        fu.material[3] = m.valid ? m.shininess : 1.0f;
        fu.emission[0] = m.emission[0], fu.emission[1] = m.emission[1], fu.emission[2] = m.emission[2];
        fu.emission[3] = (p.flags & gt3r::scene::kAlphaTest) ? (p.alpha_ref >= 0 ? p.alpha_ref : 0.5f) : -1.0f;
        fu.target[0] = target_.srgb ? 1.0f : 0.0f;
        fu.target[1] = blend ? 1.0f : 0.0f;
        fu.layers[0] = !surface ? 0.0f : surface->mask >= 0 ? 2.0f : 1.0f;
        fu.layers[1] = surface ? surface->gain : 1.0f;
        for (int k = 0; k < 4; ++k) fu.scale[k] = surface ? surface->scale[k] : 1.0f;
        SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof(fu));
        SDL_DrawGPUIndexedPrimitives(pass, p.index_count, 1, q.mesh->index_offset + p.first_index, q.mesh->vertex_offset, 0);
        if (stats) ++stats->draws;
    }
}

} // namespace openac::render
