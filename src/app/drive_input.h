#pragma once
// The driver's inputs (docs/DRIVING.md): the keyboard's arrows and every pad connected (in a headset its controllers,
// the engine's virtual pad, too), combined into the car's controls.

#include "openac/sim/car_sim.h"

#include <SDL3/SDL.h>

#include <vector>

namespace openac::app {

class DriveInput {
public:
    enum Action { None, Reset, Recenter, Headlamps };
    DriveInput() = default;
    ~DriveInput();
    DriveInput(const DriveInput&) = delete;
    DriveInput& operator=(const DriveInput&) = delete;

    // Each event: pads come and go; the buttons that act once (reverse, back to the place, the seat recentered, the
    // headlamps stepped).
    Action event(const SDL_Event& e);
    // This frame's controls; `keys` false leaves the keyboard out (a free camera's keys).
    sim::Controls controls(double dt, bool keys);
    void forward() { reverse_ = false; } // (the car put back on its place)

private:
    std::vector<SDL_Gamepad*> pads_;
    bool reverse_ = false;
};

} // namespace openac::app
