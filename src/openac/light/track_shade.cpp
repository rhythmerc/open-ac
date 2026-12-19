#include "openac/light/track_shade.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <thread>

namespace openac::light {

namespace gr = gt3r::render;
namespace scene = gt3r::scene;

namespace {

constexpr float kLeavesBack = 0.25f; // what leaves throw back, of what a wall or the ground does: they are dark, and shade each other
constexpr float kLift = 1.5f; // metres off its surface that a vertex looks from: past its own cells

// Directions over a half sphere about +z, as many as the light each brings counts (a spiral of even area, lifted).
const std::array<gr::Vec3, TrackShade::kRays>& rays() {
    static const auto dirs = [] {
        std::array<gr::Vec3, TrackShade::kRays> d;
        for (int i = 0; i < TrackShade::kRays; ++i) {
            const float r = std::sqrt((float(i) + 0.5f) / float(TrackShade::kRays)), a = float(i) * 2.39996323f;
            d[size_t(i)] = {r * std::cos(a), r * std::sin(a), std::sqrt(std::max(0.0f, 1 - r * r))};
        }
        return d;
    }();
    return dirs;
}

std::uint64_t key(int x, int y, int z) {
    const auto part = [](int v) { return std::uint64_t(std::uint32_t(v + (1 << 20)) & 0x1fffffu); };
    return part(x) << 42 | part(y) << 21 | part(z);
}

int cell(float v) { return int(std::floor(v)); } // (cells a metre across)

} // namespace

void TrackShade::only_near(const std::vector<Vec3>& places, float reach) {
    if (places.empty()) return;
    float lo[2] = {places[0].x, places[0].z}, hi[2] = {places[0].x, places[0].z};
    for (const Vec3& p : places) lo[0] = std::min(lo[0], p.x), hi[0] = std::max(hi[0], p.x), lo[1] = std::min(lo[1], p.z), hi[1] = std::max(hi[1], p.z);
    const auto square = [](float v) { return int(std::floor(v / float(kSquare))); };
    near_x_ = square(lo[0] - reach), near_z_ = square(lo[1] - reach);
    near_nx_ = square(hi[0] + reach) - near_x_ + 1, near_nz_ = square(hi[1] + reach) - near_z_ + 1;
    near_.assign(size_t(near_nx_) * size_t(near_nz_), 0);
    const int r = int(std::ceil(reach / float(kSquare)));
    int last_x = std::numeric_limits<int>::min(), last_z = 0;
    for (const Vec3& p : places) {
        const int x = square(p.x) - near_x_, z = square(p.z) - near_z_;
        if (x == last_x && z == last_z) continue;
        last_x = x, last_z = z;
        for (int dz = -r; dz <= r; ++dz)
            for (int dx = -r; dx <= r; ++dx)
                if (dx * dx + dz * dz <= r * r && x + dx >= 0 && z + dz >= 0 && x + dx < near_nx_ && z + dz < near_nz_)
                    near_[size_t(z + dz) * size_t(near_nx_) + size_t(x + dx)] = 1;
    }
}

bool TrackShade::near(float x0, float z0, float x1, float z1) const {
    if (near_.empty()) return true;
    const auto square = [](float v, int from, int n) { return std::clamp(int(std::floor(v / float(kSquare))) - from, -1, n); };
    const int ax = square(x0, near_x_, near_nx_), bx = square(x1, near_x_, near_nx_), az = square(z0, near_z_, near_nz_), bz = square(z1, near_z_, near_nz_);
    for (int z = std::max(az, 0); z <= std::min(bz, near_nz_ - 1); ++z)
        for (int x = std::max(ax, 0); x <= std::min(bx, near_nx_ - 1); ++x)
            if (near_[size_t(z) * size_t(near_nx_) + size_t(x)]) return true;
    return false;
}

void TrackShade::mark(const Vec3& a, const Vec3& b, const Vec3& c, bool leaves, std::uint64_t& last, std::uint32_t& last_brick) {
    if (!this->near(std::min({a.x, b.x, c.x}), std::min({a.z, b.z, c.z}), std::max({a.x, b.x, c.x}), std::max({a.z, b.z, c.z}))) return;
    const Vec3 ab = b - a, ac = c - a, bc = c - b, across = gr::cross(ab, ac);
    const float area = 0.5f * std::sqrt(gr::dot(across, across)), longest = std::sqrt(std::max({gr::dot(ab, ab), gr::dot(ac, ac), gr::dot(bc, bc)}));
    if (!(area > 1e-6f) || longest > 50000) return;
    if (longest > kSquare) { // (its parts far off left out)
        const Vec3 m = (a + b) * 0.5f, n = (b + c) * 0.5f, o = (c + a) * 0.5f;
        mark(a, m, o, leaves, last, last_brick), mark(m, b, n, leaves, last, last_brick);
        mark(o, n, c, leaves, last, last_brick), mark(m, n, o, leaves, last, last_brick);
        return;
    }
    // Opaque surfaces by more than their area: a slanted one shared between two cells still stops all of it. Leaves are no
    // ground (above_ground).
    const float share = leaves ? 0.5f : 1.5f;
    // Even points over it, the middles of n x n like triangles, no farther apart than half a cell.
    const int n = std::max(int(std::ceil(longest * 2)), 1);
    const float each = area / float(n * n), up = leaves ? 0.0f : 0.5f * across.y / float(n * n);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < 2 * (n - i) - 1; ++j) {
            const float third = (j & 1) ? 2.0f / 3 : 1.0f / 3;
            const Vec3 q = a + ab * ((float(i) + third) / float(n)) + ac * ((float(j / 2) + third) / float(n));
            const int x = cell(q.x), y = cell(q.y), z = cell(q.z);
            if (const std::uint64_t k = key(x >> 3, y >> 3, z >> 3); k != last) {
                auto it = index_.find(k);
                if (it == index_.end()) {
                    if (bricks_.size() * sizeof(Brick) >= kMostBytes) {
                        full_ = true;
                        continue;
                    }
                    it = index_.emplace(k, std::uint32_t(bricks_.size())).first;
                    bricks_.emplace_back();
                }
                last = k, last_brick = it->second;
            }
            Brick& brick = bricks_[last_brick];
            const size_t in = size_t((y & 7) * 64 + (z & 7) * 8 + (x & 7));
            const float by = std::ceil(each * share * kWhole), was = float(brick.hides[in] & ~kLeaves);
            // (Leaves' while they stopped the most of it when last added to.)
            const bool leafy = was > by ? (brick.hides[in] & kLeaves) != 0 : leaves;
            brick.hides[in] = std::uint16_t(int(std::min(float(kWhole), was + by)) | (leafy ? kLeaves : 0));
            brick.up[in] = std::int16_t(std::clamp(float(brick.up[in]) + up * kWhole, -30000.0f, 30000.0f));
        }
}

