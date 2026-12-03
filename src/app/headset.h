#pragma once
// The model in a VR headset (builds with GT3R_XR): the multiview spike's harness. The eyes are drawn straight into the
// headset's image of two layers (xr::Session::eye_array), both in one pass (views 2) or one pass per eye (views 1),
// and the frame's timings printed at the end.

#include "scene/model.h"

#include <string>

namespace openac::app {

struct HeadsetOptions {
    int views = 2;          // 2: multiview, one pass; 1: a pass per eye
    int msaa = 4;           // 1, 2, 4 or 8 samples, resolved into the headset's image
    int frames = 0;         // quit after this many drawn frames (0: until the headset's session ends)
    int copies = 1;         // the model drawn this many times (a heavier scene)
    bool gpu_time = false;  // every 10th frame waits for the GPU and times its work (stalls that frame)
    bool shadows = true;    // the sun's shadows (their maps drawn once a frame for both eyes)
    std::string shot;       // a PNG of both eyes side by side, drawn at frame `shot_frame` (into a texture of our own)
    int shot_frame = 60;
};

// 0 on success; 1 when no headset or no device.
int run_headset(const gt3r::scene::Model& model, const HeadsetOptions& options);

} // namespace openac::app
