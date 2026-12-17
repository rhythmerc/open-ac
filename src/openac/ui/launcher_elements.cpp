#include "openac/ui/launcher_elements.h"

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
#include <map>
#include <vector>

namespace openac::ui {

using Rml::Vector2f;

namespace {

constexpr float kPi = 3.14159265f;

Colour color_of(Rml::Element& e, const char* property) {
    const Rml::Property* p = e.GetProperty(property);
    return (p ? p->Get<Rml::Colourb>() : Rml::Colourb(255, 255, 255, 255)).ToPremultiplied(e.GetComputedValues().opacity());
}

// A drawing's strokes, in a box of 24 units.
struct Line {
    std::vector<Vector2f> pts;
    bool closed = false;
};

// Builds strokes as an SVG path would: moved to, lines, circular arcs (by their ends, as SVG gives them).
struct Pen {
    std::vector<Line> lines;
    Vector2f at{0, 0};
    void move(float x, float y) { lines.push_back({{{x, y}}, false}), at = {x, y}; }
    void line(float x, float y) { lines.back().pts.push_back({x, y}), at = {x, y}; }
    void seg(float x0, float y0, float x1, float y1) { move(x0, y0), line(x1, y1); }
    void close() { lines.back().closed = true; }
    // An arc of radius `r` from where the pen is to (x, y): the large one or not, turning clockwise on the screen
    // (y down) or not; its centre found as the SVG specification's notes on arcs give it (endpoint to centre).
    void arc(float r, bool large, bool clockwise, float x, float y) {
        const Vector2f p0 = at, p1{x, y};
        const Vector2f h = (p0 - p1) * 0.5f;
        const float d2 = h.x * h.x + h.y * h.y;
        if (d2 <= 1e-8f) return;
        if (const float l = d2 / (r * r); l > 1) r *= std::sqrt(l);
        const float k = std::sqrt(std::max(0.0f, (r * r - d2) / d2)) * (large != clockwise ? 1.0f : -1.0f);
        const Vector2f c = Vector2f(k * h.y, -k * h.x) + (p0 + p1) * 0.5f;
        const float a0 = std::atan2(p0.y - c.y, p0.x - c.x);
        float sweep = std::atan2(p1.y - c.y, p1.x - c.x) - a0;
        if (clockwise && sweep < 0) sweep += 2 * kPi;
        if (!clockwise && sweep > 0) sweep -= 2 * kPi;
        const int n = std::max(4, int(std::ceil(std::fabs(sweep) / (kPi / 16))));
        for (int i = 1; i <= n; ++i) {
            const float a = a0 + sweep * float(i) / float(n);
            line(c.x + r * std::cos(a), c.y + r * std::sin(a));
        }
    }
    void circle(float cx, float cy, float r) {
        move(cx + r, cy);
        for (int i = 1; i < 48; ++i) line(cx + r * std::cos(2 * kPi * float(i) / 48), cy + r * std::sin(2 * kPi * float(i) / 48));
        close();
    }
};

// A cloud whose foot is at `foot`, 9 units long, with two rounded tops.
void cloud(Pen& p, float foot) {
    p.move(7.5f, foot), p.line(16.5f, foot);
    p.arc(4, false, false, 17.1f, foot - 7.95f);
    p.arc(5.5f, false, false, 6.5f, foot - 6.75f);
    p.arc(3.4f, false, false, 7.5f, foot);
    p.close();
}

void sun(Pen& p) {
    p.circle(12, 12, 4);
    p.seg(12, 2.5f, 12, 4.7f), p.seg(12, 19.3f, 12, 21.5f), p.seg(2.5f, 12, 4.7f, 12), p.seg(19.3f, 12, 21.5f, 12);
    p.seg(5.3f, 5.3f, 6.85f, 6.85f), p.seg(17.15f, 17.15f, 18.7f, 18.7f), p.seg(5.3f, 18.7f, 6.85f, 17.15f), p.seg(17.15f, 6.85f, 18.7f, 5.3f);
}

const std::map<std::string, std::vector<Line>>& icons() {
    static const std::map<std::string, std::vector<Line>> all = [] {
        std::map<std::string, std::vector<Line>> m;
        Pen p;
        p.circle(12, 13.5f, 7.5f), p.seg(12, 13.5f, 12, 9.5f), p.seg(10, 2.5f, 14, 2.5f), p.seg(12, 2.5f, 12, 6), p.seg(18, 7, 19.5f, 5.5f);
        m["hotlap"] = std::move(p.lines), p = {};
        p.seg(5.5f, 21, 5.5f, 3.5f), p.move(5.5f, 4), p.line(17.5f, 4), p.line(15, 8), p.line(17.5f, 12), p.line(5.5f, 12);
        m["race"] = std::move(p.lines), p = {};
        p.seg(8.5f, 3, 4.5f, 21), p.seg(15.5f, 3, 19.5f, 21), p.seg(12, 4, 12, 6.5f), p.seg(12, 10.5f, 12, 13), p.seg(12, 17, 12, 20);
        m["freeroam"] = std::move(p.lines), p = {};
        cloud(p, 14.5f), p.seg(8.5f, 17.5f, 7.5f, 20.5f), p.seg(12.5f, 17.5f, 11.5f, 20.5f), p.seg(16.5f, 17.5f, 15.5f, 20.5f);
        m["rain"] = std::move(p.lines), p = {};
        p.move(13.5f, 2.5f), p.line(6, 13.5f), p.line(11.5f, 13.5f), p.line(10, 21.5f), p.line(18, 10), p.line(12.5f, 10), p.close();
        m["storm"] = std::move(p.lines), p = {};
        cloud(p, 17.5f);
        m["clouds"] = std::move(p.lines), p = {};
        p.seg(4, 8.5f, 20, 8.5f), p.seg(7, 12.5f, 20, 12.5f), p.seg(4, 16.5f, 18, 16.5f);
        m["fog"] = std::move(p.lines), p = {};
        // Wind: three streams, the top one curling up at its end, the bottom one down.
        p.move(3, 8.5f), p.line(14, 8.5f), p.arc(2.75f, true, false, 12.05f, 3.81f);
        p.seg(3, 12.5f, 11, 12.5f);
        p.move(3, 16.5f), p.line(16, 16.5f), p.arc(2.75f, true, true, 14.05f, 21.19f);
        m["wind"] = std::move(p.lines), p = {};
        sun(p);
        m["sun"] = std::move(p.lines), p = {};
        p.move(20, 13.5f), p.arc(8.5f, true, true, 10.5f, 4), p.arc(6.5f, false, false, 20, 13.5f), p.close();
        m["moon"] = std::move(p.lines), p = {};
        p.circle(12, 12, 8.5f), p.move(12, 7.5f), p.line(12, 12), p.line(15, 14);
        m["clock"] = std::move(p.lines), p = {};
        // A car from the side: its body over the wheels, the gap between them.
        p.move(5, 16), p.line(3.5f, 16), p.line(3.5f, 12.8f), p.line(6, 8.5f), p.line(15.5f, 8.5f), p.line(19, 12.7f), p.line(20.5f, 13.3f), p.line(20.5f, 16),
            p.line(19, 16);
        p.seg(9.5f, 16, 14.5f, 16), p.circle(7.2f, 16.2f, 1.9f), p.circle(16.8f, 16.2f, 1.9f);
        m["car"] = std::move(p.lines), p = {};
        // Jobs (docs/LAUNCHER.md): a pack (a box, its lid's edges), a download (an arrow down onto a tray), done (a
        // tick), and a caution (a triangle with its mark).
        p.move(3, 7.5f), p.line(12, 3), p.line(21, 7.5f), p.line(21, 16.5f), p.line(12, 21), p.line(3, 16.5f), p.close();
        p.move(3, 7.5f), p.line(12, 12), p.line(21, 7.5f), p.seg(12, 12, 12, 21);
        m["pack"] = std::move(p.lines), p = {};
        p.seg(12, 3, 12, 15), p.move(6.75f, 10.5f), p.line(12, 15.75f), p.line(17.25f, 10.5f), p.seg(4.5f, 20.25f, 19.5f, 20.25f);
        m["get"] = std::move(p.lines), p = {};
        p.move(4.5f, 12.75f), p.line(9, 17.25f), p.line(19.5f, 6.75f);
        m["check"] = std::move(p.lines), p = {};
        p.move(12, 2.67f), p.line(22, 20), p.line(2, 20), p.close(), p.seg(12, 9.33f, 12, 14.67f), p.seg(12, 17.6f, 12, 17.73f);
        m["caution"] = std::move(p.lines), p = {};
        // An update (docs/UPDATES.md): an arrow up from a bar.
        p.seg(12, 21, 12, 9), p.move(6.75f, 13.5f), p.line(12, 8.25f), p.line(17.25f, 13.5f), p.seg(4.5f, 3.75f, 19.5f, 3.75f);
        m["up"] = std::move(p.lines), p = {};
        // Online (docs/LAUNCHER.md "Online"): a padlock, a name's tag, an eye, two people, a slashed circle, arrows.
        p.move(5, 11), p.line(19, 11), p.line(19, 21), p.line(5, 21), p.close();
        p.move(8, 11), p.line(8, 8), p.arc(4, false, true, 16, 8), p.line(16, 11);
        m["lock"] = std::move(p.lines), p = {};
        p.move(3, 3), p.line(11, 3), p.line(21, 13), p.line(13, 21), p.line(3, 11), p.close(), p.circle(7.5f, 7.5f, 1.3f);
        m["tag"] = std::move(p.lines), p = {};
        p.move(2, 12), p.arc(12, false, true, 22, 12), p.arc(12, false, true, 2, 12), p.close(), p.circle(12, 12, 3);
        m["eye"] = std::move(p.lines), p = {};
        p.circle(9, 8, 3.5f), p.move(2.5f, 20), p.arc(6.5f, false, true, 15.5f, 20);
        p.move(15, 4.8f), p.arc(3.3f, false, true, 15.6f, 11.2f), p.move(17.5f, 14), p.arc(5, false, true, 21.5f, 20);
        m["seats"] = std::move(p.lines), p = {};
        p.circle(12, 12, 8.5f), p.seg(6, 6, 18, 18);
        m["no"] = std::move(p.lines), p = {};
        p.move(14.5f, 6), p.line(8.5f, 12), p.line(14.5f, 18);
        m["left"] = std::move(p.lines), p = {};
        p.move(9.5f, 6), p.line(15.5f, 12), p.line(9.5f, 18);
        m["right"] = std::move(p.lines), p = {};
        return m;
    }();
    return all;
}

} // namespace

bool has_line_icon(const std::string& name) { return icons().count(name) > 0; }

void register_launcher_elements() {
    static Rml::ElementInstancerGeneric<RulerElement> ruler;
    static Rml::ElementInstancerGeneric<LineIconElement> icon;
    static bool done = false;
    if (done) return;
    done = true;
    using Spec = Rml::StyleSheetSpecification;
    Spec::RegisterProperty("ruler-track-color", "#2a3445", false).AddParser("color");
    Spec::RegisterProperty("ruler-tick-color", "#3a4557", false).AddParser("color");
    Spec::RegisterProperty("ruler-lit-color", "#9ba6b8", false).AddParser("color");
    Spec::RegisterProperty("ruler-needle-color", "#7fa4ff", false).AddParser("color");
    Spec::RegisterProperty("icon-stroke", "1.75", false).AddParser("number");
    Rml::Factory::RegisterElementInstancer("ruler", &ruler);
    Rml::Factory::RegisterElementInstancer("line-icon", &icon);
}

void RulerElement::OnAttributeChange(const Rml::ElementAttributes& changed) {
    Rml::Element::OnAttributeChange(changed);
    DirtyLayout(); // (drawn again: OnRender reads them)
}

void RulerElement::OnRender() {
    Rml::RenderManager* rm = GetRenderManager();
    if (!rm) return;
    const float dp = GetContext()->GetDensityIndependentPixelRatio();
    const Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const float inset = 7 * dp, width = std::max(size.x - 2 * inset, 1.0f), base = 30 * dp;
    const float at = std::clamp(GetAttribute("at", 0.0f), 0.0f, 1.0f);
    const int ticks = std::max(GetAttribute("ticks", 21), 2), major = std::max(GetAttribute("major", 5), 1);
    const bool day = HasAttribute("day-from");
    const float from = GetAttribute("day-from", 0.0f), to = GetAttribute("day-to", 1.0f);
    const Colour fill = GetComputedValues().color().ToPremultiplied(GetComputedValues().opacity());
    const Colour track = color_of(*this, "ruler-track-color"), rest = color_of(*this, "ruler-tick-color");
    const Colour lit = color_of(*this, "ruler-lit-color"), needle = color_of(*this, "ruler-needle-color");
    const auto x_at = [&](float share) { return inset + width * share; };
    Rml::Mesh mesh;
    if (day) {
        // Dotted by night, solid while the sun is up (from `from` to `to`; past midnight when `from` is the later).
        const auto up = [&](float s) { return from <= to ? s >= from && s <= to : s >= from || s <= to; };
        for (float x = 0; x <= width; x += 4 * dp)
            if (!up(x / width)) bar(mesh, {inset + x + dp, base}, {1, 0}, 2 * dp, 2 * dp, 0, rest);
        const auto solid = [&](float a, float b) { bar(mesh, {x_at((a + b) / 2), base}, {1, 0}, width * (b - a), 2 * dp, 0, lit); };
        if (from <= to) solid(from, to);
        else solid(0, to), solid(from, 1);
        for (int i = 0; i < ticks; ++i) {
            const float s = float(i) / float(ticks - 1), h = (i % major == 0 ? 12 : 6) * dp;
            bar(mesh, {std::round(x_at(s)), base - 1 * dp - h / 2}, {0, 1}, h, 1 * dp, 0, up(s) ? lit : rest);
        }
    } else {
        bar(mesh, {x_at(0.5f), base + 0.5f * dp}, {1, 0}, width, 1 * dp, 0, track);
        if (at > 0) bar(mesh, {x_at(at / 2), base}, {1, 0}, width * at, 2 * dp, 0, fill);
        for (int i = 0; i < ticks; ++i) {
            const float s = float(i) / float(ticks - 1), h = (i % major == 0 ? 12 : 6) * dp;
            bar(mesh, {std::round(x_at(s)), base - h / 2}, {0, 1}, h, 1 * dp, 0, s <= at + 1e-4f ? lit : rest);
        }
    }
    bar(mesh, {x_at(at), (10 + 14) * dp}, {0, 1}, 28 * dp, 2 * dp, 0, needle);
    rm->MakeGeometry(std::move(mesh)).Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

void LineIconElement::OnAttributeChange(const Rml::ElementAttributes& changed) {
    Rml::Element::OnAttributeChange(changed);
    DirtyLayout();
}

void LineIconElement::OnRender() {
    Rml::RenderManager* rm = GetRenderManager();
    const auto found = icons().find(GetAttribute<Rml::String>("name", ""));
    if (!rm || found == icons().end()) return;
    const Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const float scale = std::min(size.x, size.y) / 24;
    const Vector2f origin = (size - Vector2f(24 * scale, 24 * scale)) * 0.5f;
    const Rml::Property* w = GetProperty("icon-stroke");
    const float stroke_width = (w ? w->Get<float>() : 1.75f) * scale;
    const Colour c = GetComputedValues().color().ToPremultiplied(GetComputedValues().opacity());
    Rml::Mesh mesh;
    for (const Line& l : found->second) {
        std::vector<Vector2f> pts;
        for (const Vector2f p : l.pts) pts.push_back(origin + p * scale);
        stroke(mesh, pts, l.closed, stroke_width, kFeather, c);
    }
    rm->MakeGeometry(std::move(mesh)).Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

} // namespace openac::ui