void TrackShade::add(const scene::Model& model, const std::array<float, 3>& at) {
    const Vec3 o{at[0], at[1], at[2]};
    std::uint64_t last = ~std::uint64_t(0); // (the brick last marked: most marks go to it again)
    std::uint32_t last_brick = 0;
    for (const scene::Mesh& mesh : model.meshes)
        for (const scene::Primitive& p : mesh.primitives) {
            if (p.flags & scene::kAlphaBlend) continue;
            for (std::uint32_t k = 0; k + 2 < p.index_count; k += 3) {
                Vec3 v[3];
                bool ok = true;
                for (int j = 0; j < 3 && ok; ++j) {
                    const std::uint32_t i = mesh.indices[size_t(p.first_index + k) + size_t(j)];
                    ok = i < mesh.vertices.size();
                    if (ok) v[j] = Vec3{mesh.vertices[i].pos[0], mesh.vertices[i].pos[1], mesh.vertices[i].pos[2]} + o;
                }
                if (ok) mark(v[0], v[1], v[2], (p.flags & scene::kAlphaTest) != 0, last, last_brick);
            }
        }
}

void TrackShade::finish() {
    if (bricks_.empty()) return;
    struct At { int x, y, z; std::uint32_t brick; };
    std::vector<At> all;
    all.reserve(index_.size());
    constexpr int kMost = std::numeric_limits<int>::max();
    int x1 = -kMost, z1 = -kMost;
    x0_ = z0_ = kMost;
    for (const auto& [k, b] : index_) {
        const auto part = [&](int shift) { return int(k >> shift & 0x1fffffu) - (1 << 20); };
        const At a{part(42), part(21), part(0), b};
        x0_ = std::min(x0_, a.x), x1 = std::max(x1, a.x), z0_ = std::min(z0_, a.z), z1 = std::max(z1, a.z);
        all.push_back(a);
    }
    index_ = {};
    nx_ = x1 - x0_ + 1, nz_ = z1 - z0_ + 1;
    columns_.assign(size_t(nx_) * size_t(nz_), {});
    std::sort(all.begin(), all.end(), [](const At& a, const At& b) { return a.z != b.z ? a.z < b.z : a.x != b.x ? a.x < b.x : a.y < b.y; });
    for (size_t i = 0; i < all.size();) {
        size_t end = i;
        while (end < all.size() && all[end].x == all[i].x && all[end].z == all[i].z) ++end;
        Column& c = columns_[size_t(all[i].z - z0_) * size_t(nx_) + size_t(all[i].x - x0_)];
        c.first = std::uint32_t(stack_.size()), c.low = std::int16_t(all[i].y), c.count = std::int16_t(all[end - 1].y - all[i].y + 1);
        stack_.resize(stack_.size() + size_t(c.count), ~0u);
        for (; i < end; ++i) stack_[c.first + size_t(all[i].y - c.low)] = all[i].brick;
    }
}

