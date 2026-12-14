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

// Where a ray from `o` along `d` enters the box lo..hi, its distance (0 from inside); none before `reach`: a negative.
float enters(const gr::Vec3& o, const gr::Vec3& d, const gr::Vec3& lo, const gr::Vec3& hi, float reach) {
    float near = 0, far = reach;
    const float os[3] = {o.x, o.y, o.z}, ds[3] = {d.x, d.y, d.z}, ls[3] = {lo.x, lo.y, lo.z}, hs[3] = {hi.x, hi.y, hi.z};
    for (int k = 0; k < 3; ++k) {
        if (std::fabs(ds[k]) < 1e-9f) {
            if (os[k] < ls[k] || os[k] > hs[k]) return -1;
            continue;
        }
        float a = (ls[k] - os[k]) / ds[k], b = (hs[k] - os[k]) / ds[k];
        if (a > b) std::swap(a, b);
        near = std::max(near, a), far = std::min(far, b);
        if (near > far) return -1;
    }
    return near;
}

float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

} // namespace

std::vector<int> find_cabin_glass(const gt3r::scene::Model& car, const gr::Vec3& eyes, const std::vector<int>& skip) {
    // The main level's triangles in the car's frame, in runs of 16 (in their order, so mostly near each other) with
    // their box: blended (glass) or solid; those cut out (a grille, a net) let the rays through.
    struct Run {
        gr::Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        size_t first = 0, end = 0; // its points in `points`, three a triangle
        int mesh = 0;
        bool glass = false;
    };
    std::vector<gr::Vec3> points;
    std::vector<Run> runs;
    for (size_t mi = 0; mi < car.meshes.size(); ++mi) {
        const gt3r::scene::Mesh& m = car.meshes[mi];
        if (m.lod != 0) continue;
        const gr::Mat4 t = gr::Mat4::from(m.transform);
        for (const gt3r::scene::Primitive& p : m.primitives) {
            if (!(p.flags & gt3r::scene::kAlphaBlend) && (p.flags & gt3r::scene::kAlphaTest)) continue;
            for (gt3r::u32 i = p.first_index; i + 2 < p.first_index + p.index_count && i + 2 < m.indices.size(); i += 3) {
                if (runs.empty() || runs.back().end - runs.back().first >= 16 * 3 || i == p.first_index) {
                    Run r;
                    r.first = r.end = points.size(), r.mesh = int(mi), r.glass = (p.flags & gt3r::scene::kAlphaBlend) != 0;
                    runs.push_back(r);
                }
                Run& r = runs.back();
                for (int k = 0; k < 3; ++k) {
                    const gr::Vec3 q = point(m, t, m.indices[i + gt3r::u32(k)]);
                    points.push_back(q), ++r.end;
                    r.lo = {std::min(r.lo.x, q.x), std::min(r.lo.y, q.y), std::min(r.lo.z, q.z)};
                    r.hi = {std::max(r.hi.x, q.x), std::max(r.hi.y, q.y), std::max(r.hi.z, q.z)};
                }
            }
        }
    }
    // The nearest triangle along a ray from `o` past `from` and within `reach` (glass or solid as asked): its
    // distance and mesh (-2 - the mesh where solid).
    const auto nearest = [&](const gr::Vec3& o, const gr::Vec3& d, float from, float reach, bool glass, bool solid) {
        std::pair<float, int> best{reach, -1};
        const gr::Vec3 pad{0.001f, 0.001f, 0.001f};
        for (const Run& r : runs) {
            if (!(r.glass ? glass : solid) || enters(o, d, r.lo - pad, r.hi + pad, best.first) < 0) continue;
            for (size_t i = r.first; i + 2 < r.end; i += 3) {
                const float x = hit(o, d, points[i], points[i + 1], points[i + 2]);
                if (x > from && x < best.first) best = {x, r.glass ? r.mesh : -2 - r.mesh};
            }
        }
        return best;
    };
    constexpr float kPi = 3.14159265f, kReach = 4.0f, kBeyond = 0.6f;
    std::map<int, int> count;
    const auto cast = [&](const gr::Vec3& from, float yaw, float pitch) {
        const float a = yaw * kPi / 180, b = pitch * kPi / 180;
        const gr::Vec3 d{std::sin(a) * std::cos(b), std::sin(b), std::cos(a) * std::cos(b)}; // (ahead: +z)
        const auto [x, mesh] = nearest(from, d, 0.05f, kReach, true, true);
        if (mesh < 0) return; // (nothing, or the car's inside)
        if (nearest(from, d, x + 0.005f, x + kBeyond, false, true).second != -1) return; // (glass in front of something: a dial's)
        ++count[mesh];
    };
    // From the eyes and 15 cm to each side of them (past the seat's headrest behind them).
    for (const float side : {0.0f, -0.15f, 0.15f}) {
        const gr::Vec3 from = eyes + gr::Vec3{side, 0, 0};
        for (int yaw = 0; yaw < 360; yaw += 15)
            for (int pitch = -15; pitch <= 60; pitch += 15) cast(from, float(yaw), float(pitch));
        cast(from, 0, 90);
    }
    std::vector<int> out;
    for (const auto& [mesh, c] : count)
        if (c >= 2 && std::find(skip.begin(), skip.end(), mesh) == skip.end()) out.push_back(mesh);
    return out;
}

