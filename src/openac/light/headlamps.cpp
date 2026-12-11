#include "openac/light/headlamps.h"

#include <algorithm>
#include <cmath>

namespace openac::light {

namespace gr = gt3r::render;

namespace {

// A beam (not measured: tuned by eye against the track's lamps; docs/LIGHTING.md "Headlamps").
constexpr float kCone = 56;            // degrees across (its spread to the sides)
constexpr float kSharpness = 0.3f;     // full over the inner part of the cone
constexpr float kDown = 0.05f;         // aimed down so (2.9 degrees)
constexpr float kCutoff = 0.035f, kCutoffSoft = 0.03f; // its top: from 0.9 degrees under level to 0.8 over
constexpr float kRange = 60;           // metres
constexpr float kGradient = 0;
constexpr float kConcentration = 0.55f; // the road, seen by the beam at a glance, still lit
constexpr gr::Vec3 kColor{3.0f, 2.8f, 2.5f}; // warm white
constexpr float kAhead = 0.05f;        // in front of the lamp's glass

gr::Vec3 transformed(const gt3r::scene::Mesh& m, const float* p) {
    const auto& t = m.transform; // column-major
    return {t[0] * p[0] + t[4] * p[1] + t[8] * p[2] + t[12], t[1] * p[0] + t[5] * p[1] + t[9] * p[2] + t[13],
            t[2] * p[0] + t[6] * p[1] + t[10] * p[2] + t[14]};
}

struct Box {
    gr::Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    bool empty() const { return lo.x > hi.x; }
    void add(const gr::Vec3& p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
};

bool whitish(const ac::CarLamp& l) {
    const float hi = std::max({l.color[0], l.color[1], l.color[2]}), lo = std::min({l.color[0], l.color[1], l.color[2]});
    return !l.brake && hi > 0 && lo >= 0.6f * hi;
}

} // namespace

std::vector<gr::Vec3> headlamp_places(const gt3r::scene::Model& model, const std::vector<std::vector<int>>& lamps_of,
                                      const std::vector<ac::CarLamp>& lamps) {
    Box car;
    for (const gt3r::scene::Mesh& m : model.meshes)
        for (const gt3r::scene::Vertex& v : m.vertices) car.add(transformed(m, v.pos));
    if (car.empty()) return {};
    const float front = car.hi.z - 0.25f * (car.hi.z - car.lo.z);
    // Each side's headlamps' vertices (x of the car's middle: its left at +x).
    const float middle = 0.5f * (car.lo.x + car.hi.x);
    Box side[2];
    for (size_t k = 0; k < model.meshes.size() && k < lamps_of.size(); ++k) {
        const bool head = std::any_of(lamps_of[k].begin(), lamps_of[k].end(),
                                      [&](int i) { return i >= 0 && size_t(i) < lamps.size() && whitish(lamps[size_t(i)]); });
        if (!head) continue;
        for (const gt3r::scene::Vertex& v : model.meshes[k].vertices) {
            const gr::Vec3 p = transformed(model.meshes[k], v.pos);
            if (p.z >= front) side[p.x >= middle ? 0 : 1].add(p);
        }
    }
    std::vector<gr::Vec3> out;
    auto at = [&](const Box& b) { return gr::Vec3{0.5f * (b.lo.x + b.hi.x), 0.5f * (b.lo.y + b.hi.y), b.hi.z + kAhead}; };
    if (!side[0].empty() && !side[1].empty()) {
        out = {at(side[0]), at(side[1])};
    } else if (!side[0].empty() || !side[1].empty()) {
        const gr::Vec3 p = at(side[0].empty() ? side[1] : side[0]);
        out = {p, {2 * middle - p.x, p.y, p.z}};
    } else {
        const float x = std::max(0.5f * (car.hi.x - car.lo.x) - 0.3f, 0.2f);
        const float y = car.lo.y + std::min(0.6f, 0.5f * (car.hi.y - car.lo.y));
        out = {{middle + x, y, car.hi.z + kAhead}, {middle - x, y, car.hi.z + kAhead}};
    }
    return out;
}

void add_headlamp_beams(const std::vector<gr::Vec3>& places, const gr::Mat4& at, bool merged, std::vector<render::Light>& out) {
    if (places.empty()) return;
    render::Light l;
    l.direction = gr::normalize(at.transform_point({0, -kDown, 1}) - at.transform_point({0, 0, 0}));
    l.spot = kCone, l.sharpness = kSharpness, l.range = kRange, l.gradient = kGradient, l.color = kColor;
    l.cutoff = kCutoff, l.cutoff_soft = kCutoffSoft, l.concentration = kConcentration;
    l.specular = 1;
    if (merged) {
        gr::Vec3 mid{};
        for (const gr::Vec3& p : places) mid = mid + p;
        l.position = at.transform_point(mid * (1.0f / float(places.size())));
        l.color = kColor * float(places.size());
        out.push_back(l);
        return;
    }
    for (const gr::Vec3& p : places) {
        l.position = at.transform_point(p);
        out.push_back(l);
    }
}

} // namespace openac::light
