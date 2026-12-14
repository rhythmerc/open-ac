#include "drive_input.h"

#include <algorithm>
#include <cmath>

namespace openac::app {

DriveInput::~DriveInput() {
    for (SDL_Gamepad* p : pads_) SDL_CloseGamepad(p);
}

DriveInput::Action DriveInput::event(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        if (SDL_Gamepad* p = SDL_OpenGamepad(e.gdevice.which)) pads_.push_back(p);
        return None;
    case SDL_EVENT_GAMEPAD_REMOVED:
        for (size_t i = 0; i < pads_.size(); ++i)
            if (SDL_GetGamepadID(pads_[i]) == e.gdevice.which) {
                SDL_CloseGamepad(pads_[i]);
                pads_.erase(pads_.begin() + std::ptrdiff_t(i));
                break;
            }
        return None;
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) return None;
        if (e.key.key == SDLK_R) reverse_ = !reverse_;
        if (e.key.key == SDLK_BACKSPACE) return reverse_ = false, Reset;
        if (e.key.key == SDLK_L) return Headlamps;
        return None;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) reverse_ = !reverse_;
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH) return Headlamps; // (a headset's left controller's Y too)
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_WEST || e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK) return Recenter;
        return None;
    default:
        return None;
    }
}

sim::Controls DriveInput::controls(double dt, bool keys) {
    sim::Controls c;
    const bool* k = SDL_GetKeyboardState(nullptr);
    keys = keys && k;
    c.throttle = keys && k[SDL_SCANCODE_UP] ? 1 : 0;
    c.brake = keys && k[SDL_SCANCODE_DOWN] ? 1 : 0;
    c.handbrake = keys && k[SDL_SCANCODE_SPACE] ? 1 : 0;
    c.horn = keys && k[SDL_SCANCODE_H];
    // The keys and sticks as they are (sim::PadSteering eases them; a steering wheel's is the angle itself).
    (void)dt;
    c.steer = keys ? (k[SDL_SCANCODE_RIGHT] ? 1 : 0) - (k[SDL_SCANCODE_LEFT] ? 1 : 0) : 0;
    // Pads: the furthest of each.
    double stick = 0;
    for (SDL_Gamepad* p : pads_) {
        const auto axis = [&](SDL_GamepadAxis a) { return double(SDL_GetGamepadAxis(p, a)) / 32767.0; };
        c.throttle = std::max(c.throttle, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
        c.brake = std::max(c.brake, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
        const double x = axis(SDL_GAMEPAD_AXIS_LEFTX);
        if (std::fabs(x) > std::fabs(stick)) stick = x;
        if (SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_SOUTH)) c.handbrake = 1;
        if (SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) c.horn = true;
    }
    if (c.steer == 0) c.steer = std::clamp(stick, -1.0, 1.0);
    c.reverse = reverse_;
    return c;
}

} // namespace openac::app
