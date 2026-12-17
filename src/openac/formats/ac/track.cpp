#include "openac/formats/ac/track.h"

#include "openac/formats/ac/ac_text.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <memory>

namespace openac::ac {

namespace {

std::string base_name(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

std::optional<std::string> read_text(const std::string& path) {
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

// `rel` under `root` as the folder spells it, each part's case aside (Assetto Corsa is a Windows game: a track's
// models_F1.ini is its layout f1's); "" when not there.
std::string as_spelled(const std::string& root, const std::string& rel) {
    if (gt3r::host_path_exists(root + "/" + rel)) return rel;
    const auto lower = [](std::string t) {
        std::transform(t.begin(), t.end(), t.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return t;
    };
    std::string at, out;
    size_t from = 0;
    while (from <= rel.size()) {
        size_t cut = rel.find_first_of("/\\", from);
        if (cut == std::string::npos) cut = rel.size();
        const std::string part = rel.substr(from, cut - from);
        from = cut + 1;
        if (part.empty()) continue;
        std::string found;
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(root + at))
            if (lower(e.name) == lower(part)) {
                found = e.name;
                break;
            }
        if (found.empty()) return {};
        at += "/" + found, out += (out.empty() ? "" : "/") + found;
    }
    return out;
}

// [MODEL_n] FILE, POSITION, ROTATION of a models.ini.
std::vector<TrackLayout::Model> read_models_ini(const std::string& root, const std::string& text, bool absent_too) {
    const AcIni ini = AcIni::parse(text);
    std::vector<TrackLayout::Model> out;
    for (const std::string& section : ini.sections_starting("MODEL_")) {
        const auto file = ini.get(section, "FILE");
        if (!file || file->empty()) continue;
        const std::string spelled = as_spelled(root, *file);
        if (spelled.empty() && !absent_too) continue;
        TrackLayout::Model m;
        m.file = spelled.empty() ? *file : spelled;
        if (const auto p = ini.vec3(section, "POSITION")) m.position = *p;
        if (const auto r = ini.vec3(section, "ROTATION")) m.rotation = *r;
        out.push_back(m);
    }
    return out;
}

} // namespace

std::string TrackLayout::data_dir() const { return layout.empty() ? root + "/data" : root + "/" + layout + "/data"; }
std::string TrackLayout::ai_dir() const { return layout.empty() ? root + "/ai" : root + "/" + layout + "/ai"; }

std::vector<TrafficPlace> TrackLayout::traffic_places() const {
    const std::string mine = traffic_folder(root);
    std::vector<std::string> traffic, ai{ai_dir()}, data{data_dir()};
    if (!layout.empty()) traffic.push_back(mine + "/" + layout), ai.push_back(root + "/ai"), data.push_back(root + "/data");
    traffic.push_back(mine);
    return openac::traffic_places(traffic, ai, data);
}

std::vector<std::string> track_layouts(const std::string& root) {
    std::vector<std::string> out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(root))
        if (e.dir && e.name != "data" && e.name != "ui" && e.name != "ai" && e.name != "skins" && e.name != "extension" &&
            gt3r::host_is_directory(root + "/" + e.name + "/data"))
            out.push_back(e.name);
    std::sort(out.begin(), out.end());
    return out;
}

std::optional<TrackLayout> track_layout(const std::string& root, const std::string& layout, bool absent_too) {
    TrackLayout t;
    t.root = root;
    t.layout = layout;
    const std::vector<std::string> layouts = track_layouts(root);
    if (t.layout.empty() && !layouts.empty() && !gt3r::host_is_directory(root + "/data")) t.layout = layouts.front();
    // A layout's models: models_<layout>.ini, else models.ini, else <track>.kn5.
    std::optional<std::string> ini;
    if (!t.layout.empty())
        if (const std::string f = as_spelled(root, "models_" + t.layout + ".ini"); !f.empty()) ini = read_text(root + "/" + f);
    if (!ini)
        if (const std::string f = as_spelled(root, "models.ini"); !f.empty()) ini = read_text(root + "/" + f);
    if (ini) t.models = read_models_ini(root, *ini, absent_too);
    if (t.models.empty()) {
        const std::string own = base_name(root) + ".kn5";
        if (absent_too || gt3r::host_path_exists(root + "/" + own)) t.models.push_back({own, {}, {}});
    }
    if (t.models.empty()) return std::nullopt;
    return t;
}

SunPath sun_path(std::string_view lighting_ini) {
    const AcIni ini = AcIni::parse(lighting_ini);
    return {ini.number("LIGHTING", "SUN_PITCH_ANGLE", 45.0f), ini.number("LIGHTING", "SUN_HEADING_ANGLE", 0.0f)};
}

SunPath track_sun_path(const TrackLayout& layout) { return sun_path(read_text(layout.data_dir() + "/lighting.ini").value_or("")); }

std::array<float, 3> SunPath::at(float sun_angle) const {
    // Overhead leaned by the pitch towards +Z, turned about +Z by the sun's angle (the day's path), then the whole
    // turned from +Z towards +X by the heading (docs/formats/assetto_corsa.md "Tracks").
    constexpr float kDeg = 3.14159265f / 180.0f;
    const float p = pitch * kDeg, h = heading * kDeg, a = sun_angle * kDeg;
    const float x = -std::sin(a) * std::cos(p), y = std::cos(a) * std::cos(p), z = std::sin(p);
    return {std::cos(h) * x + std::sin(h) * z, y, -std::sin(h) * x + std::cos(h) * z};
}

std::array<float, 3> SunPath::axis() const {
    // +Z before the heading's turn: (x, y) = (-sin a, cos a), +Y turned towards -X as a grows, is a turn about +Z.
    constexpr float kDeg = 3.14159265f / 180.0f;
    const float h = heading * kDeg;
    return {std::sin(h), 0, std::cos(h)};
}

std::array<float, 3> sun_direction(std::string_view lighting_ini, float sun_angle) {
    return sun_path(lighting_ini).at(std::clamp(sun_angle, -80.0f, 80.0f));
}

std::array<float, 3> track_sun(const TrackLayout& layout, float sun_angle) { return track_sun_path(layout).at(std::clamp(sun_angle, -80.0f, 80.0f)); }

std::vector<TrackPlace> track_places(const Kn5& model) {
    std::vector<TrackPlace> out;
    for (size_t i = 0; i < model.nodes.size(); ++i) {
        const Kn5::Node& n = model.nodes[i];
        if (n.name.size() < 3 || n.name.compare(0, 3, "AC_") != 0) continue;
        out.push_back({n.name, model.world(int(i))});
    }
    return out;
}

namespace {

// A model file walked from its start, what is not wanted passed over (the layout: kn5.cpp).
class ModelWalk {
public:
    explicit ModelWalk(const std::string& path) : f_(gt3r::File::open(path)) {
        if (!f_) throw FormatError("not there");
    }
    std::vector<TrackPlace> places() {
        char magic[6] = {};
        read(magic, 6);
        if (std::memcmp(magic, "sc6969", 6) != 0) throw FormatError("not a model");
        const u32 version = u32_();
        if (version < 5 || version > 6) throw FormatError("a version not read");
        if (version > 5) u32_();
        for (u32 n = u32_(); n > 0; --n) u32_(), str(), skip(u32_()); // pictures
        for (u32 n = u32_(); n > 0; --n) {                            // materials
            str(), str(), skip(6);
            for (u32 v = u32_(); v > 0; --v) str(), skip(40);
            for (u32 t = u32_(); t > 0; --t) str(), skip(4), str();
        }
        node({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, 0);
        return std::move(out_);
    }

private:
    using Matrix = std::array<float, 16>;
    void read(void* to, size_t n) {
        if (n > f_->size() - std::min(at_, f_->size())) throw FormatError("cut short");
        f_->read_at(at_, to, n);
        at_ += n;
    }
    void skip(u64 n) { at_ += n; } // (past the end: the next read says so)
    u32 u32_() {
        u8 b[4];
        read(b, 4);
        return u32(b[0]) | u32(b[1]) << 8 | u32(b[2]) << 16 | u32(b[3]) << 24;
    }
    std::string str() {
        const u32 n = u32_();
        if (n > 4096) throw FormatError("a name too long");
        std::string s(n, 0);
        read(s.data(), n);
        return s;
    }
    void node(const Matrix& parent, int depth) {
        if (depth > 256) throw FormatError("nodes nested too deep");
        const u32 kind = u32_();
        if (kind < 1 || kind > 3) throw FormatError("no such node");
        const std::string name = str();
        const u32 children = u32_();
        skip(1);
        Matrix world = parent;
        if (kind == Kn5::Node::Transform) {
            Matrix m;
            for (float& f : m) {
                const u32 v = u32_();
                std::memcpy(&f, &v, 4);
            }
            world = {}; // m x parent (row vectors)
            for (size_t i = 0; i < 4; ++i)
                for (size_t j = 0; j < 4; ++j)
                    for (size_t k = 0; k < 4; ++k) world[i * 4 + j] += m[i * 4 + k] * parent[k * 4 + j];
        } else {
            const bool mesh = kind == Kn5::Node::Mesh;
            skip(3);
            if (!mesh)
                for (u32 b = u32_(); b > 0; --b) str(), skip(64);
            skip(u64(u32_()) * (mesh ? 44 : 76)); // vertices
            skip(u64(u32_()) * 2);                // triangles
            skip(mesh ? 33 : 16);
        }
        if (name.compare(0, 3, "AC_") == 0) out_.push_back({name, world});
        for (u32 c = 0; c < children; ++c) node(world, depth + 1);
    }
    std::unique_ptr<gt3r::File> f_;
    u64 at_ = 0;
    std::vector<TrackPlace> out_;
};

} // namespace

std::vector<TrackPlace> read_track_places(const std::string& path) {
    try {
        return ModelWalk(path).places();
    } catch (const FormatError&) {
        return {};
    }
}

std::optional<AiLine> parse_ai_line(const gt3r::Bytes& bytes) {
    // u32 version, u32 points, u32, u32; then each point: f32 x, y, z, f32 distance, u32 number (20 bytes).
    auto u32_at = [&](size_t at) {
        return u32(bytes[at]) | u32(bytes[at + 1]) << 8 | u32(bytes[at + 2]) << 16 | u32(bytes[at + 3]) << 24;
    };
    auto f32_at = [&](size_t at) {
        const u32 v = u32_at(at);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    };
    if (bytes.size() < 16) return std::nullopt;
    const u32 count = u32_at(4);
    if (count < 2 || bytes.size() < 16 + size_t(count) * 20) return std::nullopt;
    AiLine line;
    line.points.resize(count);
    for (u32 i = 0; i < count; ++i) {
        const size_t at = 16 + size_t(i) * 20;
        AiLine::Point& p = line.points[i];
        p.position = {f32_at(at), f32_at(at + 4), f32_at(at + 8)};
        p.distance = f32_at(at + 12);
        if (!std::isfinite(p.distance) || (i > 0 && p.distance < line.points[i - 1].distance)) return std::nullopt;
    }
    // Then u32 the points again and each one's 18 f32: the 1st its speed, the 6th and 7th the widths.
    const size_t more = 16 + size_t(count) * 20;
    if (bytes.size() >= more + 4 + size_t(count) * 72 && u32_at(more) == count)
        for (u32 i = 0; i < count; ++i) {
            const size_t at = more + 4 + size_t(i) * 72;
            auto value = [&](size_t n) {
                const float v = f32_at(at + n * 4);
                return std::isfinite(v) ? std::max(v, 0.0f) : 0.0f;
            };
            AiLine::Point& p = line.points[i];
            p.speed = value(0), p.left = value(5), p.right = value(6);
        }
    return line;
}

std::optional<AiLine> read_ai_line(const TrackLayout& layout) {
    const auto bytes = gt3r::read_host_file(layout.ai_dir() + "/fast_lane.ai");
    return bytes ? parse_ai_line(*bytes) : std::nullopt;
}

std::array<float, 3> AiLine::at(float metres, std::array<float, 3>* forward) const {
    if (points.empty()) return {};
    const float total = length();
    float d = total > 0 ? std::fmod(metres, total) : 0.0f;
    if (d < 0) d += total;
    size_t i = 1;
    while (i + 1 < points.size() && points[i].distance < d) ++i;
    const Point &a = points[i - 1], &b = points[i];
    const float span = b.distance - a.distance, t = span > 0 ? std::clamp((d - a.distance) / span, 0.0f, 1.0f) : 0.0f;
    if (forward) {
        const float dx = b.position[0] - a.position[0], dz = b.position[2] - a.position[2], len = std::hypot(dx, dz);
        *forward = len > 0 ? std::array<float, 3>{dx / len, 0, dz / len} : std::array<float, 3>{0, 0, 1};
    }
    return {a.position[0] + (b.position[0] - a.position[0]) * t, a.position[1] + (b.position[1] - a.position[1]) * t,
            a.position[2] + (b.position[2] - a.position[2]) * t};
}

} // namespace openac::ac
