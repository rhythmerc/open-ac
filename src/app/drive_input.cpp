#include "drive_input.h"

#include <algorithm>
#include <cmath>
#include <utility>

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
        if (e.key.key == SDLK_R && !manual_) reverse_key_ = !reverse_key_;
        if (e.key.key == SDLK_E && manual_) shift_ = 1;
        if (e.key.key == SDLK_Q && manual_) shift_ = -1;
        if (e.key.key == SDLK_BACKSPACE) return forward(), Reset;
        if (e.key.key == SDLK_L) return Headlamps;
        return None;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        // (A headset's controllers: B and A the right one's, X and Y and the stick's press the left one's.)
        if (manual_ && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) shift_ = 1;
        if (manual_ && e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) shift_ = -1;
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH) return Headlamps;
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK) return Wipers;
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
    bool reverse_held = false;
    for (SDL_Gamepad* p : pads_) {
        const auto axis = [&](SDL_GamepadAxis a) { return double(SDL_GetGamepadAxis(p, a)) / 32767.0; };
        c.throttle = std::max(c.throttle, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
        c.brake = std::max(c.brake, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
        // (the headset's controllers too: the engine's virtual pad, its left stick, or the wheel while both grips hold it)
        if (const double x = axis(SDL_GAMEPAD_AXIS_LEFTX); std::fabs(x) > std::fabs(stick)) stick = x;
        if (SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_WEST)) c.handbrake = 1;
        if (SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_EAST)) reverse_held = true;
        if (SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) c.horn = true;
    }
    if (c.steer == 0) c.steer = std::clamp(stick, -1.0, 1.0);
    c.auto_shift = !manual_;
    c.reverse = !manual_ && (reverse_key_ || reverse_held);
    c.shift = manual_ ? std::exchange(shift_, 0) : 0;
    return c;
}

} // namespace openac::app
