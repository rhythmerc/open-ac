#include "openac/formats/ac/kn5_simplify.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace openac::ac {

namespace {

static_assert(sizeof(Kn5::Vertex) == 44, "a vertex is 11 floats");

struct Prepared {
    size_t node = 0;
    std::vector<Kn5::Vertex> vertices; // the mesh's, each once
    std::vector<unsigned> indices;
    std::vector<float> attributes;     // normal, picture coordinates: 5 a vertex
    float distance = 1;                // m: the mesh's nearest point to the eye
    float scale = 1;                   // the mesh's frame's largest scale
    std::vector<unsigned> result;      // the last simplification's indices
};

constexpr size_t kAttributes = 5;

// The node's triangles `ix` into `p`, each vertex once (the simplifier reads a vertex of another index as a seam), with
// its normals and picture coordinates and its frame's largest scale (`w`: the frames above it).
void take_triangles(Prepared& p, const Kn5::Node& n, const std::vector<unsigned>& ix, const std::array<float, 16>& w) {
    std::vector<unsigned> remap(n.vertices.size());
    const size_t unique = meshopt_generateVertexRemap(remap.data(), ix.data(), ix.size(), n.vertices.data(), n.vertices.size(), sizeof(Kn5::Vertex));
    p.vertices.resize(unique);
    meshopt_remapVertexBuffer(p.vertices.data(), n.vertices.data(), n.vertices.size(), sizeof(Kn5::Vertex), remap.data());
    p.indices.resize(ix.size());
    meshopt_remapIndexBuffer(p.indices.data(), ix.data(), ix.size(), remap.data());
    for (const Kn5::Vertex& v : p.vertices) p.attributes.insert(p.attributes.end(), {v.normal[0], v.normal[1], v.normal[2], v.uv[0], v.uv[1]});
    p.scale = 0;
    for (int r = 0; r < 3; ++r) p.scale = std::max(p.scale, std::sqrt(w[r * 4] * w[r * 4] + w[r * 4 + 1] * w[r * 4 + 1] + w[r * 4 + 2] * w[r * 4 + 2]));
    if (!(p.scale > 1e-6f)) p.scale = 1;
}

// The mesh as simplified (`p.result`) back into its node, its vertices those still used.
void put_back(Kn5& model, Prepared& p) {
    Kn5::Node& n = model.nodes[p.node];
    if (p.indices.empty() || p.result.empty()) {
        n.vertices.clear(), n.indices.clear();
        return;
    }
    std::vector<Kn5::Vertex> v(p.vertices.size());
    const size_t used = meshopt_optimizeVertexFetch(v.data(), p.result.data(), p.result.size(), p.vertices.data(), p.vertices.size(), sizeof(Kn5::Vertex));
    v.resize(used);
    n.vertices = std::move(v);
    n.indices.assign(p.result.begin(), p.result.end()); // (fewer vertices than the mesh had: each fits 16 bits)
}

// The mesh's triangles allowed to move by `angle` as seen from the eye: `p.result`; its open edges stay.
size_t simplify(Prepared& p, float angle) {
    const float error = angle * p.distance / p.scale; // (in the mesh's own units)
    // A normal turned by 0.5 (about 30 degrees) or the picture moved by 0.02 of its size weigh as the place moved by the
    // change allowed at 1 mrad. (Weighed more, they keep three to four times as many triangles at the same angle on the
    // cabin checked: docs/formats/assetto_corsa.md.)
    const float wn = 0.002f * p.distance / p.scale, wu = 0.05f * p.distance / p.scale;
    const float weights[kAttributes] = {wn, wn, wn, wu, wu};
    p.result.resize(p.indices.size());
    const size_t n = meshopt_simplifyWithAttributes(p.result.data(), p.indices.data(), p.indices.size(), &p.vertices[0].pos[0], p.vertices.size(),
                                                    sizeof(Kn5::Vertex), p.attributes.data(), kAttributes * sizeof(float), weights, kAttributes,
                                                    nullptr, 0, error, meshopt_SimplifyErrorAbsolute | meshopt_SimplifyLockBorder | meshopt_SimplifyPrune,
                                                    nullptr);
    p.result.resize(n);
    return n / 3;
}

// Per vertex: on one of the mesh's open edges (an edge of a single triangle, its vertices joined by place, so a seam is
// not one).
std::vector<bool> on_open_edges(const Prepared& p) {
    std::vector<unsigned> place(p.vertices.size());
    meshopt_generatePositionRemap(place.data(), &p.vertices[0].pos[0], p.vertices.size(), sizeof(Kn5::Vertex));
    std::vector<unsigned long long> edges;
    edges.reserve(p.indices.size());
    for (size_t t = 0; t + 2 < p.indices.size(); t += 3)
        for (size_t e = 0; e < 3; ++e) {
            const unsigned a = place[p.indices[t + e]], b = place[p.indices[t + (e + 1) % 3]];
            edges.push_back((unsigned long long)std::min(a, b) << 32 | std::max(a, b));
        }
    std::sort(edges.begin(), edges.end());
    std::vector<bool> open_place(p.vertices.size(), false), out(p.vertices.size(), false);
    for (size_t i = 0, j; i < edges.size(); i = j) {
        for (j = i + 1; j < edges.size() && edges[j] == edges[i]; ++j) {
        }
        if (j - i == 1) open_place[edges[i] >> 32] = open_place[edges[i] & 0xffffffffu] = true;
    }
    for (size_t v = 0; v < p.vertices.size(); ++v) out[v] = open_place[place[v]];
    return out;
}

// The mesh's triangles for a distance's level (simplify_for_distance): `p.result`.
size_t simplify_for_level(Prepared& p, float angle, bool whole_parts) {
    const float error = angle * p.distance / p.scale; // (in the mesh's own units)
    // The simplifier weighs a normal or a picture coordinate that changes by d across a triangle as the place moved by d
    // times the triangle's size (times its weight), the same in any frame. A normal weighed by a half and turned by a
    // fifteenth of a radian (about 4 degrees) across a triangle thirty times the change allowed (thirty pixels, at the
    // distance it is made for) weighs as all of that change: its shading stays as it was, and its reflections. The picture
    // likewise, by a thirtieth of its size.
    constexpr float wn = 0.5f, wu = 1.0f;
    const float weights[kAttributes] = {wn, wn, wn, wu, wu};
    // Its open edges held where they are as far as the change allows (where they meet another mesh's, a gap that
    // shows the sky between a door and its wing otherwise).
    const std::vector<bool> open = on_open_edges(p);
    std::vector<unsigned char> keep(p.vertices.size(), 0);
    for (size_t v = 0; v < keep.size(); ++v)
        if (open[v]) keep[v] = whole_parts ? meshopt_SimplifyVertex_Lock : meshopt_SimplifyVertex_Priority;
    // Its seams (where its normals or picture coordinates part) move as far as those weigh. Its triangles kept of even
    // sizes (a vertex weighs as moved by a tenth of how far it goes: none grows much past ten times the change allowed):
    // the light the car's own shape lets in (render/sky_visibility.h, at each vertex) spread over a long thin triangle
    // shows as a streak across a panel.
    p.result.resize(p.indices.size());
    const size_t n = meshopt_simplifyWithAttributes(p.result.data(), p.indices.data(), p.indices.size(), &p.vertices[0].pos[0], p.vertices.size(),
                                                    sizeof(Kn5::Vertex), p.attributes.data(), kAttributes * sizeof(float), weights, kAttributes,
                                                    keep.data(), 0, error,
                                                    meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPermissive |
                                                        (whole_parts ? 0u : unsigned(meshopt_SimplifyPrune)) | meshopt_SimplifyRegularizeLight,
                                                    nullptr);
    p.result.resize(n);
    return n / 3;
}

} // namespace

