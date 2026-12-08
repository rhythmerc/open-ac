#pragma once
// A window's mouse and keys for an RmlUi context.

#include <RmlUi/Core/Input.h>

union SDL_Event;

namespace Rml {
class Context;
}

namespace openac::ui {

int key_modifiers(); // Rml::Input::KeyModifier, as they are held now

// The event given to `c` when it is the mouse's or a key's (text typed too), its coordinates times `scale` to the
// context's pixels. False for any other.
bool window_input(Rml::Context& c, const SDL_Event& e, float scale);

} // namespace openac::ui
