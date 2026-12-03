#include "openac/formats/ac/track.h"

#include "openac/formats/ac/ac_text.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>
#include <cmath>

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

std::optional<std::array<float, 3>> sun_direction(std::string_view lighting_ini) {
    const AcIni ini = AcIni::parse(lighting_ini);
    const auto pitch = ini.number("LIGHTING", "SUN_PITCH_ANGLE"), heading = ini.number("LIGHTING", "SUN_HEADING_ANGLE");
    if (!pitch || !heading || *pitch <= 0) return std::nullopt;
    // The heading turns from +Z towards +X (our reading: docs/formats/assetto_corsa.md "Tracks").
    constexpr float kDeg = 3.14159265f / 180.0f;
    const float p = *pitch * kDeg, h = *heading * kDeg;
    return std::array<float, 3>{std::cos(p) * std::sin(h), std::sin(p), std::cos(p) * std::cos(h)};
}

std::optional<std::array<float, 3>> track_sun(const TrackLayout& layout) {
    const auto text = read_text(layout.data_dir() + "/lighting.ini");
    return text ? sun_direction(*text) : std::nullopt;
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

} // namespace openac::ac