GlassPanels glass_panels(const gt3r::scene::Model& car, const WindscreenGlass& glass, const std::vector<int>& others, const gr::Vec3& eyes) {
    GlassPanels out;
    const gr::Mat4 to_car = gr::inverse(glass.from_car);
    const gr::Vec3 origin = to_car.transform_point({0, 0, 0});
    const gr::Vec3 normal = gr::normalize(to_car.transform_point({0, 0, 1}) - origin);
    out.windscreen.middle = to_car.transform_point({(glass.lo[0] + glass.hi[0]) / 2, (glass.lo[1] + glass.hi[1]) / 2, 0});
    out.windscreen.facing = normal;
    out.windscreen.area = (glass.hi[0] - glass.lo[0]) * (glass.hi[1] - glass.lo[1]);
    struct Sum {
        gr::Vec3 middle{}, facing{};
        float area = 0;
    } sums[3]; // left, right, rear
    std::set<int> meshes(glass.meshes.begin(), glass.meshes.end());
    meshes.insert(others.begin(), others.end());
    for (const int mi : meshes) {
        if (mi < 0 || size_t(mi) >= car.meshes.size()) continue;
        const gt3r::scene::Mesh& m = car.meshes[size_t(mi)];
        if (m.lod != 0) continue;
        const gr::Mat4 t = gr::Mat4::from(m.transform);
        for (const gt3r::scene::Primitive& p : m.primitives) {
            if (!(p.flags & gt3r::scene::kAlphaBlend)) continue;
            for (gt3r::u32 i = p.first_index; i + 2 < p.first_index + p.index_count && i + 2 < m.indices.size(); i += 3) {
                const gr::Vec3 a = point(m, t, m.indices[i]), b = point(m, t, m.indices[i + 1]), c = point(m, t, m.indices[i + 2]);
                const gr::Vec3 middle = (a + b + c) * (1.0f / 3), across = gr::cross(b - a, c - a);
                const float area = gr::length(across) / 2;
                if (area < 1e-8f || middle.y < eyes.y - 0.45f || gr::length(middle - eyes) > 2.5f) continue;
                gr::Vec3 n = across * (0.5f / area);
                if (gr::dot(n, middle - eyes) < 0) n = -n; // (out of the car: away from the eyes)
                // The windscreen's own (on its plane, within its extent, facing as it does): counted from its extent.
                const gr::Vec3 g = glass.from_car.transform_point(middle);
                if (std::fabs(g.z) < 0.12f && g.x >= glass.lo[0] && g.x <= glass.hi[0] && g.y >= glass.lo[1] && g.y <= glass.hi[1] &&
                    gr::dot(n, normal) > 0.7071f)
                    continue;
                const float ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
                int kind = -1;
                if (ax >= ay && ax >= az) kind = n.x > 0 ? 0 : 1;
                else if (az >= ay && n.z < 0) kind = 2;
                if (kind < 0) continue;
                Sum& s = sums[kind];
                s.middle = s.middle + middle * area, s.facing = s.facing + n * area, s.area += area;
            }
        }
    }
    for (size_t mi = 0; mi < car.meshes.size() && !out.roof; ++mi) {
        const gt3r::scene::Mesh& m = car.meshes[mi];
        if (m.lod != 0) continue;
        const gr::Mat4 t = gr::Mat4::from(m.transform);
        for (const gt3r::scene::Primitive& p : m.primitives) {
            if (!(p.flags & gt3r::scene::kAlphaBlend) && (p.flags & gt3r::scene::kAlphaTest)) continue;
            for (gt3r::u32 i = p.first_index; i + 2 < p.first_index + p.index_count && i + 2 < m.indices.size() && !out.roof; i += 3) {
                const float x = hit(eyes, {0, 1, 0}, point(m, t, m.indices[i]), point(m, t, m.indices[i + 1]), point(m, t, m.indices[i + 2]));
                out.roof = x > 0.05f && x < 1.0f;
            }
        }
    }
    GlassPanel* panels[3] = {&out.left, &out.right, &out.rear};
    for (int k = 0; k < 3; ++k)
        if (sums[k].area > 0) *panels[k] = {sums[k].middle * (1 / sums[k].area), gr::normalize(sums[k].facing), sums[k].area};
    return out;
}

