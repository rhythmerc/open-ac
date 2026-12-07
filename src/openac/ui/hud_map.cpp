#include "openac/ui/hud_map.h"

#include "openac/hud/track_map.h"
#include "openac/ui/hud_model.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/PropertyDefinition.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/StyleSheetSpecification.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace openac::ui {

namespace {

using Rml::Vector2f;
using Colour = Rml::ColourbPremultiplied;

// The mockup's sizes, in dp: the groove, the line, the lap so far, the car's dot and its rim, the start's tick.
constexpr float kGroove = 9, kLine = 3, kLap = 4, kCar = 6.5f, kCarRim = 3, kTickLong = 20, kTickWide = 5, kTickRim = 1.5f;
constexpr float kFeather = 1; // target pixels of soft edge: SDL's geometry has no antialiasing

Vector2f unit(Vector2f v) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y);
    return len > 1e-6f ? v / len : Vector2f(0, 0);
}

int vertex(Rml::Mesh& m, Vector2f p, Colour c) {
    Rml::Vertex v;
    v.position = p, v.colour = c, v.tex_coord = {0, 0};
    m.vertices.push_back(v);
    return int(m.vertices.size()) - 1;
}

void quad(Rml::Mesh& m, int a, int b, int c, int d) { // a b along one edge, c d along the other, same order
    m.indices.insert(m.indices.end(), {a, b, d, a, d, c});
}

// A line `width` wide through `pts` (closed: round to the first again), mitred at its corners, with a soft edge of
// `feather` outside it.
void stroke(Rml::Mesh& m, const std::vector<Vector2f>& pts, bool closed, float width, float feather, Colour c) {
    const size_t n = pts.size();
    if (n < 2) return;
    const Colour clear(0, 0, 0, 0);
    std::vector<std::array<int, 4>> rows; // outer left, left, right, outer right
    Vector2f last_dir(1, 0);
    for (size_t i = 0; i < n; ++i) {
        const bool has_prev = closed || i > 0, has_next = closed || i + 1 < n;
        Vector2f in = has_prev ? unit(pts[i] - pts[(i + n - 1) % n]) : Vector2f(0, 0);
        Vector2f out = has_next ? unit(pts[(i + 1) % n] - pts[i]) : Vector2f(0, 0);
        if (in.x == 0 && in.y == 0) in = out.x == 0 && out.y == 0 ? last_dir : out;
        if (out.x == 0 && out.y == 0) out = in;
        last_dir = out;
        const Vector2f n_in(-in.y, in.x), n_out(-out.y, out.x);
        Vector2f miter = unit(n_in + n_out);
        if (miter.x == 0 && miter.y == 0) miter = n_in;
        const float scale = 1 / std::max(miter.x * n_in.x + miter.y * n_in.y, 0.5f); // at most twice as long
        const float half = width / 2 * scale, outer = (width / 2 + feather) * scale;
        rows.push_back({vertex(m, pts[i] + miter * outer, clear), vertex(m, pts[i] + miter * half, c),
                        vertex(m, pts[i] - miter * half, c), vertex(m, pts[i] - miter * outer, clear)});
    }
    const size_t segments = closed ? n : n - 1;
    for (size_t i = 0; i < segments; ++i) {
        const auto &a = rows[i], &b = rows[(i + 1) % n];
        quad(m, a[0], b[0], a[1], b[1]);
        quad(m, a[1], b[1], a[2], b[2]);
        quad(m, a[2], b[2], a[3], b[3]);
    }
}

// A disc of `radius` with a soft edge.
void disc(Rml::Mesh& m, Vector2f at, float radius, float feather, Colour c) {
    const int segments = 28;
    const int middle = vertex(m, at, c);
    const Colour clear(0, 0, 0, 0);
    int first_in = -1, first_out = -1, prev_in = -1, prev_out = -1;
    for (int k = 0; k <= segments; ++k) {
        int in, out;
        if (k == segments) {
            in = first_in, out = first_out;
        } else {
            const float a = 6.2831853f * float(k) / float(segments);
            const Vector2f d(std::cos(a), std::sin(a));
            in = vertex(m, at + d * radius, c), out = vertex(m, at + d * (radius + feather), clear);
            if (k == 0) first_in = in, first_out = out;
        }
        if (prev_in >= 0) {
            m.indices.insert(m.indices.end(), {middle, prev_in, in});
            quad(m, prev_in, in, prev_out, out);
        }
        prev_in = in, prev_out = out;
    }
}

// A rectangle `along` long in the direction `u` and `across` wide, about `at`, with a soft edge.
void bar(Rml::Mesh& m, Vector2f at, Vector2f u, float along, float across, float feather, Colour c) {
    stroke(m, {at - u * (along / 2), at + u * (along / 2)}, false, across, feather, c);
    // (a stroke's ends are square but not feathered: the bar's ends are short)
}

Colour colour(Rml::Element* e, const char* property, float opacity) {
    const Rml::Property* p = e->GetProperty(property);
    const Rml::Colourb c = p ? p->Get<Rml::Colourb>() : Rml::Colourb(255, 255, 255, 255);
    return c.ToPremultiplied(opacity);
}

