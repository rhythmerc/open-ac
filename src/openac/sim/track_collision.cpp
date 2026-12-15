#include "openac/sim/track_collision.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/kn5.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace openac::sim {

namespace {

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

constexpr double kBoxMargin = 0.002; // m: more than rounding to float takes, anywhere on a track

// Möller and Trumbore: the distance along the ray, if it crosses the triangle.
std::optional<double> ray_triangle(const V3& o, const V3& d, const V3& a, const V3& e1, const V3& e2) {
    const V3 p = cross(d, e2);
    const double det = dot(e1, p);
    if (std::fabs(det) < 1e-12) return std::nullopt;
    const double inv = 1.0 / det;
    const V3 t = o - a;
    const double u = dot(t, p) * inv;
    if (u < 0 || u > 1) return std::nullopt;
    const V3 q = cross(t, e1);
    const double v = dot(d, q) * inv;
    if (v < 0 || u + v > 1) return std::nullopt;
    return dot(e2, q) * inv;
}

} // namespace

void read_surfaces(const std::string& text, std::vector<Surface>& into) {
    const ac::AcIni ini = ac::AcIni::parse(text);
    for (const std::string& s : ini.sections_starting("SURFACE_")) {
        Surface out;
        const auto key = ini.get(s, "KEY");
        if (!key || key->empty()) continue;
        out.key = upper(*key);
        out.friction = ini.number(s, "FRICTION", 1);
        out.damping = ini.number(s, "DAMPING", 0);
        out.valid_track = ini.number(s, "IS_VALID_TRACK", 1) != 0;
        out.pitlane = ini.number(s, "IS_PITLANE", 0) != 0;
        out.vibration_gain = ini.number(s, "VIBRATION_GAIN", 0), out.vibration_length = ini.number(s, "VIBRATION_LENGTH", 0);
        if (const auto wav = ini.get(s, "WAV")) {
            std::string w = *wav;
            const size_t dot = w.find_last_of('.');
            if (dot != std::string::npos) w.resize(dot);
            for (char& ch : w) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            out.sound = w;
        }
        const auto same = std::find_if(into.begin(), into.end(), [&](const Surface& x) { return x.key == out.key; });
        if (same != into.end()) *same = out;
        else into.push_back(out);
    }
}

std::optional<RayHit> FlatGround::cast(const V3& o, const V3& d, double max) const {
    if (std::fabs(d.y) < 1e-12) return std::nullopt;
    const double t = (y_ - o.y) / d.y;
    if (t < 0 || t > max) return std::nullopt;
    return RayHit{t, o + d * t, {0, o.y >= y_ ? 1.0 : -1.0, 0}, 0};
}

std::vector<Surface> with_wall(std::vector<Surface> surfaces) {
    Surface wall;
    wall.key = "WALL", wall.friction = 0.3f, wall.valid_track = false, wall.wall = true;
    surfaces.push_back(wall);
    return surfaces;
}

TrackCollision::TrackCollision(std::vector<Surface> surfaces) : surfaces_(with_wall(std::move(surfaces))) {}

int TrackCollision::surface_of_name(const std::string& name) const {
    size_t digits = 0;
    while (digits < name.size() && std::isdigit(static_cast<unsigned char>(name[digits]))) ++digits;
    if (digits == 0 || digits == name.size()) return -1;
    const std::string rest = upper(name.substr(digits));
    // The longest key the name goes on with; else the longest it holds further on (Brands Hatch's pit boxes stand on
    // 16CNC_PITS, its PITS: docs/formats/assetto_corsa.md "Track surfaces").
    int best = -1, inside = -1;
    size_t best_len = 0, inside_len = 0;
    for (size_t i = 0; i < surfaces_.size(); ++i) {
        const std::string& k = surfaces_[i].key;
        if (k.empty()) continue;
        if (k.size() > best_len && rest.compare(0, k.size(), k) == 0) best = int(i), best_len = k.size();
        else if (k.size() > inside_len && rest.find(k, 1) != std::string::npos) inside = int(i), inside_len = k.size();
    }
    return best >= 0 ? best : inside;
}