GlassDrift cabin_glass_drift(const gr::Vec3& velocity, const gr::Vec3& accel, const gr::Vec3& down, float intensity) {
    // Each kind's two axes in the car's frame (Windscreen::Other): the side glass's its z (ahead) and y, the rear's x
    // and y, the roof's x and z.
    static const gr::Vec3 axes[Windscreen::kKinds][2] = {{{0, 0, 1}, {0, 1, 0}}, {{1, 0, 0}, {0, 1, 0}}, {{1, 0, 0}, {0, 0, 1}}};
    const gr::Vec3 air = -velocity; // (the air past the car, still air)
    const gr::Vec3 thrown{-accel.x, 0, -accel.z}; // (a bump's rise and fall left out: too quick to move them)
    GlassDrift out{};
    for (int k = 0; k < Windscreen::kKinds; ++k) {
        const gr::Vec3 &a = axes[k][0], &b = axes[k][1];
        float u = 0, v = 0;
        // The air along the glass: on the side glass and the roof nearly the car's own speed; in the rear glass's wake
        // little.
        const float ax = gr::dot(air, a), ay = gr::dot(air, b), along = std::hypot(ax, ay);
        const float reach = k == Windscreen::Rear ? 0.15f : k == Windscreen::Roof ? 0.8f : 1.0f;
        const float pushed = reach * smooth(5.5f, 55, along); // (m/s: none below 20 km/h, all of it at 200 km/h)
        if (along > 1e-3f) u += pushed * ax / along, v += pushed * ay / along;
        if (k == Windscreen::Side) v += 0.15f * pushed; // (lifted a little as the air goes up over the side)
        // Gravity down the glass when the air is slow (larger drops running down; the air holds them at speed).
        const float run = 0.02f * (1 - smooth(4, 15, along));
        u += run * gr::dot(down, a), v += run * gr::dot(down, b);
        // Thrown by braking, accelerating and turning, as on the windscreen.
        const float tx = gr::dot(thrown, a), ty = gr::dot(thrown, b), force = std::hypot(tx, ty);
        if (force > 1e-3f) {
            const float s = thrown_speed(force);
            u += s * tx / force, v += s * ty / force;
        }
        out.along[k][0] = u, out.along[k][1] = v;
        // The clinging drops: below gravity's reach, moved by the air from a faster flow than the running ones (the
        // air's push as a drop's height times the air's speed squared: a drop a quarter as tall needs it twice as
        // fast), sticking and slipping as they go.
        out.cling[k] = 0.03f * reach * smooth(14, 45, along);
        // The share running: more in heavier rain (drops merging past the size gravity moves), more at speed.
        const float rest = 0.12f + 0.13f * std::clamp(intensity / 0.6f, 0.0f, 1.0f);
        out.running[k] = rest + (0.6f - rest) * reach * smooth(8, 40, along);
    }
    return out;
}

float downpour(float intensity) { return smooth(0.3f, 0.7f, intensity); }

float glass_film(float intensity, float speed) { return downpour(intensity) * (1 - 0.35f * smooth(15, 50, speed)); }

float thrown_speed(float force) { return 0.25f * smooth(1.5f, 9.0f, force); }

float cabin_glass_rate(Windscreen::GlassKind kind, float speed) {
    const float moving = smooth(3, 25, speed);
    switch (kind) {
    case Windscreen::Side: return 0.35f - 0.18f * moving;
    case Windscreen::Rear: return 0.8f - 0.65f * moving;
    default: return 1.0f;
    }
}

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
            // (Glass facing the side, a side window the rays at the sides reach: not the windscreen, nor its plane. Counted,
            // it tilted the plane towards that side; the far side's glass and wiper then lay off it, never wiped: the RX-7's.)
            if (found.mesh >= 0 && std::fabs(found.normal.x) < 0.6f) hits.push_back(found);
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

ScreenCling windscreen_cling(float speed, float intensity) {
    ScreenCling c;
    c.speed = 0.04f * smooth(14, 45, speed);
    const float rest = 0.12f + 0.13f * std::clamp(intensity / 0.6f, 0.0f, 1.0f);
    c.running = rest + (0.6f - rest) * smooth(8, 40, speed);
    return c;
}

float glass_drying(float intensity, float speed) {
    return (1 - smooth(0, 0.03f, intensity)) * (1 + std::max(speed, 0.0f) / 15);
}

void GlassPast::record(const State& now) {
    // A new entry each 1/64 of a drop the clock moves (none while it stands still: the drops given keep the time they
    // were given); back a drop and a little more.
    if (entries_.empty() || now.clock > moved_.clock) moved_ = now; // (when it last moved: the newest drops' time)
    if (entries_.empty() || now.clock >= entries_.back().clock + 1.0 / 64) entries_.push_back(now);
    while (entries_.size() > 2 && entries_[1].clock < now.clock - 1.1) entries_.pop_front();
}

