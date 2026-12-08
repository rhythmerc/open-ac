#include "openac/ui/window_input.h"

#include <RmlUi/Core/Context.h>
#include <SDL3/SDL.h>

namespace openac::ui {

namespace {

Rml::Input::KeyIdentifier key_of(SDL_Keycode k) {
    using namespace Rml::Input;
    if (k >= SDLK_A && k <= SDLK_Z) return KeyIdentifier(KI_A + int(k - SDLK_A));
    switch (k) {
    case SDLK_BACKSPACE: return KI_BACK;
    case SDLK_TAB: return KI_TAB;
    case SDLK_RETURN: return KI_RETURN;
    case SDLK_KP_ENTER: return KI_NUMPADENTER;
    case SDLK_ESCAPE: return KI_ESCAPE;
    case SDLK_SPACE: return KI_SPACE;
    case SDLK_DELETE: return KI_DELETE;
    case SDLK_HOME: return KI_HOME;
    case SDLK_END: return KI_END;
    case SDLK_PAGEUP: return KI_PRIOR;
    case SDLK_PAGEDOWN: return KI_NEXT;
    case SDLK_LEFT: return KI_LEFT;
    case SDLK_RIGHT: return KI_RIGHT;
    case SDLK_UP: return KI_UP;
    case SDLK_DOWN: return KI_DOWN;
    default: return KI_UNKNOWN;
    }
}

int button_of(Uint8 b) { return b == SDL_BUTTON_RIGHT ? 1 : b == SDL_BUTTON_MIDDLE ? 2 : 0; }

} // namespace

int key_modifiers() {
    const SDL_Keymod m = SDL_GetModState();
    return (m & SDL_KMOD_CTRL ? Rml::Input::KM_CTRL : 0) | (m & SDL_KMOD_SHIFT ? Rml::Input::KM_SHIFT : 0) | (m & SDL_KMOD_ALT ? Rml::Input::KM_ALT : 0);
}

bool window_input(Rml::Context& c, const SDL_Event& e, float scale) {
    const int mods = key_modifiers();
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: c.ProcessMouseMove(int(e.motion.x * scale), int(e.motion.y * scale), mods); return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        c.ProcessMouseMove(int(e.button.x * scale), int(e.button.y * scale), mods);
        c.ProcessMouseButtonDown(button_of(e.button.button), mods);
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP: c.ProcessMouseButtonUp(button_of(e.button.button), mods); return true;
    case SDL_EVENT_MOUSE_WHEEL: c.ProcessMouseWheel(Rml::Vector2f(e.wheel.x, -e.wheel.y), mods); return true;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: c.ProcessMouseLeave(); return true;
    case SDL_EVENT_KEY_DOWN:
        if (key_of(e.key.key) != Rml::Input::KI_UNKNOWN) c.ProcessKeyDown(key_of(e.key.key), mods);
        if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) c.ProcessTextInput('\n');
        return true;
    case SDL_EVENT_KEY_UP:
        if (key_of(e.key.key) != Rml::Input::KI_UNKNOWN) c.ProcessKeyUp(key_of(e.key.key), mods);
        return true;
    case SDL_EVENT_TEXT_INPUT: c.ProcessTextInput(Rml::String(e.text.text)); return true;
    default: return false;
    }
}

} // namespace openac::ui
