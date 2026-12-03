#include "openac/render/forward.h"

#include "openac/render/shaders/generated/forward_frag.h"
#include "openac/render/shaders/generated/forward_vert.h"
#include "openac/render/shaders/generated/forward_vert_multiview.h"

#include "base/log.h"
#include "scene/model.h"

#include <cmath>

namespace openac::render {

namespace gr = gt3r::render;

namespace {

struct VertexUniforms {
    float view_proj[2][16];
    float model[16];
    float eye[4];
};

struct FragmentUniforms {
    float sun[4];
    float ambient[4];
    float material[4];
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

void ForwardRenderer::draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const gr::GpuModel& model,
                           const gr::Mat4& model_to_world, const gr::Mat4 view_proj[2], int eye, Stats* stats) {
    if (!valid() || !model.valid()) return;
    const SDL_GPUBufferBinding vbuf{model.vertex_buffer(), 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vbuf, 1);
    const SDL_GPUBufferBinding ibuf{model.index_buffer(), 0};
    SDL_BindGPUIndexBuffer(pass, &ibuf, SDL_GPU_INDEXELEMENTSIZE_32BIT);

    const gr::Vec3 sun = gr::normalize(gr::Vec3{0.35f, 0.85f, 0.4f});
    const auto& textures = model.textures();
    for (bool blend : {false, true}) {
        SDL_BindGPUGraphicsPipeline(pass, blend ? blended_ : opaque_);
        for (const gr::GpuModel::MeshInfo& mesh : model.meshes()) {
            if (mesh.lod != 0) continue;
            bool any = false;
            for (const gt3r::scene::Primitive& p : mesh.primitives)
                any = any || ((p.flags & gt3r::scene::kAlphaBlend) != 0) == blend;
            if (!any) continue;
            VertexUniforms vu{};
            const gr::Mat4 m = model_to_world * mesh.transform;
            // Multiview: both eyes' matrices, gl_ViewIndex picks; one view: this pass's eye's, in [0].
            for (int v = 0; v < 2; ++v) {
                const gr::Mat4& vp = view_proj[target_.views > 1 ? v : (eye == 1 ? 1 : 0)];
                for (int k = 0; k < 16; ++k) vu.view_proj[v][k] = vp.m[size_t(k)];
            }
            for (int k = 0; k < 16; ++k) vu.model[k] = m.m[size_t(k)];
            SDL_PushGPUVertexUniformData(cmd, 0, &vu, sizeof(vu));
            for (const gt3r::scene::Primitive& p : mesh.primitives) {
                if (((p.flags & gt3r::scene::kAlphaBlend) != 0) != blend || p.index_count == 0) continue;
                const bool textured = p.texture >= 0 && size_t(p.texture) < textures.size() && textures[size_t(p.texture)].texture;
                const gr::GpuModel::TextureInfo* t = textured ? &textures[size_t(p.texture)] : nullptr;
                const SDL_GPUTextureSamplerBinding tb{t ? t->texture : ctx_.white_texture(),
                                                      ctx_.sampler(t && t->clamp_u, t && t->clamp_v, t && t->no_mips)};
                SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1);
                FragmentUniforms fu{};
                fu.sun[0] = sun.x, fu.sun[1] = sun.y, fu.sun[2] = sun.z, fu.sun[3] = 0.75f;
                fu.ambient[0] = fu.ambient[1] = fu.ambient[2] = 0.35f;
                fu.material[0] = (p.flags & gt3r::scene::kAlphaTest) ? (p.alpha_ref >= 0 ? p.alpha_ref : 0.5f) : -1.0f;
                fu.material[1] = target_.srgb ? 1.0f : 0.0f;
                SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof(fu));
                SDL_DrawGPUIndexedPrimitives(pass, p.index_count, 1, mesh.index_offset + p.first_index, mesh.vertex_offset, 0);
                if (stats) ++stats->draws;
            }
        }
    }
}

} // namespace openac::render
