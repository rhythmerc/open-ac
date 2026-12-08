#include "openac/ui/picture_element.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderBox.h>
#include <RmlUi/Core/RenderManager.h>

#include <cmath>
#include <cstdio>

namespace openac::ui {

void PictureElement::register_element() {
    static Rml::ElementInstancerGeneric<PictureElement> instancer;
    Rml::Factory::RegisterElementInstancer("picture", &instancer);
}

void PictureElement::OnAttributeChange(const Rml::ElementAttributes& changed) {
    Rml::Element::OnAttributeChange(changed);
    for (const auto& [name, value] : changed) {
        if (name == "src") {
            const std::string src = value.Get<Rml::String>();
            if (src == src_) continue;
            src_ = src, for_size_ = {}; // the one before stays until this one is in
            if (src_.empty()) pixels_.reset(), texture_.Release();
        } else if (name == "ratio") {
            ratio_ = value.Get<float>();
            DirtyLayout();
        } else if (name == "fit") {
            cover_ = value.Get<Rml::String>() != "contain", for_size_ = {};
        } else if (name == "screen") {
            unsigned r = 0, g = 0, b = 0;
            screen_ = std::sscanf(value.Get<Rml::String>().c_str(), "#%2x%2x%2x", &r, &g, &b) == 3;
            ground_ = {u8(r), u8(g), u8(b)}, for_size_ = {};
        }
    }
}

bool PictureElement::GetIntrinsicDimensions(Rml::Vector2f& dimensions, float& ratio) {
    if (ratio_ <= 0) return false;
    dimensions = {ratio_ * 100, 100}, ratio = ratio_;
    return true;
}

void PictureElement::OnRender() {
    Rml::RenderManager* rm = GetRenderManager();
    const Rml::RenderBox box = GetRenderBox(Rml::BoxArea::Padding);
    const Rml::Vector2f size = box.GetFillSize(), at = GetAbsoluteOffset(Rml::BoxArea::Border);
    if (!rm || size.x < 1 || size.y < 1) return;
    // Only where it can be seen: a list's pictures are read as they are scrolled to.
    const Rml::Rectanglei seen = rm->GetState().scissor_region;
    if (seen.Valid() && (at.x > float(seen.Right()) || at.y > float(seen.Bottom()) || at.x + size.x < float(seen.Left()) || at.y + size.y < float(seen.Top())))
        return;
    const Rml::Vector2i px(int(std::lround(size.x)), int(std::lround(size.y)));
    if (!src_.empty() && px != for_size_) {
        PictureWanted w;
        w.path = src_, w.width = px.x, w.height = px.y, w.cover = cover_, w.screen = screen_, w.ground = ground_;
        if (auto p = pictures().get(w)) {
            pixels_ = std::move(p), for_size_ = px, geometry_size_ = {};
            texture_ = pixels_->width > 0 ? rm->MakeCallbackTexture([p = pixels_](const Rml::CallbackTextureInterface& t) {
                return t.GenerateTexture({reinterpret_cast<const Rml::byte*>(p->rgba.data()), p->rgba.size()}, {p->width, p->height});
            })
                                          : Rml::CallbackTexture();
        }
    }
    if (!texture_ || !pixels_) return;
    const float opacity = GetComputedValues().opacity();
    if (size != geometry_size_ || opacity != geometry_opacity_) {
        geometry_size_ = size, geometry_opacity_ = opacity;
        Rml::Mesh mesh = geometry_.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        const Rml::ColourbPremultiplied white = Rml::Colourb(255, 255, 255, 255).ToPremultiplied(opacity);
        const Rml::Vector2f from = box.GetFillOffset();
        if (cover_) {
            Rml::MeshUtilities::GenerateBackground(mesh, box, white);
            for (Rml::Vertex& v : mesh.vertices) v.tex_coord = (v.position - from) / size;
        } else {
            const float s = std::min(size.x / float(pixels_->width), size.y / float(pixels_->height));
            const Rml::Vector2f shown(float(pixels_->width) * s, float(pixels_->height) * s);
            Rml::MeshUtilities::GenerateQuad(mesh, from + (size - shown) / 2, shown, white, {0, 0}, {1, 1});
        }
        geometry_ = rm->MakeGeometry(std::move(mesh));
    }
    geometry_.Render(at, texture_);
}

} // namespace openac::ui
