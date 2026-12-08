#pragma once
// <picture>: a picture file of the player's content, read in the background (ui::Pictures) at the size it is drawn and
// cut to the element's rounded corners (RmlUi's <img> has square ones). Until it is in, and when there is none, the
// element's background shows. Attributes: `src`, the file's path on disk; `ratio`, the box's width over its height when
// only one is styled; `fit`, "cover" (the default) or "contain"; `screen`, a color ("#141b27") the picture is screened
// over. It reads any file, so it is registered for the launcher alone, never for HUD packages.

#include "openac/ui/pictures.h"

#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>

#include <memory>

namespace openac::ui {

class PictureElement final : public Rml::Element {
public:
    explicit PictureElement(const Rml::String& tag) : Rml::Element(tag) {}
    static void register_element();

protected:
    void OnRender() override;
    void OnAttributeChange(const Rml::ElementAttributes& changed) override;
    bool GetIntrinsicDimensions(Rml::Vector2f& dimensions, float& ratio) override;

private:
    std::string src_;
    float ratio_ = 0;
    bool cover_ = true, screen_ = false;
    std::array<u8, 3> ground_{};
    std::shared_ptr<const Pixels> pixels_; // what texture_ holds
    Rml::Vector2i for_size_;               // the box it was asked for
    Rml::CallbackTexture texture_;
    Rml::Geometry geometry_;
    Rml::Vector2f geometry_size_;
    float geometry_opacity_ = -1;
};

} // namespace openac::ui
