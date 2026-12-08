#include "openac/ui/start_map.h"

#include "openac/hud/track_map.h"
#include "openac/ui/strokes.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/PropertyDefinition.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/StyleSheetSpecification.h>

#include <algorithm>

namespace openac::ui {

using Rml::Vector2f;

void StartMapElement::register_element() {
    static Rml::ElementInstancerGeneric<StartMapElement> instancer;
    Rml::StyleSheetSpecification::RegisterProperty("start-dot-color", "#7fa4ff", false).AddParser("color");
    Rml::StyleSheetSpecification::RegisterProperty("start-rim-color", "#141b27", false).AddParser("color");
    Rml::Factory::RegisterElementInstancer("start-map", &instancer);
}

void StartMapElement::set(std::shared_ptr<const hud::TrackMap> map, std::optional<std::array<float, 2>> car) {
    map_ = std::move(map), car_ = car;
}

void StartMapElement::OnRender() {
    Rml::RenderManager* rm = GetRenderManager();
    if (!rm || !map_ || map_->points.size() < 3) return;
    const Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const float dp = GetContext()->GetDensityIndependentPixelRatio(), opacity = GetComputedValues().opacity();
    const Colour line = GetComputedValues().color().ToPremultiplied(opacity);
    const auto color = [&](const char* name) {
        const Rml::Property* p = GetProperty(name);
        return (p ? p->Get<Rml::Colourb>() : Rml::Colourb(255, 255, 255, 255)).ToPremultiplied(opacity);
    };
    // Fitted to the box with the dot, which can stand off the line (a pit box).
    const float dot = 8 * dp, rim = 4 * dp, margin = dot + rim + kFeather;
    std::array<float, 2> lo = map_->points[0], hi = lo;
    const auto reach = [&](const std::array<float, 2>& p) {
        for (size_t k = 0; k < 2; ++k) lo[k] = std::min(lo[k], p[k]), hi[k] = std::max(hi[k], p[k]);
    };
    for (const auto& p : map_->points) reach(p);
    if (car_) reach(*car_);
    const float s = std::min((size.x - 2 * margin) / std::max(hi[0] - lo[0], 1.0f), (size.y - 2 * margin) / std::max(hi[1] - lo[1], 1.0f));
    if (s <= 0) return;
    const auto place = [&](const std::array<float, 2>& p) {
        return Vector2f((p[0] - (lo[0] + hi[0]) / 2) * s, (p[1] - (lo[1] + hi[1]) / 2) * s) + size / 2;
    };
    Rml::Mesh mesh;
    std::vector<Vector2f> pts;
    for (const auto& p : map_->points) pts.push_back(place(p));
    stroke(mesh, pts, true, 4 * dp, kFeather, line);
    const Vector2f across = unit(place(map_->start_right) - place(map_->start_left));
    if (across.x != 0 || across.y != 0) bar(mesh, pts[0], across, 20 * dp, 4 * dp, kFeather, line);
    if (car_) {
        disc(mesh, place(*car_), dot + rim, kFeather, color("start-rim-color"));
        disc(mesh, place(*car_), dot, kFeather, color("start-dot-color"));
    }
    rm->MakeGeometry(std::move(mesh)).Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

} // namespace openac::ui
