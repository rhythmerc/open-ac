#include "app/shader_builder.h"

#include "openac/light/exposure.h"
#include "openac/render/forward.h"
#include "render/gpu_context.h"

#include <SDL3/SDL.h>
#if defined(SDL_PLATFORM_ANDROID)
#include <sys/system_properties.h>
#endif

#include <algorithm>
#include <cstdio>
#include <optional>

namespace openac::app {

namespace gr = gt3r::render;

std::string shader_cache_file() {
#if defined(SDL_PLATFORM_ANDROID)
    if (const char* own = SDL_GetAndroidInternalStoragePath()) return std::string(own) + "/shaders.cache";
#endif
    return {};
}

struct ShaderBuilder::State {
    render::ForwardRenderer::BuildWatch watch;
    std::atomic<bool> built{false}, busy{false};
    std::string file;
    int msaa = 2;
    bool filmic = true;
    std::string stamp() const { return file + ".built"; }
    std::string stamped() const;
    void run();
};

namespace {

constexpr int kPipelines = 197; // about as many as are made (the meter's whole)

std::string read_text(const std::string& path) {
    size_t size = 0;
    void* data = SDL_LoadFile(path.c_str(), &size);
    std::string text = data ? std::string(static_cast<const char*>(data), size) : std::string();
    SDL_free(data);
    return text;
}

// The system's own build: a new one may bring another GPU driver.
std::string system_build() {
#if defined(SDL_PLATFORM_ANDROID)
    char value[PROP_VALUE_MAX] = {}; // (its fingerprint is longer than this call gives)
    __system_property_get("ro.build.version.incremental", value);
    return value;
#else
    return SDL_GetPlatform();
#endif
}

std::string id_line() {
    char id[32];
    std::snprintf(id, sizeof id, "%016llx\n", static_cast<unsigned long long>(render::ForwardRenderer::shaders_id()));
    return id;
}

} // namespace

// What they are built for: its first line the shaders', then the player's settings and the system's build.
std::string ShaderBuilder::State::stamped() const {
    return id_line() + "msaa " + std::to_string(msaa) + (filmic ? ", filmic" : ", neutral") + "\n" + system_build() + "\n";
}

bool ShaderBuilder::wanted(const std::string& file, int msaa, bool filmic) {
    if (file.empty()) return false;
    State s;
    s.file = file, s.msaa = msaa, s.filmic = filmic;
    return read_text(s.stamp()) != s.stamped() || !SDL_GetPathInfo(file.c_str(), nullptr);
}

void ShaderBuilder::State::run() {
    const Uint64 begun = SDL_GetTicks();
    const std::string stamp = this->stamp(), id = id_line(), was = read_text(stamp), now = stamped();
    // Other shaders' pipelines go; these shaders' stay, of a build cut short too (its stamp the first line alone).
    if (was.compare(0, id.size(), id) != 0) SDL_RemovePath(file.c_str());
    SDL_SaveFile(stamp.c_str(), id.data(), id.size());
    {
        gr::GpuOptions go;
        go.multiview = true;
        go.pipeline_cache = file;
        const std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(nullptr, go);
        if (!gpu || gpu->gles()) {
            std::fprintf(stderr, "shaders: none built ahead (%s)\n", SDL_GetError());
            return;
        }
        // As a headset's drive makes them (app/headset.cpp's renderer): Enhanced's by day and by night, then Vanilla's.
        render::ForwardRenderer::Target target{SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB, gpu->depth_format(),
                                               msaa == 4   ? SDL_GPU_SAMPLECOUNT_4
                                               : msaa == 2 ? SDL_GPU_SAMPLECOUNT_2
                                                           : SDL_GPU_SAMPLECOUNT_1,
                                               true, 2, false};
        render::Lighting light;
        light.linear = true, light.may_wet = true, light.may_haze = true;
        const light::ExposureTuning tuning = light::ExposureTuning{}.toned(filmic);
        light.may_curves = tuning.curves_at(0, true), light.next_curves = tuning.curves_at(1, true);
        render::ForwardRenderer::set_build_watch(&watch);
        {
            render::ForwardRenderer fr(*gpu, target, {}, {}, {}, &light);
            render::ShaderSwitches vanilla = fr.switches();
            vanilla.linear = 0, vanilla.haze = false, vanilla.curves = 0;
            const bool built = fr.valid() && fr.build_switches(vanilla) && !watch.stop;
            render::ForwardRenderer::set_build_watch(nullptr);
            if (!built) {
                if (!watch.stop) std::fprintf(stderr, "shaders: not all built ahead (%s)\n", SDL_GetError());
                return;
            }
        }
        if (!SDL_SaveFile((stamp + ".new").c_str(), now.data(), now.size())) return;
    } // (the device's last: the file written)
    if (SDL_GetPathInfo(file.c_str(), nullptr)) SDL_RenamePath((stamp + ".new").c_str(), stamp.c_str());
    built = true;
    std::printf("shaders: %d pipelines built ahead in %d ms\n", watch.made.load(), int(SDL_GetTicks() - begun));
}

ShaderBuilder::ShaderBuilder() : s_(std::make_unique<State>()) {}

ShaderBuilder::~ShaderBuilder() {
    s_->watch.stop = true;
    if (thread_.joinable()) thread_.join();
}

void ShaderBuilder::start(const std::string& file, int msaa, bool filmic) {
    if (file.empty() || thread_.joinable()) return;
    s_->file = file, s_->msaa = msaa, s_->filmic = filmic, s_->busy = true;
    thread_ = std::thread([s = s_.get()] {
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
        s->run();
        s->busy = false;
    });
}

bool ShaderBuilder::busy() const { return s_->busy; }
bool ShaderBuilder::built() const { return s_->built; }
float ShaderBuilder::share() const { return std::min(1.0f, float(s_->watch.made) / kPipelines); }

} // namespace openac::app