void TrackCollision::add_model(const ac::Kn5& m, const V3& offset, std::vector<std::string>& notes, const std::vector<unsigned>* numbers) {
    for (size_t n = 0; n < m.nodes.size(); ++n) {
        const ac::Kn5::Node& node = m.nodes[n];
        if (node.kind != ac::Kn5::Node::Mesh) continue;
        if (numbers && n < numbers->size() && ((*numbers)[n] & 0x80000000u)) continue; // (a drawn copy: stream::TrackPack::kDrawnCopy)
        const int surface = surface_of_name(node.name);
        const int counted = meshes_++;
        const int mesh = numbers && n < numbers->size() ? int((*numbers)[n] & 0x7fffffff) : counted;
        if (surface < 0) {
            if (!node.name.empty() && std::isdigit(static_cast<unsigned char>(node.name[0])))
                notes.push_back("mesh " + node.name + " starts with digits but names no surface");
            continue;
        }
        // Row vectors: p' = p x M, the place in 12..14.
        const std::array<float, 16> w = node.parent >= 0 ? m.world(node.parent) : std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        auto place = [&](const float* p) {
            return V3{p[0] * w[0] + p[1] * w[4] + p[2] * w[8] + w[12], p[0] * w[1] + p[1] * w[5] + p[2] * w[9] + w[13],
                      p[0] * w[2] + p[1] * w[6] + p[2] * w[10] + w[14]} + offset;
        };
        for (size_t i = 0; i + 2 < node.indices.size(); i += 3)
            add_triangle(place(node.vertices[node.indices[i]].pos), place(node.vertices[node.indices[i + 1]].pos),
                         place(node.vertices[node.indices[i + 2]].pos), surface, mesh);
    }
}

void TrackCollision::add_triangle(const V3& a, const V3& b, const V3& c, int surface, int mesh) {
    tris_.push_back({a, b - a, c - a, surface, mesh});
}

void TrackCollision::merge(const TrackCollision& other) {
    const size_t from = tris_.size();
    tris_.insert(tris_.end(), other.tris_.begin(), other.tris_.end());
    for (size_t i = from; i < tris_.size(); ++i)
        if (tris_[i].mesh >= 0) tris_[i].mesh += meshes_; // (each its own number still)
    meshes_ += other.meshes_;
}

void TrackCollision::build(double cell) {
    // At least the triangles' middle size across: a terrain of 30 m triangles over 36 x 25 km in 4 m squares was 34M
    // squares (2.5 GB); in squares its triangles' size, each over a few, and a few in each.
    std::vector<float> across;
    across.reserve(tris_.size());
    for (const Tri& t : tris_) {
        const V3 b = t.a + t.e1, c = t.a + t.e2;
        across.push_back(float(std::max(std::max({t.a.x, b.x, c.x}) - std::min({t.a.x, b.x, c.x}), std::max({t.a.z, b.z, c.z}) - std::min({t.a.z, b.z, c.z}))));
    }
    double middle = 0;
    if (!across.empty()) {
        std::nth_element(across.begin(), across.begin() + std::ptrdiff_t(across.size() / 2), across.end());
        middle = across[across.size() / 2];
    }
    std::vector<float>().swap(across);
    cell_ = std::max(cell, std::min(middle, 64.0));
    std::vector<std::pair<long long, unsigned>> in; // each cell a triangle's box is over
    for (unsigned i = 0; i < tris_.size(); ++i) {
        const Tri& t = tris_[i];
        const V3 b = t.a + t.e1, c = t.a + t.e2;
        const long long x0 = (long long)std::floor(std::min({t.a.x, b.x, c.x}) / cell_), x1 = (long long)std::floor(std::max({t.a.x, b.x, c.x}) / cell_);
        const long long z0 = (long long)std::floor(std::min({t.a.z, b.z, c.z}) / cell_), z1 = (long long)std::floor(std::max({t.a.z, b.z, c.z}) / cell_);
        for (long long x = x0; x <= x1; ++x)
            for (long long z = z0; z <= z1; ++z) in.emplace_back(key(x, z), i);
    }
    std::sort(in.begin(), in.end());
    size_t cells = 0;
    for (size_t i = 0; i < in.size(); ++i) cells += i == 0 || in[i].first != in[i - 1].first;
    size_t size = 16;
    while (size < 2 * cells) size *= 2;
    cells_.assign(size, {});
    near_.clear(), near_.reserve(in.size());
    Cell* now = nullptr;
    for (size_t i = 0; i < in.size(); ++i) {
        if (i == 0 || in[i].first != in[i - 1].first) {
            size_t at = place(in[i].first) & (size - 1);
            while (cells_[at].count) at = (at + 1) & (size - 1);
            now = &cells_[at];
            now->key = in[i].first, now->first = unsigned(i);
        }
        ++now->count;
        const Tri& t = tris_[in[i].second];
        const V3 b = t.a + t.e1, c = t.a + t.e2;
        const double p[3][3] = {{t.a.x, b.x, c.x}, {t.a.y, b.y, c.y}, {t.a.z, b.z, c.z}};
        Near n;
        n.tri = in[i].second;
        for (int k = 0; k < 3; ++k)
            n.lo[k] = float(std::min({p[k][0], p[k][1], p[k][2]}) - kBoxMargin), n.hi[k] = float(std::max({p[k][0], p[k][1], p[k][2]}) + kBoxMargin);
        near_.push_back(n);
    }
}

