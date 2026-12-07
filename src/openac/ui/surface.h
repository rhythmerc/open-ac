#pragma once
// One place RmlUi documents are drawn: an RmlUi context the size of its target (the window, or the headset's HUD
// canvas), drawn through an SDL_Renderer (ui::SdlRenderer). ui::start() first.

#include "openac/ui/rml.h"

#include <memory>
#include <string>

namespace Rml {
class Context;
class ElementDocument;
} // namespace Rml

namespace openac::ui {

class HudModel;

class Surface {
public:
    // Null (logged) when RmlUi cannot make the context. `name` must be unique among the surfaces alive.
    static std::unique_ptr<Surface> create(SDL_Renderer* renderer, const std::string& name, int width, int height);
    ~Surface();
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;

    // A document shown (its path read through ui::files()); null when it cannot be read.
    Rml::ElementDocument* show(const std::string& path);
    // The target's size, in pixels (the documents laid out again).
    void resize(int width, int height);
    // A theme on or off: a document's `@media (theme: <name>)` blocks apply while it is on ("headset" on the headset's
    // panel).
    void set_theme(const std::string& name, bool on);
    // Laid out and drawn into the renderer's current target.
    void render();
    Rml::Context* context() { return context_; }
    // The context's data model `hud` (ui::HudModel), made at the first call: before the documents that bind it are
    // shown. Null when it cannot be made.
    HudModel* hud();

private:
    Surface() = default;
    std::unique_ptr<SdlRenderer> renderer_;
    Rml::Context* context_ = nullptr;
    std::unique_ptr<HudModel> hud_;
};

} // namespace openac::ui
