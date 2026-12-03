#include "headset.h"

#if GT3R_XR

#include "openac/render/forward.h"

#include "base/file.h"
#include "formats/png_writer.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "render/math3d.h"
#include "xr/xr_session.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace openac::app {

namespace gr = gt3r::render;

namespace {

SDL_GPUSampleCount sample_count(int msaa) {
    return msaa >= 8 ? SDL_GPU_SAMPLECOUNT_8 : msaa >= 4 ? SDL_GPU_SAMPLECOUNT_4 : msaa >= 2 ? SDL_GPU_SAMPLECOUNT_2 : SDL_GPU_SAMPLECOUNT_1;
}

SDL_GPUTexture* array_texture(SDL_GPUDevice* device, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage,
                              SDL_GPUSampleCount samples, int w, int h) {
    SDL_GPUTextureCreateInfo ci{};
    ci.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
    ci.format = format;
    ci.usage = usage;
    ci.width = Uint32(w);
    ci.height = Uint32(h);
    ci.layer_count_or_depth = 2;
    ci.num_levels = 1;
    ci.sample_count = samples;
    return SDL_CreateGPUTexture(device, &ci);
}

// Both layers of `t` (w x h, 8-bit RGBA or BGRA) side by side as one PNG.
bool write_eyes(SDL_GPUDevice* device, SDL_GPUTexture* t, SDL_GPUTextureFormat format, int w, int h, const std::string& path) {
    SDL_GPUTransferBufferCreateInfo tb{};
    tb.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tb.size = Uint32(2 * w * h * 4);
    SDL_GPUTransferBuffer* buf = SDL_CreateGPUTransferBuffer(device, &tb);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    for (Uint32 layer = 0; layer < 2; ++layer) {
        SDL_GPUTextureRegion src{};
        src.texture = t;
        src.layer = layer;
        src.w = Uint32(w), src.h = Uint32(h), src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = buf;
        dst.offset = layer * Uint32(w * h * 4);
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
    }
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(device, true, &fence, 1);
    SDL_ReleaseGPUFence(device, fence);
    const auto* px = static_cast<const gt3r::u32*>(SDL_MapGPUTransferBuffer(device, buf, false));
    bool ok = px != nullptr;
    if (ok) {
        const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
        std::vector<gt3r::u32> out(size_t(2 * w * h));
        for (int layer = 0; layer < 2; ++layer)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    gt3r::u32 c = px[size_t(layer * w * h + y * w + x)];
                    if (bgra) c = (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16);
                    out[size_t(y * 2 * w + layer * w + x)] = c | 0xFF000000u;
                }
        SDL_UnmapGPUTransferBuffer(device, buf);
        ok = gt3r::write_host_file(path, gt3r::encode_png(gt3r::u32(2 * w), gt3r::u32(h), out));
    }
    SDL_ReleaseGPUTransferBuffer(device, buf);
    return ok;
}

} // namespace