const TrackShade::Brick* TrackShade::brick(int x, int y, int z) const {
    x -= x0_, z -= z0_;
    if (x < 0 || z < 0 || x >= nx_ || z >= nz_) return nullptr;
    const Column& c = columns_[size_t(z) * size_t(nx_) + size_t(x)];
    y -= c.low;
    if (y < 0 || y >= c.count) return nullptr;
    const std::uint32_t b = stack_[c.first + size_t(y)];
    return b == ~0u ? nullptr : &bricks_[b];
}

float TrackShade::left(const Vec3& from, const Vec3& way, Vec3* met, bool* leaves) const {
    if (!std::isfinite(from.x + from.y + from.z + way.x + way.y + way.z)) return 1;
    const float o[3] = {from.x, from.y, from.z}, d[3] = {way.x, way.y, way.z};
    float light = 1, t = 0;
    bool any = false;
    // A brick at a time: none there, on to the next; else its cells in turn.
    while (t < kReach) {
        const float in = t + 1e-3f;
        int at[3];
        for (int k = 0; k < 3; ++k) at[k] = cell(o[k] + d[k] * in);
        const int bx = at[0] >> 3, by = at[1] >> 3, bz = at[2] >> 3, box[3] = {bx, by, bz};
        float out = kReach;
        for (int k = 0; k < 3; ++k)
            if (std::fabs(d[k]) > 1e-6f) out = std::min(out, (float((box[k] + (d[k] > 0)) * kSide) - o[k]) / d[k]);
        if (const Brick* b = brick(bx, by, bz)) {
            while (at[0] >> 3 == bx && at[1] >> 3 == by && at[2] >> 3 == bz && t < kReach) {
                const int hides = b->hides[(at[1] & 7) * 64 + (at[2] & 7) * 8 + (at[0] & 7)];
                if (const int h = hides & ~kLeaves) {
                    const float before = light;
                    light *= 1 - float(h) / float(kWhole);
                    // (What stopped most of it; if nothing did, the first of it.)
                    if (met && (!any || (before > 0.5f && light <= 0.5f))) {
                        *met = from + way * std::max(t - 0.5f, 0.0f);
                        if (leaves) *leaves = (hides & kLeaves) != 0;
                    }
                    any = true;
                    if (light < 0.02f) return 0;
                }
                int axis = 0;
                float next = std::numeric_limits<float>::max();
                for (int k = 0; k < 3; ++k) {
                    if (std::fabs(d[k]) <= 1e-6f) continue;
                    const float e = (float(at[k] + (d[k] > 0)) - o[k]) / d[k];
                    if (e < next) next = e, axis = k;
                }
                t = std::max(t, next), at[axis] += d[axis] > 0 ? 1 : -1;
            }
            t += 1e-3f; // (on, whatever the rounding at its edge)
        } else {
            t = std::max(out, t + 1e-3f);
        }
    }
    return light;
}

