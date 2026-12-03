#include "openac/render/forward.h"

#include "openac/render/shaders/generated/forward_frag.h"
#include "openac/render/shaders/generated/forward_vert.h"
#include "openac/render/shaders/generated/forward_vert_multiview.h"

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
};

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

ForwardRenderer::ForwardRenderer(gr::GpuContext& ctx, const Target& target) : ctx_(ctx), target_(target) {
    const bool mv = target.views > 1;
    SDL_GPUShader* vs = mv ? ctx.create_shader(spirv(shaders::forward_vert_multiview_spv, sizeof(shaders::forward_vert_multiview_spv)), true, 0, 1)
                           : ctx.create_shader(spirv(shaders::forward_vert_spv, sizeof(shaders::forward_vert_spv)), true, 0, 1);
    SDL_GPUShader* fs = ctx.create_shader(spirv(shaders::forward_frag_spv, sizeof(shaders::forward_frag_spv)), false, 1, 1);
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
    if (opaque_) SDL_ReleaseGPUGraphicsPipeline(ctx_.device(), opaque_);
    if (blended_) SDL_ReleaseGPUGraphicsPipeline(ctx_.device(), blended_);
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
            const Queued q{&item, &mesh, world, gr::length(c - centre)};
            if (opaque) opaque_queue_.push_back(q);
            if (blended) blended_queue_.push_back(q);
        }
    }
    std::sort(blended_queue_.begin(), blended_queue_.end(), [](const Queued& a, const Queued& b) { return a.distance > b.distance; });
    const gr::GpuModel* bound = nullptr;
    for (bool blend : {false, true}) {
        SDL_BindGPUGraphicsPipeline(pass, blend ? blended_ : opaque_);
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
    for (const gt3r::scene::Primitive& p : q.mesh->primitives) {
        if (((p.flags & gt3r::scene::kAlphaBlend) != 0) != blend || p.index_count == 0) continue;
        const bool textured = p.texture >= 0 && size_t(p.texture) < textures.size() && textures[size_t(p.texture)].texture;
        const gr::GpuModel::TextureInfo* t = textured ? &textures[size_t(p.texture)] : nullptr;
        const SDL_GPUTextureSamplerBinding tb{t ? t->texture : ctx_.white_texture(),
                                              ctx_.sampler(t && t->clamp_u, t && t->clamp_v, t && t->no_mips)};
        SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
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
        SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof(fu));
        SDL_DrawGPUIndexedPrimitives(pass, p.index_count, 1, q.mesh->index_offset + p.first_index, q.mesh->vertex_offset, 0);
        if (stats) ++stats->draws;
    }
}

} // namespace openac::render
