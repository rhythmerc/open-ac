#include "openac/formats/csp/track_lights.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace openac::csp {

namespace {

std::optional<V3> vec(const Section& s, const std::string& key) {
    const std::vector<std::string> v = s.list(key);
    if (v.size() < 3) return std::nullopt;
    V3 out{};
    for (size_t i = 0; i < 3; ++i) {
        char* end = nullptr;
        out[i] = std::strtof(v[i].c_str(), &end);
        if (end == v[i].c_str()) return std::nullopt;
    }
    return out;
}

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// "LIGHT_..." or "LIGHT_<n>": a single light; "LIGHT_SERIES_...": a series; others (LIGHT_POLLUTION, a car's
// LIGHT_EXTRA_n, ...) not lights of this kind.
int kind_of(const std::string& name) {
    if (name.rfind("LIGHT_SERIES_", 0) == 0) return 2;
    if (name.rfind("LIGHT_", 0) != 0) return 0;
    const std::string rest = name.substr(6);
    if (rest == "...") return 1;
    if (!rest.empty() && rest.find_first_not_of("0123456789") == std::string::npos) return 1;
    return 0;
}

} // namespace

std::vector<LightSpec> read_track_lights(const Ini& ini, std::vector<std::string>& notes) {
    std::vector<LightSpec> out;
    std::map<std::string, int> unread;
    static const char* const kRead[] = {"ACTIVE", "DESCRIPTION", "POSITION", "DIRECTION", "LINE_FROM", "LINE_TO", "COLOR_FROM", "COLOR_TO",
                                        "MESH", "MESHES", "MATERIALS", "CLUSTER_THRESHOLD", "OFFSET", "DIRECTION_OFFSET", "COLOR", "SPOT",
                                        "SPOT_SHARPNESS", "RANGE", "RANGE_GRADIENT_OFFSET", "SPECULAR_MULT", "DIFFUSE_CONCENTRATION",
                                        "FADE_AT", "FADE_SMOOTH", "CONDITION"};
    for (const Section& s : ini.sections) {
        const int kind = kind_of(s.name);
        if (!kind || s.number("ACTIVE").value_or(1) == 0) continue;
        LightSpec l;
        l.series = kind == 2;
        l.name = s.get("DESCRIPTION").value_or(s.name);
        for (const auto& [k, v] : s.keys) {
            bool known = false;
            for (const char* r : kRead) known = known || k == r || (k.rfind(std::string(r) + "_", 0) == 0 && (k.substr(std::string(r).size() + 1).find_first_not_of("0123456789") == std::string::npos));
            if (!known) ++unread[k];
        }
        // Where.
        if (const auto p = vec(s, "POSITION")) l.positions.push_back(*p), l.directions.push_back(vec(s, "DIRECTION"));
        for (int i = 0; i < 100000; ++i) {
            const auto p = vec(s, "POSITION_" + std::to_string(i));
            if (!p) break;
            l.positions.push_back(*p), l.directions.push_back(vec(s, "DIRECTION_" + std::to_string(i)));
        }
        l.line_from = vec(s, "LINE_FROM"), l.line_to = vec(s, "LINE_TO");
        if (l.line_from && !l.line_to) l.line_from.reset();
        for (const std::string& m : l.series ? s.list("MESHES") : s.list("MESH")) {
            // "material:name" among the meshes: a material.
            if (upper(m.substr(0, 9)) == "MATERIAL:") l.materials.push_back(m.substr(9));
            else if (m.find('{') == std::string::npos) l.meshes.push_back(m);
        }
        for (const std::string& m : s.list("MATERIALS"))
            if (m.find('{') == std::string::npos) l.materials.push_back(m);
        l.cluster = std::max(s.number("CLUSTER_THRESHOLD").value_or(10), 1.0f);
        if (const auto o = vec(s, "OFFSET")) l.offset = *o;
        // Which way.
        if (const auto d = s.get("DIRECTION"); d && upper(*d) == "NORMAL") l.direction_normal = true;
        else if (const auto v = vec(s, "DIRECTION")) l.direction = *v;
        if (const auto o = vec(s, "DIRECTION_OFFSET")) l.direction_offset = *o;
        // How.
        const bool line = l.line_from.has_value();
        if (const auto c = s.get("COLOR")) {
            if (const auto rgb = parse_color(*c)) l.color = *rgb;
        } else if (line) {
            // A line's two colours: their middle (❓ not drawn as a gradient).
            const auto a = parse_color(s.get("COLOR_FROM").value_or("")), b = parse_color(s.get("COLOR_TO").value_or(""));
            if (a && b) l.color = {((*a)[0] + (*b)[0]) / 2, ((*a)[1] + (*b)[1]) / 2, ((*a)[2] + (*b)[2]) / 2};
            else if (a || b) l.color = a ? *a : *b;
        }
        l.spot = s.number("SPOT").value_or(line ? 0.0f : 120.0f);
        l.sharpness = s.number("SPOT_SHARPNESS").value_or(0.3f);
        l.range = s.number("RANGE").value_or(40);
        l.gradient = s.number("RANGE_GRADIENT_OFFSET").value_or(0.2f);
        l.specular = s.number("SPECULAR_MULT").value_or(0);
        l.concentration = s.number("DIFFUSE_CONCENTRATION").value_or(0.88f);
        l.fade_at = s.number("FADE_AT").value_or(400);
        l.fade_smooth = s.number("FADE_SMOOTH").value_or(50);
        l.condition = s.get("CONDITION").value_or("");
        if (l.positions.empty() && !line && l.meshes.empty() && l.materials.empty()) {
            notes.push_back("light " + l.name + ": no place");
            continue;
        }
        out.push_back(std::move(l));
    }
    if (!unread.empty()) {
        std::string keys;
        for (const auto& [k, n] : unread) keys += (keys.empty() ? "" : ", ") + k;
        notes.push_back("lights: keys not read: " + keys);
    }
    return out;
}

} // namespace openac::csp