gr::Vec3 TrackShade::above_ground(Vec3 from) const {
    // Up from here, the first surface met from beneath: one facing up is the ground (a roof's or a bridge's underside
    // faces down, or both ways within a cell).
    for (int k = 0; k < 8; ++k) {
        const int x = cell(from.x), y = cell(from.y) + k, z = cell(from.z);
        const Brick* b = brick(x >> 3, y >> 3, z >> 3);
        if (!b) continue;
        const size_t in = size_t((y & 7) * 64 + (z & 7) * 8 + (x & 7));
        if ((b->hides[in] & ~kLeaves) < kWhole / 2) continue;
        if (b->up[in] > kWhole / 4) from.y = float(y) + 1.5f;
        break;
    }
    return from;
}

TrackShade::Seen TrackShade::seen(const Vec3& place, const Vec3& normal) const {
    if (empty()) return {};
    const float length = std::sqrt(gr::dot(normal, normal));
    const Vec3 n = length > 1e-3f ? normal * (1 / length) : Vec3{0, 1, 0};
    const Vec3 side = std::fabs(n.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}, across = gr::cross(n, side);
    const Vec3 t = across * (1 / std::sqrt(gr::dot(across, across))), b = gr::cross(n, t), from = above_ground(place + n * kLift);
    float sky = 0, ground = 0;
    int up = 0;
    for (const Vec3& r : rays()) {
        const Vec3 d = t * r.x + b * r.y + n * r.z;
        Vec3 met = from;
        bool leaves = false;
        const float l = left(from, d, &met, &leaves);
        if (d.y > 0) ++up, sky += l;
        else ground += l; // (past the track's own ground: more ground, in the sun)
        if (l < 1) ground += (1 - l) * left(met, {0, 1, 0}) * (leaves ? kLeavesBack : 1.0f);
    }
    return {up >= 4 ? sky / float(up) : left(from, {0, 1, 0}), ground / float(kRays)};
}

size_t TrackShade::paint(scene::Model& model, const std::array<float, 3>& at, int threads) const {
    if (empty()) return 0;
    const Vec3 o{at[0], at[1], at[2]};
    std::vector<scene::Vertex*> all;
    for (scene::Mesh& mesh : model.meshes)
        for (scene::Vertex& v : mesh.vertices)
            if (this->near(v.pos[0] + o.x, v.pos[2] + o.z, v.pos[0] + o.x, v.pos[2] + o.z)) all.push_back(&v);
    std::atomic<size_t> next{0};
    constexpr size_t kChunk = 2048;
    const auto work = [&] {
        for (size_t from; (from = next.fetch_add(kChunk)) < all.size();)
            for (size_t i = from; i < std::min(from + kChunk, all.size()); ++i) {
                scene::Vertex& v = *all[i];
                const Seen s = seen(Vec3{v.pos[0], v.pos[1], v.pos[2]} + o, {v.normal[0], v.normal[1], v.normal[2]});
                const auto byte = [](float x) { return std::uint32_t(std::lround(std::clamp(x, 0.0f, 1.0f) * 255)); };
                v.color = byte(s.sky) | byte(1 - s.ground) << 8 | 0xffff0000u;
            }
    };
    const size_t most = threads > 0 ? size_t(threads) : std::max<size_t>(std::thread::hardware_concurrency(), 1);
    std::vector<std::thread> pool;
    for (size_t k = 1; k < std::min(most, all.size() / kChunk + 1); ++k) pool.emplace_back(work);
    work();
    for (std::thread& p : pool) p.join();
    return all.size();
}

} // namespace openac::light
