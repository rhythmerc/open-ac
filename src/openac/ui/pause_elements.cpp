#include "openac/ui/pause_elements.h"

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
#include <cmath>

namespace openac::ui {

using Rml::Vector2f;

namespace {

Colour color_of(Rml::Element& e, const char* property) {
    const Rml::Property* p = e.GetProperty(property);
    return (p ? p->Get<Rml::Colourb>() : Rml::Colourb(255, 255, 255, 255)).ToPremultiplied(e.GetComputedValues().opacity());
}

} // namespace

void register_pause_elements() {
    static Rml::ElementInstancerGeneric<GaugeTicksElement> ticks;
    static Rml::ElementInstancerGeneric<LapGraphElement> graph;
    using Spec = Rml::StyleSheetSpecification;
    for (const char* name : {"tick-rest-color", "graph-lost-color", "graph-gained-color", "graph-level-color", "graph-split-color"})
        Spec::RegisterProperty(name, "#3a4557", false).AddParser("color");
    Rml::Factory::RegisterElementInstancer("gauge-ticks", &ticks);
    Rml::Factory::RegisterElementInstancer("lap-graph", &graph);
}

void GaugeTicksElement::OnRender() {
    Rml::RenderManager* rm = GetRenderManager();
    if (!rm) return;
    const float min = GetAttribute("min", 0.0f), max = GetAttribute("max", 1.0f), at = GetAttribute("at", 0.0f);
    const float share = max > min ? (at - min) / (max - min) : 0;
    const Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const float dp = GetContext()->GetDensityIndependentPixelRatio();
    const float inset = 7 * dp; // half the slider's bar: where its middle is at either end
    const Colour lit = GetComputedValues().color().ToPremultiplied(GetComputedValues().opacity()), rest = color_of(*this, "tick-rest-color");
    constexpr int kTicks = 41;
    Rml::Mesh mesh;
    for (int i = 0; i < kTicks; ++i) {
        const float t = float(i) / (kTicks - 1), x = std::round(inset + (size.x - 2 * inset) * t);
        bar(mesh, {x, size.y / 2}, {0, 1}, (i % 10 == 0 ? 24 : 12) * dp, 2 * dp, 0, t <= share + 1e-4f ? lit : rest);
    }
    rm->MakeGeometry(std::move(mesh)).Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

void LapGraphElement::set(std::vector<hud::LapGap> gap, std::vector<double> splits) { gap_ = std::move(gap), splits_ = std::move(splits); }

void LapGraphElement::OnRender() {
    Rml::RenderManager* rm = GetRenderManager();
    if (!rm || gap_.size() < 2) return;
    const Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const float dp = GetContext()->GetDensityIndependentPixelRatio();
    double top = 0, low = 0;
    for (const hud::LapGap& g : gap_) top = std::max(top, g.seconds), low = std::min(low, g.seconds);
    if (top - low < 0.02) top += 0.01, low -= 0.01; // (two laps alike: a level line, not its noise)
    const auto place = [&](double at, double v) { return Vector2f(float(at) * size.x, float(0.04 + (top - v) / (top - low) * 0.92) * size.y); };
    Rml::Mesh mesh;
    const Colour lost = color_of(*this, "graph-lost-color"), gained = color_of(*this, "graph-gained-color");
    // The area between the line and the level one, in pieces on one side of it.
    const auto area = [&](const hud::LapGap& a, const hud::LapGap& b) {
        const Colour c = a.seconds + b.seconds > 0 ? lost : gained;
        const int first = int(mesh.vertices.size());
        for (const Vector2f p : {place(a.at, 0), place(b.at, 0), place(b.at, b.seconds), place(a.at, a.seconds)}) {
            Rml::Vertex v;
            v.position = p, v.colour = c, v.tex_coord = {0, 0};
            mesh.vertices.push_back(v);
        }
        mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    };
    std::vector<Vector2f> line;
    for (size_t i = 0; i < gap_.size(); ++i) {
        line.push_back(place(gap_[i].at, gap_[i].seconds));
        if (i == 0) continue;
        const hud::LapGap &a = gap_[i - 1], &b = gap_[i];
        if (a.seconds * b.seconds < 0) {
            const hud::LapGap zero{a.at + (b.at - a.at) * a.seconds / (a.seconds - b.seconds), 0};
            area(a, zero), area(zero, b);
        } else {
            area(a, b);
        }
    }
    for (const double s : splits_) bar(mesh, {std::round(float(s) * size.x), size.y / 2}, {0, 1}, size.y, dp, 0, color_of(*this, "graph-split-color"));
    const float level = std::round(place(0, 0).y);
    bar(mesh, {size.x / 2, level}, {1, 0}, size.x, dp, 0, color_of(*this, "graph-level-color"));
    stroke(mesh, line, false, 3 * dp, kFeather, GetComputedValues().color().ToPremultiplied(GetComputedValues().opacity()));
    rm->MakeGeometry(std::move(mesh)).Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

} // namespace openac::ui