GlassPast::State GlassPast::at(double clock, const State& now) const {
    if (entries_.empty()) return now;
    if (clock >= moved_.clock) return moved_;
    if (clock <= entries_.front().clock) return entries_.front();
    // The last entry at or before it, and the next (or now): straight between them.
    size_t i = entries_.size() - 1;
    while (i > 0 && entries_[i].clock > clock) --i;
    const State* a = &entries_[i];
    const State* b = i + 1 < entries_.size() ? &entries_[i + 1] : &moved_;
    const double span = b->clock - a->clock, t = span > 1e-9 ? std::clamp((clock - a->clock) / span, 0.0, 1.0) : 1.0;
    State s;
    s.clock = clock, s.dry = a->dry + (b->dry - a->dry) * t;
    for (int k = 0; k < 2; ++k)
        s.run[k] = a->run[k] + (b->run[k] - a->run[k]) * t, s.cling[k] = a->cling[k] + (b->cling[k] - a->cling[k]) * t;
    return s;
}

void GlassPast::table(const State& now, float past[Windscreen::kPast][4], float dried[Windscreen::kPast]) const {
    for (int k = 0; k < Windscreen::kPast; ++k) {
        const State s = at(now.clock - double(k) / (Windscreen::kPast - 1), now);
        past[k][0] = float(now.run[0] - s.run[0]), past[k][1] = float(now.run[1] - s.run[1]);
        past[k][2] = float(now.cling[0] - s.cling[0]), past[k][3] = float(now.cling[1] - s.cling[1]);
        dried[k] = float(now.dry - s.dry);
    }
}

void glass_boxes(const gt3r::scene::Model& car, const WindscreenGlass& glass, const std::vector<int>& meshes, float eyes_z,
                 float box[Windscreen::kKinds][4]) {
    float lo[Windscreen::kKinds][2], hi[Windscreen::kKinds][2];
    for (int k = 0; k < Windscreen::kKinds; ++k) lo[k][0] = lo[k][1] = 1e9f, hi[k][0] = hi[k][1] = -1e9f;
    const gr::Mat4& g = glass.from_car;
    for (const int mi : meshes) {
        if (mi < 0 || size_t(mi) >= car.meshes.size()) continue;
        const gt3r::scene::Mesh& m = car.meshes[size_t(mi)];
        const gr::Mat4 t = gr::Mat4::from(m.transform);
        const gr::Vec3 o = t.transform_point({0, 0, 0});
        for (const gt3r::scene::Primitive& p : m.primitives) {
            if (!(p.flags & gt3r::scene::kAlphaBlend)) continue;
            for (gt3r::u32 i = p.first_index; i < p.first_index + p.index_count && i < m.indices.size(); ++i) {
                const gt3r::u32 v = m.indices[i];
                const gr::Vec3 q = point(m, t, v);
                const float* nv = m.vertices[v].normal;
                const gr::Vec3 n = gr::normalize(t.transform_point({nv[0], nv[1], nv[2]}) - o);
                // The windscreen's own (as the shader tells it: facing as its plane, on it).
                const gr::Vec3 gn = g.transform_point(n) - g.transform_point({0, 0, 0}), gq = g.transform_point(q);
                if (std::fabs(gn.z) >= 0.72f && std::fabs(gq.z) <= 0.15f) continue;
                const float ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
                int kind;
                float a, b;
                if (ax >= ay && ax >= az) kind = Windscreen::Side, a = q.z, b = q.y;
                else if (ay >= az) kind = Windscreen::Roof, a = q.x, b = q.z;
                else if (q.z < eyes_z) kind = Windscreen::Rear, a = q.x, b = q.y;
                else continue; // (facing ahead: the windscreen's drops, no edges kept)
                lo[kind][0] = std::min(lo[kind][0], a), lo[kind][1] = std::min(lo[kind][1], b);
                hi[kind][0] = std::max(hi[kind][0], a), hi[kind][1] = std::max(hi[kind][1], b);
            }
        }
    }
    for (int k = 0; k < Windscreen::kKinds; ++k) {
        if (lo[k][0] > hi[k][0]) {
            box[k][0] = box[k][1] = -1e9f, box[k][2] = box[k][3] = 1e9f;
            continue;
        }
        box[k][0] = lo[k][0] - 0.01f, box[k][1] = lo[k][1] - 0.01f, box[k][2] = hi[k][0] + 0.01f, box[k][3] = hi[k][1] + 0.01f;
    }
}

} // namespace openac::render
