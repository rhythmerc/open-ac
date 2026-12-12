#include "openac/ui/hud_map.h"

#include "openac/hud/track_map.h"
#include "openac/ui/hud_model.h"
#include "openac/ui/strokes.h"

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

// The mockup's sizes, in dp: the groove, the line, the lap so far, the car's dot and its rim, the start's tick.
constexpr float kGroove = 9, kLine = 3, kLap = 4, kCar = 6.5f, kOther = 3.6f, kCarRim = 3, kTickLong = 20, kTickWide = 5, kTickRim = 1.5f;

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
    if (map && map->area()) return render_area(*map);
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
    // The others in the race: smaller, in chalk, the leader brightest.
    Colour others = chalk;
    others.red = Rml::byte(others.red * 0.78f), others.green = Rml::byte(others.green * 0.78f), others.blue = Rml::byte(others.blue * 0.78f), others.alpha = Rml::byte(others.alpha * 0.78f);
    for (size_t i = 0; i < v.track.others.size(); ++i) {
        const Vector2f o = place(map->at(v.track.others[i]));
        disc(moving, o, (kOther + kCarRim) * dp, kFeather, rim);
        disc(moving, o, kOther * dp, kFeather, int(i) == v.track.leader ? chalk : others);
    }
    const Vector2f at = place(map->at(v.track.position));
    disc(moving, at, (kCar + kCarRim) * dp, kFeather, rim);
    disc(moving, at, kCar * dp, kFeather, car);
    if (!moving.indices.empty()) rm->MakeGeometry(std::move(moving)).Render(origin);
}

void HudMapElement::render_area(const hud::TrackMap& map) {
    const hud::Snapshot& v = HudModel::of(GetContext())->values();
    Rml::RenderManager* rm = GetRenderManager();
    const Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const Vector2f origin = GetAbsoluteOffset(Rml::BoxArea::Content);
    const float dp = GetContext()->GetDensityIndependentPixelRatio();
    const float opacity = GetComputedValues().opacity();
    const Colour chalk = GetComputedValues().color().ToPremultiplied(opacity), line = colour(this, "map-line-color", opacity),
                 groove = colour(this, "map-groove-color", opacity), car = colour(this, "map-car-color", opacity),
                 rim = colour(this, "map-car-rim-color", opacity);
    // A disc as wide as the box allows; the area within `radius` m of the car in it, the car's heading up: a point d
    // (x and z, m, from the car) at (-fz dx + fx dz, -fx dx - fz dz) (the heading turned to (0, -1)), scaled.
    const float round = std::min(size.x, size.y) / 2, inner = round - kGroove * dp / 2;
    const float s = inner / map.radius, r2 = map.radius * map.radius;
    const Vector2f middle(size.x / 2, size.y / 2);
    const float hx = v.track.here[0], hz = v.track.here[1], fx = v.track.heading[0], fz = v.track.heading[1];
    const auto place = [&](float dx, float dz) { return Vector2f(-fz * dx + fx * dz, -fx * dx - fz * dz) * s + middle; };
    Rml::Mesh mesh;
    disc(mesh, middle, round, kFeather, groove);
    // Each road in the disc: its runs inside, cut where they cross its edge.
    std::vector<Vector2f> run;
    const auto end_run = [&] {
        if (run.size() >= 2) stroke(mesh, run, false, kLine * dp, kFeather, line);
        run.clear();
    };
    for (size_t k = 0; k < map.roads.size(); ++k) {
        const auto& b = map.boxes[k];
        if (b[0] > hx + map.radius || b[2] < hx - map.radius || b[1] > hz + map.radius || b[3] < hz - map.radius) continue;
        const auto& road = map.roads[k];
        for (size_t i = 0; i < road.size(); ++i) {
            const float ax = road[i][0] - hx, az = road[i][1] - hz;
            const bool in = ax * ax + az * az <= r2;
            if (i > 0) {
                const float px = road[i - 1][0] - hx, pz = road[i - 1][1] - hz;
                const bool was = px * px + pz * pz <= r2;
                if (in != was || (!in && !was)) {
                    // Where p + t (a - p) meets the edge: the roots of |p + t d|^2 = r^2 within the step.
                    const float dx = ax - px, dz = az - pz, qa = dx * dx + dz * dz, qb = 2 * (px * dx + pz * dz), qc = px * px + pz * pz - r2;
                    const float disc2 = qb * qb - 4 * qa * qc;
                    if (qa > 0 && disc2 >= 0) {
                        const float root = std::sqrt(disc2), t0 = (-qb - root) / (2 * qa), t1 = (-qb + root) / (2 * qa);
                        if (!was && !in) { // through the disc in one step
                            if (t0 >= 0 && t1 <= 1) {
                                end_run();
                                run = {place(px + dx * t0, pz + dz * t0), place(px + dx * t1, pz + dz * t1)};
                                end_run();
                            }
                        } else if (in) { // coming in
                            end_run();
                            run.push_back(place(px + dx * std::clamp(t0, 0.f, 1.f), pz + dz * std::clamp(t0, 0.f, 1.f)));
                        } else { // going out
                            run.push_back(place(px + dx * std::clamp(t1, 0.f, 1.f), pz + dz * std::clamp(t1, 0.f, 1.f)));
                            end_run();
                        }
                    }
                }
            }
            if (in) run.push_back(place(ax, az));
        }
        end_run();
    }
    // The traffic near, then the car.
    Colour others = chalk;
    others.red = Rml::byte(others.red * 0.78f), others.green = Rml::byte(others.green * 0.78f), others.blue = Rml::byte(others.blue * 0.78f), others.alpha = Rml::byte(others.alpha * 0.78f);
    for (const auto& o : v.track.nearby) {
        const float dx = o[0] - hx, dz = o[1] - hz;
        if (dx * dx + dz * dz > r2) continue;
        disc(mesh, place(dx, dz), (kOther + kCarRim) * dp, kFeather, rim);
        disc(mesh, place(dx, dz), kOther * dp, kFeather, others);
    }
    disc(mesh, middle, (kCar + kCarRim) * dp, kFeather, rim);
    disc(mesh, middle, kCar * dp, kFeather, car);
    rm->MakeGeometry(std::move(mesh)).Render(origin);
}

} // namespace openac::ui