int run_headset(const gt3r::scene::Model& model, const HeadsetOptions& opt) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    gr::GpuOptions go;
    go.xr = true;
    go.xr_multiview = true; // both modes on the same device: only the passes differ
    go.msaa = opt.msaa;
    std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(nullptr, go);
    if (!gpu || !gpu->xr()) {
        std::fprintf(stderr, "no headset (%s)\n", SDL_GetError());
        return 1;
    }
    std::unique_ptr<gt3r::xr::Session> session =
        gt3r::xr::Session::create(gpu->device(), gpu->renderer2d(), gpu->xr_request(), gt3r::xr::Settings{});
    if (!session) {
        std::fprintf(stderr, "no VR session\n");
        return 1;
    }
    const int views = opt.views == 2 && session->multiview() ? 2 : 1;
    if (opt.views == 2 && views == 1) std::printf("the device has no multiview: a pass per eye\n");
    SDL_GPUDevice* device = gpu->device();
    const int w = session->eye(0).width, h = session->eye(0).height;
    const SDL_GPUTextureFormat format = session->eye_format();
    const bool srgb = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    const SDL_GPUSampleCount samples = sample_count(opt.msaa);
    const bool msaa = samples != SDL_GPU_SAMPLECOUNT_1;
    const SDL_GPUTextureFormat depth_format = gpu->depth_format();
    SDL_GPUTexture* color_ms = msaa ? array_texture(device, format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, samples, w, h) : nullptr;
    SDL_GPUTexture* depth = array_texture(device, depth_format, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, samples, w, h);
    SDL_GPUTexture* shot_target = opt.shot.empty()
                                      ? nullptr
                                      : array_texture(device, format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                                      SDL_GPU_SAMPLECOUNT_1, w, h);
    int status = 0;
    {
        render::ShadowOptions shadows;
        if (!opt.shadows) shadows.size = 0;
        render::ForwardRenderer fr(*gpu, {format, depth_format, samples, srgb, Uint32(views)}, shadows);
        gr::GpuModel gm(*gpu, model);
        if (!fr.valid() || !gm.valid() || !depth || (msaa && !color_ms) || (!opt.shot.empty() && !shot_target)) {
            std::fprintf(stderr, "the renderer cannot start: %s\n", SDL_GetError());
            return 1;
        }
        std::printf("eyes %dx%d, %d samples, %s, format %d\n", w, h, int(1 << int(samples)), views == 2 ? "multiview (one pass)" : "a pass per eye",
                    int(format));

        // The viewer stands off the model's front corner, eyes 1.25 m up, facing its middle.
        const gr::Vec3 lo{model.bounds_min[0], model.bounds_min[1], model.bounds_min[2]};
        const gr::Vec3 hi{model.bounds_max[0], model.bounds_max[1], model.bounds_max[2]};
        const gr::Vec3 mid = (lo + hi) * 0.5f;
        const gr::Vec3 stand{mid.x + 2.4f, lo.y + 1.25f, mid.z + 2.8f};
        const float yaw = std::atan2(-(mid.x - stand.x), -(mid.z - stand.z));
        const gr::Mat4 world_from_seated = gr::translate(stand) * gr::rotate_y(yaw);
        // Copies: a grid behind the first, 2.6 m apart sideways and 5.5 m back.
        std::vector<render::ForwardRenderer::Item> items;
        for (int i = 0; i < std::max(opt.copies, 1); ++i)
            items.push_back({&gm, gr::translate({float(i % 5 - (i % 5 > 2 ? 5 : 0)) * 2.6f, 0, -float(i / 5) * 5.5f})});
        const render::Lighting light;

        double cpu_ms = 0, gpu_ms = 0;
        int cpu_frames = 0, gpu_frames = 0, drawn = 0, draws = 0;
        SDL_Renderer* r = gpu->renderer2d();
        for (int frame = 0;; ++frame) {
            for (SDL_Event e; SDL_PollEvent(&e);) {
            }
            session->poll();
            if (session->exit_requested()) break;
            if (!session->begin_frame()) {
                SDL_Delay(5);
                continue;
            }
            const bool shooting = shot_target && drawn == opt.shot_frame;
            SDL_GPUTexture* target = nullptr;
            if (session->eyes_valid()) target = shooting ? shot_target : session->eye_array();
            if (target) {
                render::Views both;
                for (int i = 0; i < 2; ++i) {
                    const gt3r::xr::Eye& eye = session->eye(i);
                    const gr::Mat4 eye_world = world_from_seated * eye.pose.matrix();
                    both.view_proj[i] = eye.projection(0.05f, 400.0f) * gr::inverse(eye_world);
                    both.eye[i] = eye_world.transform_point({0, 0, 0});
                }
                both.count = 2;
                const Uint64 t0 = SDL_GetTicksNS();
                SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
                render::ForwardRenderer::Stats stats;
                fr.draw_shadows(cmd, items, both, light, &stats); // once for both eyes, whichever way they are drawn
                for (int pass_eye = 0; pass_eye < (views == 2 ? 1 : 2); ++pass_eye) {
                    SDL_GPUColorTargetInfo ct{};
                    ct.texture = msaa ? color_ms : target;
                    ct.layer_or_depth_plane = Uint32(views == 2 ? 0 : pass_eye);
                    ct.load_op = SDL_GPU_LOADOP_CLEAR;
                    ct.clear_color = {0.42f, 0.55f, 0.70f, 1.0f};
                    ct.store_op = msaa ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
                    ct.resolve_texture = msaa ? target : nullptr;
                    ct.resolve_layer = ct.layer_or_depth_plane;
                    SDL_GPUDepthStencilTargetInfo dt{};
                    dt.texture = depth;
                    dt.layer = Uint8(ct.layer_or_depth_plane);
                    dt.clear_depth = 0; // reversed depth
                    dt.load_op = SDL_GPU_LOADOP_CLEAR;
                    dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
                    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
                    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
                    SDL_GPURenderPass* pass = views == 2 ? SDL_BeginGPURenderPassWithViews(cmd, &ct, 1, &dt, 2)
                                                         : SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
                    if (!pass) {
                        std::fprintf(stderr, "render pass: %s\n", SDL_GetError());
                        status = 1;
                        break;
                    }
                    render::Views this_pass = both; // a pass per eye: that eye alone
                    if (views == 1) {
                        this_pass.view_proj[0] = both.view_proj[pass_eye];
                        this_pass.eye[0] = both.eye[pass_eye];
                        this_pass.count = 1;
                    }
                    fr.draw(cmd, pass, items, this_pass, light, &stats);
                    SDL_EndGPURenderPass(pass);
                }
                const bool timed = opt.gpu_time && frame % 10 == 5;
                if (timed) {
                    const Uint64 t1 = SDL_GetTicksNS();
                    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
                    SDL_WaitForGPUFences(device, true, &fence, 1);
                    SDL_ReleaseGPUFence(device, fence);
                    gpu_ms += double(SDL_GetTicksNS() - t1) / 1e6, ++gpu_frames;
                    cpu_ms += double(t1 - t0) / 1e6, ++cpu_frames;
                } else {
                    SDL_SubmitGPUCommandBuffer(cmd);
                    cpu_ms += double(SDL_GetTicksNS() - t0) / 1e6, ++cpu_frames;
                }
                draws = stats.draws;
                if (shooting) {
                    if (!write_eyes(device, shot_target, format, w, h, opt.shot)) {
                        std::fprintf(stderr, "the picture cannot be written to %s\n", opt.shot.c_str());
                        status = 1;
                    } else {
                        std::printf("both eyes written to %s\n", opt.shot.c_str());
                    }
                }
                ++drawn;
            }
            // The canvas (the HUD panel over the eyes) left transparent.
            SDL_SetRenderTarget(r, session->canvas());
            SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
            SDL_RenderClear(r);
            SDL_SetRenderTarget(r, nullptr);
            SDL_RenderPresent(r);
            gpu->frame_presented();
            session->end_frame();
            if (status != 0 || (opt.frames > 0 && drawn >= opt.frames)) break;
        }
        std::printf("%d frames drawn, %d draws a frame (%d copies): recording %.3f ms a frame", drawn, draws, int(items.size()),
                    cpu_frames ? cpu_ms / cpu_frames : 0.0);
        if (gpu_frames) std::printf(", GPU %.3f ms (submit to done, %d frames)", gpu_ms / gpu_frames, gpu_frames);
        std::printf("\n");
        SDL_WaitForGPUIdle(device);
    }
    if (color_ms) SDL_ReleaseGPUTexture(device, color_ms);
    if (depth) SDL_ReleaseGPUTexture(device, depth);
    if (shot_target) SDL_ReleaseGPUTexture(device, shot_target);
    session.reset();
    gpu.reset();
    SDL_Quit();
    return status;
}

} // namespace openac::app

#else

#include <cstdio>

namespace openac::app {

int run_headset(const gt3r::scene::Model&, const HeadsetOptions&) {
    std::fprintf(stderr, "this build has no VR (configure with -DGT3R_XR=ON)\n");
    return 1;
}

} // namespace openac::app

#endif
