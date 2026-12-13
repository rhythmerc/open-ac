#include "openac/render/windscreen.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace openac::render {

namespace {

gr::Vec3 point(const gt3r::scene::Mesh& m, const gr::Mat4& t, gt3r::u32 v) {
    return t.transform_point({m.vertices[v].pos[0], m.vertices[v].pos[1], m.vertices[v].pos[2]});
}

// Where a ray from `o` along `d` meets the triangle a b c (Moller and Trumbore), its distance; none: a negative.
float hit(const gr::Vec3& o, const gr::Vec3& d, const gr::Vec3& a, const gr::Vec3& b, const gr::Vec3& c) {
    const gr::Vec3 e1 = b - a, e2 = c - a, p = gr::cross(d, e2);
    const float det = gr::dot(e1, p);
    if (std::fabs(det) < 1e-9f) return -1;
    const float inv = 1 / det;
    const gr::Vec3 s = o - a;
    const float u = gr::dot(s, p) * inv;
    if (u < 0 || u > 1) return -1;
    const gr::Vec3 q = gr::cross(s, e1);
    const float v = gr::dot(d, q) * inv;
    if (v < 0 || u + v > 1) return -1;
    return gr::dot(e2, q) * inv;
}

} // namespace

std::optional<WindscreenGlass> find_windscreen(const gt3r::scene::Model& car, const gr::Vec3& eyes) {
    struct Hit {
        int mesh;
        gr::Vec3 at, normal;
    };
    std::vector<Hit> hits;
    constexpr float kPi = 3.14159265f, kReach = 2.0f;
    for (int yaw = -3; yaw <= 3; ++yaw)
        for (int pitch = 0; pitch < 4; ++pitch) {
            const float a = float(yaw) * 35.0f / 3 * kPi / 180, b = (-10.0f + 10.0f * float(pitch)) * kPi / 180;
            const gr::Vec3 d{std::sin(a) * std::cos(b), std::sin(b), std::cos(a) * std::cos(b)}; // (ahead: +z)
            float best = kReach;
            Hit found{-1, {}, {}};
            for (size_t mi = 0; mi < car.meshes.size(); ++mi) {
                const gt3r::scene::Mesh& m = car.meshes[mi];
                const gr::Mat4 t = gr::Mat4::from(m.transform);
                for (const gt3r::scene::Primitive& p : m.primitives) {
                    if (!(p.flags & gt3r::scene::kAlphaBlend)) continue;
                    for (gt3r::u32 i = p.first_index; i + 2 < p.first_index + p.index_count && i + 2 < m.indices.size(); i += 3) {
                        const gr::Vec3 A = point(m, t, m.indices[i]), B = point(m, t, m.indices[i + 1]), C = point(m, t, m.indices[i + 2]);
                        const float x = hit(eyes, d, A, B, C);
                        if (x > 0.05f && x < best) {
                            gr::Vec3 n = gr::normalize(gr::cross(B - A, C - A));
                            if (gr::dot(n, d) < 0) n = -n; // (away from the eyes)
                            best = x, found = {int(mi), eyes + d * x, n};
                        }
                    }
                }
            }
            if (found.mesh >= 0) hits.push_back(found);
        }
    std::map<int, int> count;
    for (const Hit& h : hits) ++count[h.mesh];
    WindscreenGlass g;
    gr::Vec3 middle{0, 0, 0}, normal{0, 0, 0};
    int n = 0;
    for (const Hit& h : hits)
        if (count[h.mesh] >= 3) middle = middle + h.at, normal = normal + h.normal, ++n;
    for (const auto& [mesh, c] : count)
        if (c >= 3) g.meshes.push_back(mesh);
    if (n < 3 || gr::length(normal) < 1e-3f) return std::nullopt;
    middle = middle * (1.0f / float(n));
    const gr::Vec3 out = gr::normalize(normal);
    gr::Vec3 up = gr::Vec3{0, 1, 0} - out * out.y;
    if (gr::length(up) < 0.1f) up = gr::Vec3{0, 0, 1} - out * out.z;
    up = gr::normalize(up);
    const gr::Vec3 across = gr::cross(up, out);
    // Car -> glass: the rows its axes, through the middle.
    gr::Mat4 m;
    const gr::Vec3 axes[3] = {across, up, out};
    for (int r = 0; r < 3; ++r) {
        m.m[size_t(0 * 4 + r)] = axes[r].x, m.m[size_t(1 * 4 + r)] = axes[r].y, m.m[size_t(2 * 4 + r)] = axes[r].z;
        m.m[size_t(3 * 4 + r)] = -gr::dot(axes[r], middle);
    }
    m.m[3] = m.m[7] = m.m[11] = 0, m.m[15] = 1;
    g.from_car = m;
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (const int mi : g.meshes) {
        const gt3r::scene::Mesh& mesh = car.meshes[size_t(mi)];
        const gr::Mat4 t = gr::Mat4::from(mesh.transform);
        for (gt3r::u32 v = 0; v < mesh.vertices.size(); ++v) {
            const float* nv = mesh.vertices[v].normal;
            const gr::Vec3 vn = gr::normalize(t.transform_point({nv[0], nv[1], nv[2]}) - t.transform_point({0, 0, 0}));
            if (std::fabs(gr::dot(vn, out)) < 0.7f) continue; // (side windows of the same mesh)
            const gr::Vec3 q = m.transform_point(point(mesh, t, v));
            if (std::fabs(q.z) > 0.12f) continue; // (a glass roof, a rear window of the same mesh: off its plane)
            lo[0] = std::min(lo[0], q.x), hi[0] = std::max(hi[0], q.x), lo[1] = std::min(lo[1], q.y), hi[1] = std::max(hi[1], q.y);
        }
    }
    if (hi[0] - lo[0] < 0.5f || hi[1] - lo[1] < 0.25f) return std::nullopt; // (a small screen, a deflector: none to wipe)
    for (int k = 0; k < 2; ++k) g.lo[k] = lo[k] - 0.02f, g.hi[k] = hi[k] + 0.02f;
    return g;
}

