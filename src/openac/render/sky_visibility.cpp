#include "openac/render/sky_visibility.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace openac::render {

namespace scene = gt3r::scene;
using gt3r::u32;

namespace {

struct V3 {
    float x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 unit(V3 a) {
    const float l = std::sqrt(dot(a, a));
    return l > 0 ? a * (1.0f / l) : V3{0, 1, 0};
}
V3 pos(const scene::Vertex& v) { return {v.pos[0], v.pos[1], v.pos[2]}; }

struct Grid {
    V3 lo{};
    float cell = 0.04f;
    int nx = 0, ny = 0, nz = 0;
    std::vector<unsigned char> full;
    bool inside(int x, int y, int z) const { return x >= 0 && y >= 0 && z >= 0 && x < nx && y < ny && z < nz; }
    unsigned char& at(int x, int y, int z) { return full[(size_t(z) * size_t(ny) + size_t(y)) * size_t(nx) + size_t(x)]; }
    unsigned char at(int x, int y, int z) const { return full[(size_t(z) * size_t(ny) + size_t(y)) * size_t(nx) + size_t(x)]; }
    void mark(V3 p) {
        const int x = int(std::floor((p.x - lo.x) / cell)), y = int(std::floor((p.y - lo.y) / cell)),
                  z = int(std::floor((p.z - lo.z) / cell));
        if (inside(x, y, z)) at(x, y, z) = 1;
    }
};

bool blocks(const scene::Primitive& p) { return !(p.flags & scene::kAlphaBlend); }

// The triangle's cells: points over it no farther apart than half a cell.
void mark_triangle(Grid& g, V3 a, V3 b, V3 c) {
    const float longest = std::max({std::sqrt(dot(b - a, b - a)), std::sqrt(dot(c - b, c - b)), std::sqrt(dot(a - c, a - c))});
    const int n = std::clamp(int(std::ceil(longest / (g.cell * 0.5f))), 1, 400);
    for (int i = 0; i <= n; ++i)
        for (int j = 0; j <= n - i; ++j) {
            const float u = float(i) / float(n), v = float(j) / float(n);
            g.mark(a + (b - a) * u + (c - a) * v);
        }
}

} // namespace

size_t bake_sky_visibility(const std::vector<scene::Model*>& models, const SkyVisibilityOptions& opt,
                           const std::vector<const scene::Model*>& others) {
    V3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    size_t vertices = 0;
    std::vector<const scene::Model*> shading(models.begin(), models.end());
    shading.insert(shading.end(), others.begin(), others.end());
    for (const scene::Model* m : models)
        for (const scene::Mesh& mesh : m->meshes) vertices += mesh.vertices.size();
    for (const scene::Model* m : shading)
        for (const scene::Mesh& mesh : m->meshes) {
            for (const scene::Vertex& v : mesh.vertices) {
                lo = {std::min(lo.x, v.pos[0]), std::min(lo.y, v.pos[1]), std::min(lo.z, v.pos[2])};
                hi = {std::max(hi.x, v.pos[0]), std::max(hi.y, v.pos[1]), std::max(hi.z, v.pos[2])};
            }
        }
    if (vertices == 0) return 0;
    Grid g;
    const V3 size = hi - lo;
    g.cell = std::max(opt.cell, std::max({size.x, size.y, size.z}) / float(std::max(opt.max_cells, 8)));
    g.lo = lo - V3{g.cell, g.cell, g.cell};
    g.nx = int(size.x / g.cell) + 3, g.ny = int(size.y / g.cell) + 3, g.nz = int(size.z / g.cell) + 3;
    g.full.assign(size_t(g.nx) * size_t(g.ny) * size_t(g.nz), 0);
    for (const scene::Model* m : shading)
        for (const scene::Mesh& mesh : m->meshes)
            for (const scene::Primitive& p : mesh.primitives) {
                if (!blocks(p)) continue;
                for (u32 k = 0; k + 2 < p.index_count; k += 3) {
                    const u32* idx = &mesh.indices[size_t(p.first_index + k)];
                    if (idx[0] >= mesh.vertices.size() || idx[1] >= mesh.vertices.size() || idx[2] >= mesh.vertices.size()) continue;
                    mark_triangle(g, pos(mesh.vertices[idx[0]]), pos(mesh.vertices[idx[1]]), pos(mesh.vertices[idx[2]]));
                }
            }

    // Directions over a hemisphere about +Z, cosine-weighted (a spiral of even area on the disc, lifted): each ray an
    // equal share of the light.
    const int rays = std::max(opt.rays, 4);
    std::vector<V3> dirs;
    for (int i = 0; i < rays; ++i) {
        const float r = std::sqrt((float(i) + 0.5f) / float(rays)), a = float(i) * 2.39996323f;
        dirs.push_back({r * std::cos(a), r * std::sin(a), std::sqrt(std::max(0.0f, 1.0f - r * r))});
    }

    std::vector<scene::Vertex*> all;
    all.reserve(vertices);
    for (scene::Model* m : models)
        for (scene::Mesh& mesh : m->meshes)
            for (scene::Vertex& v : mesh.vertices) all.push_back(&v);
    const float step = g.cell * 0.5f, start = g.cell * 1.5f;
    auto work = [&](size_t from, size_t to) {
        for (size_t i = from; i < to; ++i) {
            scene::Vertex& v = *all[i];
            const V3 n = unit({v.normal[0], v.normal[1], v.normal[2]});
            const V3 t = unit(std::fabs(n.y) < 0.9f ? cross(n, {0, 1, 0}) : cross(n, {1, 0, 0}));
            const V3 b = cross(n, t);
            int open = 0;
            V3 bent{0, 0, 0}; // the open rays' sum
            for (const V3& d0 : dirs) {
                const V3 d = t * d0.x + b * d0.y + n * d0.z;
                V3 p = pos(v) + n * start + d * (g.cell * 0.5f);
                bool hit = false;
                for (;;) {
                    const int x = int(std::floor((p.x - g.lo.x) / g.cell)), y = int(std::floor((p.y - g.lo.y) / g.cell)),
                              z = int(std::floor((p.z - g.lo.z) / g.cell));
                    if (!g.inside(x, y, z)) break;
                    if (g.at(x, y, z)) {
                        hit = true;
                        break;
                    }
                    p = p + d * step;
                }
                if (!hit) ++open, bent = bent + d;
            }
            const float seen = std::max(opt.floor, float(open) / float(rays));
            const V3 dir = open > 0 ? unit(bent) : n;
            auto byte = [](float x) { return u32(std::lround(std::clamp(x * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f)); };
            v.color = byte(dir.x) | byte(dir.y) << 8 | byte(dir.z) << 16 | u32(std::lround(seen * 255.0f)) << 24;
        }
    };
    const size_t threads = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 16);
    std::vector<std::thread> pool;
    const size_t chunk = (all.size() + threads - 1) / threads;
    for (size_t k = 0; k < threads; ++k) {
        const size_t from = k * chunk, to = std::min(all.size(), from + chunk);
        if (from < to) pool.emplace_back(work, from, to);
    }
    for (std::thread& th : pool) th.join();
    return all.size();
}

} // namespace openac::render
