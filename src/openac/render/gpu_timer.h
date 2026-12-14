#pragma once
// Frames' own times on the GPU, with the size each was drawn at (SDL_TimeGPUCommandBuffer, the engine's timing patch; none
// without it). They come a frame or two after the frame was submitted, and nothing waits for them.

#include <SDL3/SDL_gpu.h>

#include <vector>

namespace openac::render {

struct GpuFrame {
    double ms = 0;  // from its start (or the last one's end, if later) to its end, other programs' work included
    float size = 0; // as given to time()
    int part = -1;  // as given to time_part(); -1: a whole frame
    bool taa = false; // as given to time()
};

class GpuTimer {
public:
    // The frame's command buffer, right after it is acquired; `taa`: drawn with temporal antialiasing.
    bool time(SDL_GPUCommandBuffer* cmd, float size, bool taa = false);
    // Or one part of a frame, by its number (0 to 255), its command buffer of its own.
    bool time_part(SDL_GPUCommandBuffer* cmd, int part);
    // The frames the GPU is done with since the last call, in order.
    std::vector<GpuFrame> take(SDL_GPUDevice* device);

private:
    Uint64 last_end_ = 0;
};

} // namespace openac::render
