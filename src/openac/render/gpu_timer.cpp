#include "openac/render/gpu_timer.h"

#include <algorithm>
#include <cmath>

namespace openac::render {

namespace {
constexpr float kSizes = 10000;          // the size goes along as the command buffer's number
constexpr Uint64 kTaa = Uint64(1) << 32;  // with temporal antialiasing, above any size's
constexpr Uint64 kPart = Uint64(1) << 40; // or a part's, above any size's
}

bool GpuTimer::time(SDL_GPUCommandBuffer* cmd, float size, bool taa) {
#ifdef SDL_GPU_TIMING
    return cmd && SDL_TimeGPUCommandBuffer(cmd, Uint64(std::lround(size * kSizes)) + (taa ? kTaa : 0));
#else
    (void)cmd, (void)size, (void)taa;
    return false;
#endif
}

bool GpuTimer::time_part(SDL_GPUCommandBuffer* cmd, int part) {
#ifdef SDL_GPU_TIMING
    return cmd && SDL_TimeGPUCommandBuffer(cmd, kPart + Uint64(part & 255));
#else
    (void)cmd, (void)part;
    return false;
#endif
}

std::vector<GpuFrame> GpuTimer::take(SDL_GPUDevice* device) {
    std::vector<GpuFrame> out;
#ifdef SDL_GPU_TIMING
    struct Times {
        Uint64 tag, begin, end;
    };
    std::vector<Times> times;
    for (Times t{}; SDL_GetGPUCommandBufferTime(device, &t.tag, &t.begin, &t.end);) times.push_back(t);
    std::sort(times.begin(), times.end(), [](const Times& a, const Times& b) { return a.end < b.end; });
    for (const Times& t : times) {
        const Uint64 from = std::max(t.begin, last_end_ < t.end ? last_end_ : 0);
        if (t.end > from)
            out.push_back(t.tag >= kPart ? GpuFrame{double(t.end - from) / 1e6, 0, int(t.tag - kPart)}
                                         : GpuFrame{double(t.end - from) / 1e6, float(t.tag % kTaa) / kSizes, -1, t.tag >= kTaa});
        last_end_ = t.end;
    }
#else
    (void)device;
#endif
    return out;
}

} // namespace openac::render