Rml::ElementInstancerGeneric<HudMapElement>& map_instancer() {
    static Rml::ElementInstancerGeneric<HudMapElement> i;
    return i;
}

} // namespace

HudMapElement::HudMapElement(const Rml::String& tag) : Rml::Element(tag) {}

void HudMapElement::register_element() {
    Rml::StyleSheetSpecification::RegisterProperty("map-line-color", "#eef1f673", false).AddParser("color");
    Rml::StyleSheetSpecification::RegisterProperty("map-groove-color", "#0a0f188c", false).AddParser("color");
    Rml::StyleSheetSpecification::RegisterProperty("map-car-color", "#7fa4ff", false).AddParser("color");
    Rml::StyleSheetSpecification::RegisterProperty("map-car-rim-color", "#0a0f18", false).AddParser("color");
    Rml::Factory::RegisterElementInstancer("hud-map", &map_instancer());
}

void HudMapElement::OnRender() {
    HudModel* model = HudModel::of(GetContext());
    Rml::RenderManager* rm = GetRenderManager();
    if (!model || !rm) return;
    const hud::Snapshot& v = model->values();
    const hud::TrackMap* map = v.track.map.get();
    if (!map || map->points.size() < 3) return;
    const Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const Vector2f origin = GetAbsoluteOffset(Rml::BoxArea::Content);
    const float dp = GetContext()->GetDensityIndependentPixelRatio();
    const float opacity = GetComputedValues().opacity();
    const Rml::Colourb chalk_c = GetComputedValues().color();
    const Colour chalk = chalk_c.ToPremultiplied(opacity), line = colour(this, "map-line-color", opacity),
                 groove = colour(this, "map-groove-color", opacity), car = colour(this, "map-car-color", opacity),
                 rim = colour(this, "map-car-rim-color", opacity);

    // Fitted to the box, the same scale both ways, with room for the groove and the car's dot at its edges.
    float lo_x = map->points[0][0], hi_x = lo_x, lo_z = map->points[0][1], hi_z = lo_z;
    for (const auto& p : map->points)
        lo_x = std::min(lo_x, p[0]), hi_x = std::max(hi_x, p[0]), lo_z = std::min(lo_z, p[1]), hi_z = std::max(hi_z, p[1]);
    const float margin = (kCar + kCarRim) * dp + kFeather;
    const float span_x = std::max(hi_x - lo_x, 1.0f), span_z = std::max(hi_z - lo_z, 1.0f);
    const float s = std::max(std::min((size.x - 2 * margin) / span_x, (size.y - 2 * margin) / span_z), 0.0f);
    const Vector2f middle(size.x / 2, size.y / 2);
    const float cx = (lo_x + hi_x) / 2, cz = (lo_z + hi_z) / 2;
    const auto place = [&](const std::array<float, 2>& p) { return Vector2f((p[0] - cx) * s, (p[1] - cz) * s) + middle; };

    const std::array<float, 8> key{size.x, size.y, dp, opacity, float(chalk_c.red) + float(chalk_c.alpha) / 256,
                                   float(line.alpha), float(groove.alpha), float(car.red)};
    if (map != line_for_ || key != line_key_ || !line_) {
        Rml::Mesh mesh;
        std::vector<Vector2f> pts;
        pts.reserve(map->points.size());
        for (const auto& p : map->points) pts.push_back(place(p));
        stroke(mesh, pts, true, kGroove * dp, kFeather, groove);
        stroke(mesh, pts, true, kLine * dp, kFeather, line);
        const Vector2f l = place(map->start_left), r = place(map->start_right);
        const Vector2f at = place(map->points[0]), u = unit(r - l);
        if (u.x != 0 || u.y != 0) {
            bar(mesh, at, u, (kTickLong + 2 * kTickRim) * dp, (kTickWide + 2 * kTickRim) * dp, kFeather, rim);
            bar(mesh, at, u, kTickLong * dp, kTickWide * dp, kFeather, chalk);
        }
        line_ = rm->MakeGeometry(std::move(mesh));
        line_for_ = map, line_key_ = key;
    }
    line_.Render(origin);

    // The lap so far, then the car.
    Rml::Mesh moving;
    if (!v.lap.out_lap && v.lap.distance > 0) {
        size_t before = 0;
        const auto end = map->at(v.lap.distance, &before);
        std::vector<Vector2f> pts;
        for (size_t i = 0; i <= before && i < map->points.size(); ++i) pts.push_back(place(map->points[i]));
        pts.push_back(place(end));
        stroke(moving, pts, false, kLap * dp, kFeather, chalk);
    }
    const Vector2f at = place(map->at(v.track.position));
    disc(moving, at, (kCar + kCarRim) * dp, kFeather, rim);
    disc(moving, at, kCar * dp, kFeather, car);
    if (!moving.indices.empty()) rm->MakeGeometry(std::move(moving)).Render(origin);
}

} // namespace openac::ui
