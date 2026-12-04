#include "openac/formats/ac/track.h"

#include "openac/formats/ac/ac_text.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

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

// [MODEL_n] FILE, POSITION, ROTATION of a models.ini.
std::vector<TrackLayout::Model> read_models_ini(const std::string& root, const std::string& text) {
    const AcIni ini = AcIni::parse(text);
    std::vector<TrackLayout::Model> out;
    for (const std::string& section : ini.sections_starting("MODEL_")) {
        const auto file = ini.get(section, "FILE");
        if (!file || file->empty() || !gt3r::host_path_exists(root + "/" + *file)) continue;
        TrackLayout::Model m;
        m.file = *file;
        if (const auto p = ini.vec3(section, "POSITION")) m.position = *p;
        if (const auto r = ini.vec3(section, "ROTATION")) m.rotation = *r;
        out.push_back(m);
    }
    return out;
}

} // namespace

std::string TrackLayout::data_dir() const { return layout.empty() ? root + "/data" : root + "/" + layout + "/data"; }
std::string TrackLayout::ai_dir() const { return layout.empty() ? root + "/ai" : root + "/" + layout + "/ai"; }

std::vector<std::string> track_layouts(const std::string& root) {
    std::vector<std::string> out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(root))
        if (e.dir && e.name != "data" && e.name != "ui" && e.name != "ai" && e.name != "skins" && e.name != "extension" &&
            gt3r::host_is_directory(root + "/" + e.name + "/data"))
            out.push_back(e.name);
    std::sort(out.begin(), out.end());
    return out;
}

std::optional<TrackLayout> track_layout(const std::string& root, const std::string& layout) {
    TrackLayout t;
    t.root = root;
    t.layout = layout;
    const std::vector<std::string> layouts = track_layouts(root);
    if (t.layout.empty() && !layouts.empty() && !gt3r::host_is_directory(root + "/data")) t.layout = layouts.front();
    // A layout's models: models_<layout>.ini, else models.ini, else <track>.kn5.
    std::optional<std::string> ini;
    if (!t.layout.empty()) ini = read_text(root + "/models_" + t.layout + ".ini");
    if (!ini) ini = read_text(root + "/models.ini");
    if (ini) t.models = read_models_ini(root, *ini);
    if (t.models.empty()) {
        const std::string own = base_name(root) + ".kn5";
        if (gt3r::host_path_exists(root + "/" + own)) t.models.push_back({own, {}, {}});
    }
    if (t.models.empty()) return std::nullopt;
    return t;
}

std::optional<std::array<float, 3>> sun_direction(std::string_view lighting_ini, float sun_angle) {
    const AcIni ini = AcIni::parse(lighting_ini);
    const auto pitch = ini.number("LIGHTING", "SUN_PITCH_ANGLE"), heading = ini.number("LIGHTING", "SUN_HEADING_ANGLE");
    if (!pitch || !heading) return std::nullopt;
    // Overhead leaned by the pitch towards +Z, turned about +Z by the sun's angle (the day's path), then the whole
    // turned from +Z towards +X by the heading (docs/formats/assetto_corsa.md "Tracks").
    constexpr float kDeg = 3.14159265f / 180.0f;
    const float p = *pitch * kDeg, h = *heading * kDeg, a = std::clamp(sun_angle, -80.0f, 80.0f) * kDeg;
    const float x = -std::sin(a) * std::cos(p), y = std::cos(a) * std::cos(p), z = std::sin(p);
    return std::array<float, 3>{std::cos(h) * x + std::sin(h) * z, y, -std::sin(h) * x + std::cos(h) * z};
}

std::optional<std::array<float, 3>> track_sun(const TrackLayout& layout, float sun_angle) {
    const auto text = read_text(layout.data_dir() + "/lighting.ini");
    return text ? sun_direction(*text, sun_angle) : std::nullopt;
}

std::vector<TrackPlace> track_places(const Kn5& model) {
    std::vector<TrackPlace> out;
    for (size_t i = 0; i < model.nodes.size(); ++i) {
        const Kn5::Node& n = model.nodes[i];
        if (n.name.size() < 3 || n.name.compare(0, 3, "AC_") != 0) continue;
        out.push_back({n.name, model.world(int(i))});
    }
    return out;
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
