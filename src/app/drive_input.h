#pragma once
// The driver's inputs (docs/DRIVING.md): the keyboard's arrows and every pad connected (in a headset its controllers,
// the engine's virtual pad, too), combined into the car's controls.

#include "openac/sim/car_sim.h"

#include <SDL3/SDL.h>

#include <vector>

namespace openac::app {

class DriveInput {
public:
    enum Action { None, Reset, Headlamps, Wipers };
    DriveInput() = default;
    ~DriveInput();
    DriveInput(const DriveInput&) = delete;
    DriveInput& operator=(const DriveInput&) = delete;

    // The gearbox (the car screen's Transmission): automatic, reverse while B is held (the keyboard's R switches it);
    // manual, B up a gear and A down one (the keyboard's E and Q), down from neutral into reverse.
    void set_manual(bool manual) {
        if (manual != manual_) manual_ = manual, reverse_key_ = false, shift_ = 0;
    }
    bool manual() const { return manual_; }
    // The headset's controllers (the engine's virtual pad) steer only while both grips hold the wheel: their stick does
    // not. False leaves the virtual pad's stick out of the steering.
    void set_virtual_steers(bool on) { virtual_steers_ = on; }

    // Each event: pads come and go; the buttons that act once (a gear, back to the place, the headlamps stepped, the
    // wipers' speed stepped).
    Action event(const SDL_Event& e);
    // This frame's controls; `keys` false leaves the keyboard out (a free camera's keys).
    sim::Controls controls(double dt, bool keys);
    void forward() { reverse_key_ = false, shift_ = 0; } // (the car put back on its place)

private:
    std::vector<SDL_Gamepad*> pads_;
    bool manual_ = false;
    bool reverse_key_ = false; // the keyboard's R, automatic
    int shift_ = 0;            // a gear asked for since the last controls
    bool virtual_steers_ = true;
};

} // namespace openac::app