namespace {

// Each part's points at rest in the car's frame: along its triangles' edges every 2 cm (a blade of few vertices covers
// its length), at most 1,500 (spread over them).
std::vector<std::vector<gr::Vec3>> part_points(const std::vector<const gt3r::scene::Model*>& parts) {
    std::vector<std::vector<gr::Vec3>> points(parts.size());
    for (size_t k = 0; k < parts.size(); ++k) {
        std::vector<gr::Vec3> all;
        for (const gt3r::scene::Mesh& m : parts[k]->meshes) {
            const gr::Mat4 t = gr::Mat4::from(m.transform);
            for (size_t i = 0; i + 2 < m.indices.size(); i += 3)
                for (int e = 0; e < 3; ++e) {
                    const gr::Vec3 a = point(m, t, m.indices[i + size_t(e)]), b = point(m, t, m.indices[i + size_t((e + 1) % 3)]);
                    const int steps = std::min(200, 1 + int(gr::length(b - a) / 0.02f));
                    for (int s = 0; s < steps; ++s) all.push_back(a + (b - a) * (float(s) / float(steps)));
                }
        }
        const size_t step = std::max<size_t>(1, all.size() / 1500);
        for (size_t i = 0; i < all.size(); i += step) points[k].push_back(all[i]);
    }
    return points;
}

} // namespace

std::vector<std::vector<int>> wiper_cells(const WindscreenGlass& glass, const std::vector<const gt3r::scene::Model*>& parts,
                                          const std::vector<std::vector<gr::Mat4>>& frames) {
    constexpr int kX = Windscreen::kCellsX, kY = Windscreen::kCellsY;
    const std::vector<std::vector<gr::Vec3>> points = part_points(parts);
    const float cw = (glass.hi[0] - glass.lo[0]) / kX, ch = (glass.hi[1] - glass.lo[1]) / kY;
    const auto cell_of = [&](const gr::Vec3& q) {
        if (std::fabs(q.z) > 0.15f) return -1; // (off the glass: the arm's pivot, its linkage under the cowl)
        const int x = int(std::floor((q.x - glass.lo[0]) / cw)), y = int(std::floor((q.y - glass.lo[1]) / ch));
        return x < 0 || y < 0 || x >= kX || y >= kY ? -1 : y * kX + x;
    };
    std::vector<std::vector<int>> out(frames.size());
    for (size_t f = 0; f < frames.size(); ++f) {
        const std::vector<gr::Mat4>& now = frames[f];
        const std::vector<gr::Mat4>& next = frames[(f + 1) % frames.size()];
        std::set<int> cells;
        for (size_t k = 0; k < parts.size() && k < now.size() && k < next.size(); ++k)
            for (const gr::Vec3& p : points[k]) {
                const gr::Vec3 a = glass.from_car.transform_point(now[k].transform_point(p));
                const gr::Vec3 b = glass.from_car.transform_point(next[k].transform_point(p));
                const int steps = 1 + int(std::max(std::fabs(b.x - a.x) / cw, std::fabs(b.y - a.y) / ch) * 2);
                for (int s = 0; s <= steps; ++s)
                    if (const int c = cell_of(a + (b - a) * (float(s) / float(steps))); c >= 0) cells.insert(c);
            }
        out[f].assign(cells.begin(), cells.end());
    }
    return out;
}

WiperStroke wiper_stroke(const std::vector<const gt3r::scene::Model*>& parts, const std::vector<std::vector<gr::Mat4>>& frames) {
    WiperStroke s;
    const std::vector<std::vector<gr::Vec3>> points = part_points(parts);
    size_t count = 0;
    for (const auto& p : points) count += p.size();
    if (frames.empty() || count == 0) return s;
    // The points' mean distance between where frame `f` and frame `g` have them.
    const auto mean = [&](size_t f, size_t g) {
        double sum = 0;
        for (size_t k = 0; k < points.size() && k < frames[f].size() && k < frames[g].size(); ++k)
            for (const gr::Vec3& p : points[k]) sum += gr::length(frames[g][k].transform_point(p) - frames[f][k].transform_point(p));
        return float(sum / double(count));
    };
    float far = 0;
    for (size_t f = 0; f < frames.size(); ++f) {
        s.out.push_back(mean(0, f)), s.metres.push_back(mean(f, (f + 1) % frames.size()));
        if (s.out.back() > far) far = s.out.back(), s.turn = double(f) / double(frames.size());
    }
    for (float& o : s.out) o = far > 1e-4f ? o / far : 0.0f;
    return s;
}

float windscreen_drop_rate(float intensity) {
    if (intensity <= 0) return 0;
    return 1.1f * std::pow(std::min(intensity, 1.0f), 1.1f);
}

float windscreen_flow(float speed) {
    const float t = std::clamp((speed - 8) / 47, 0.0f, 1.0f); // 8 m/s .. 55 m/s
    return 0.7f * t * t * (3 - 2 * t);
}

} // namespace openac::render
