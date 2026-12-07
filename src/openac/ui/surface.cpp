#include "openac/ui/surface.h"

#include "openac/ui/hud_model.h"

#include <RmlUi/Core.h>

#include <cstdio>

namespace openac::ui {

std::unique_ptr<Surface> Surface::create(SDL_Renderer* renderer, const std::string& name, int width, int height) {
    if (!start()) return nullptr;
    std::unique_ptr<Surface> s(new Surface);
    s->renderer_ = std::make_unique<SdlRenderer>(renderer);
    s->context_ = Rml::CreateContext(name, {width, height}, s->renderer_.get());
    if (!s->context_) {
        std::fprintf(stderr, "no RmlUi context for %s\n", name.c_str());
        return nullptr;
    }
    return s;
}

Surface::~Surface() {
    hud_.reset(); // (before its context)
    if (context_) Rml::RemoveContext(context_->GetName());
    // RmlUi keeps a render manager, with its font textures, for each render interface until told to let unused ones
    // go; ours goes with this Surface, and a later one at the same address would get its textures.
    Rml::ReleaseRenderManagers();
}

HudModel* Surface::hud() {
    if (!hud_) hud_ = HudModel::create(context_);
    return hud_.get();
}

Rml::ElementDocument* Surface::show(const std::string& path) {
    Rml::ElementDocument* d = context_->LoadDocument(path);
    if (!d) {
        std::fprintf(stderr, "cannot show %s\n", path.c_str());
        return nullptr;
    }
    d->Show();
    return d;
}

void Surface::resize(int width, int height) {
    if (context_->GetDimensions() != Rml::Vector2i{width, height}) context_->SetDimensions({width, height});
}

void Surface::set_theme(const std::string& name, bool on) {
    context_->ActivateTheme(name, on);
}

void Surface::render() {
    context_->Update();
    renderer_->begin();
    context_->Render();
    renderer_->end();
}

} // namespace openac::ui
