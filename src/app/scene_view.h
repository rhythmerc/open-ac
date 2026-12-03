#pragma once
// A track and a car drawn by the forward renderer in a window: the car on the track's first grid spot (AC_START_0, else
// the first pit box). Cameras: chase (behind the car), free (WASD to move, Q/E down and up, the mouse held to look,
// Shift faster), switched with C. --shot writes frame n and quits.
// With a car on a track the car drives (docs/PHYSICS.md): keys and pad in docs/DRIVING.md.

#include <array>
#include <optional>
#include <string>

namespace openac::app {

struct SceneOptions {
    std::string track;  // a track's folder (content/tracks/<name>)
    std::string layout; // its layout (empty: the first)
    std::string car;    // a car's folder (content/cars/<name>); empty: none
    std::string skin;   // its skin (skins/<name>); empty: the first by name
    std::string place = "AC_START_0";
    int msaa = 4;
    bool shadows = true; // the sun's shadows
    std::string shot;
    int shot_frame = 30;
    int width = 1600, height = 900;
    std::optional<std::array<float, 3>> camera, look_at; // a free camera placed so (world)
    double throttle = 0, steer = 0; // held inputs, on top of the keys and pad (for checks)
    double report = 0;              // > 0: drive this many seconds without a window, printing the car's state
};

int run_scene(const SceneOptions& options);

} // namespace openac::app