const TrackCollision::Cell* TrackCollision::cell(long long key) const {
    if (cells_.empty()) return nullptr;
    const size_t mask = cells_.size() - 1;
    for (size_t at = place(key) & mask; cells_[at].count; at = (at + 1) & mask)
        if (cells_[at].key == key) return &cells_[at];
    return nullptr;
}

bool TrackCollision::nothing_in(const V3& from, const V3& to) const {
    const float lo[3] = {float(from.x), float(from.y), float(from.z)}, hi[3] = {float(to.x), float(to.y), float(to.z)};
    for (long long x = (long long)std::floor(from.x / cell_), x1 = (long long)std::floor(to.x / cell_); x <= x1; ++x)
        for (long long z = (long long)std::floor(from.z / cell_), z1 = (long long)std::floor(to.z / cell_); z <= z1; ++z)
            if (const Cell* c = cell(key(x, z)))
                for (const Near *n = &near_[c->first], *end = n + c->count; n != end; ++n)
                    if (n->meets(lo, hi)) return false;
    return true;
}

std::optional<RayHit> TrackCollision::cast(const V3& o, const V3& d, double max) const {
    const V3 e = o + d * max;
    const long long x0 = (long long)std::floor(std::min(o.x, e.x) / cell_), x1 = (long long)std::floor(std::max(o.x, e.x) / cell_);
    const long long z0 = (long long)std::floor(std::min(o.z, e.z) / cell_), z1 = (long long)std::floor(std::max(o.z, e.z) / cell_);
    const float lo[3] = {float(std::min(o.x, e.x)), float(std::min(o.y, e.y)), float(std::min(o.z, e.z))};
    const float hi[3] = {float(std::max(o.x, e.x)), float(std::max(o.y, e.y)), float(std::max(o.z, e.z))};
    double best = std::numeric_limits<double>::infinity();
    const Tri* hit = nullptr;
    for (long long x = x0; x <= x1; ++x)
        for (long long z = z0; z <= z1; ++z) {
            const Cell* c = cell(key(x, z));
            if (!c) continue;
            for (const Near *n = &near_[c->first], *end = n + c->count; n != end; ++n) {
                if (!n->meets(lo, hi)) continue;
                const Tri& t = tris_[n->tri];
                const auto dist = ray_triangle(o, d, t.a, t.e1, t.e2);
                if (dist && *dist >= 0 && *dist <= max && *dist < best) best = *dist, hit = &t;
            }
        }
    if (!hit) return std::nullopt;
    V3 n = normalize(cross(hit->e1, hit->e2));
    if (dot(n, d) > 0) n = -n;
    return RayHit{best, o + d * best, n, hit->surface, hit->mesh};
}

} // namespace openac::sim