EyeSimplified simplify_for_eye(Kn5& model, const std::vector<bool>& take, const EyeSimplify& opt) {
    EyeSimplified out;
    std::vector<Prepared> meshes;
    for (size_t i = 0; i < model.nodes.size(); ++i) {
        const Kn5::Node& n = model.nodes[i];
        if (i >= take.size() || !take[i] || n.kind != Kn5::Node::Mesh || !n.visible || !n.renderable || n.indices.size() < 3) continue;
        Prepared p;
        p.node = i;
        const std::array<float, 16> w = model.world(n.parent);
        auto place = [&](const Kn5::Vertex& v) {
            std::array<float, 3> o{};
            for (size_t k = 0; k < 3; ++k) o[k] = v.pos[0] * w[k] + v.pos[1] * w[4 + k] + v.pos[2] * w[8 + k] + w[12 + k];
            return o;
        };
        // Its triangles facing away from every corner of the head's reach (their front: counter-clockwise, the side the
        // model's normals point to): never seen, the back faces not being drawn.
        std::vector<unsigned> ix;
        for (size_t t = 0; t + 2 < n.indices.size(); t += 3) {
            const std::array<float, 3> a = place(n.vertices[n.indices[t]]), b = place(n.vertices[n.indices[t + 1]]), c = place(n.vertices[n.indices[t + 2]]);
            const float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const float f[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            bool seen = opt.head_reach <= 0 || (i < opt.all_faces.size() && opt.all_faces[i]);
            for (int corner = 0; corner < 8 && !seen; ++corner) {
                float d = 0;
                for (size_t k = 0; k < 3; ++k) d += (opt.eye[k] + ((corner >> k) & 1 ? opt.head_reach : -opt.head_reach) - a[k]) * f[k];
                seen = d > 0;
            }
            if (seen) ix.insert(ix.end(), {n.indices[t], n.indices[t + 1], n.indices[t + 2]});
            else ++out.unseen;
        }
        out.before += n.indices.size() / 3;
        if (ix.empty()) {
            p.vertices.clear(), p.result.clear();
            meshes.push_back(std::move(p));
            continue;
        }
        take_triangles(p, n, ix, w);
        // Its nearest point.
        float nearest = 1e9f;
        for (const Kn5::Vertex& v : p.vertices) {
            const std::array<float, 3> o = place(v);
            nearest = std::min(nearest, (o[0] - opt.eye[0]) * (o[0] - opt.eye[0]) + (o[1] - opt.eye[1]) * (o[1] - opt.eye[1]) + (o[2] - opt.eye[2]) * (o[2] - opt.eye[2]));
        }
        p.distance = std::max(std::sqrt(nearest), 0.05f); // (a mesh at the eye: as if 5 cm off)
        meshes.push_back(std::move(p));
    }
    // The meshes on a few threads, the largest first (a mesh is one thread's).
    std::vector<Prepared*> order;
    for (Prepared& p : meshes)
        if (!p.indices.empty()) order.push_back(&p);
    std::sort(order.begin(), order.end(), [](const Prepared* a, const Prepared* b) { return a->indices.size() > b->indices.size(); });
    const auto stopped = [&] { return opt.stop && *opt.stop; };
    constexpr float kClose = 1.01f; // the angle sought to this share of itself
    const float span = std::max(std::log(std::max(opt.most_angle / opt.least_angle, 1.0f)) / std::log(kClose), 1.0f);
    const float runs = 3 + std::ceil(std::log2(span)); // about, when over the budget
    int ran = 0;
    auto run = [&](float angle) {
        std::atomic<size_t> next{0}, t{0};
        const auto work = [&] {
            for (size_t i; (i = next++) < order.size() && !stopped();) t += simplify(*order[i], angle);
        };
        std::vector<std::thread> threads;
        for (unsigned k = 1; k < std::clamp(std::thread::hardware_concurrency(), 1u, 4u) && k < order.size(); ++k) threads.emplace_back(work);
        work();
        for (std::thread& th : threads) th.join();
        ++ran;
        if (opt.progress) opt.progress(std::min(float(ran) / runs, 1.0f));
        return t.load();
    };
    // The least angle that meets the budget: halved in steps of its logarithm between the two bounds.
    float angle = opt.least_angle;
    size_t kept = run(angle);
    if (kept > opt.budget) {
        float lo = opt.least_angle, hi = opt.most_angle;
        kept = run(hi);
        out.fits = kept <= opt.budget;
        angle = hi;
        if (out.fits) {
            for (int step = 0; step < 16 && hi / lo > kClose && !stopped(); ++step) {
                const float mid = std::sqrt(lo * hi);
                if (run(mid) <= opt.budget) hi = mid;
                else lo = mid;
            }
            angle = hi;
            kept = run(angle);
        }
    }
    for (Prepared& p : meshes) put_back(model, p);
    out.after = kept;
    out.angle = angle;
    return out;
}

DistanceSimplified simplify_for_distance(Kn5& model, float distance, float angle, bool whole_parts) {
    DistanceSimplified out;
    for (size_t i = 0; i < model.nodes.size(); ++i) {
        Kn5::Node& n = model.nodes[i];
        if (n.kind != Kn5::Node::Mesh || n.indices.size() < 3) continue;
        out.before += n.indices.size() / 3;
        Prepared p;
        p.node = i;
        take_triangles(p, n, std::vector<unsigned>(n.indices.begin(), n.indices.end()), model.world(n.parent));
        p.distance = std::max(distance, 0.05f);
        out.after += simplify_for_level(p, angle, whole_parts);
        put_back(model, p);
    }
    return out;
}

} // namespace openac::ac
