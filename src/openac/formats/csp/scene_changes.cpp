#include "openac/formats/csp/scene_changes.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace openac::csp {

namespace {

std::string canonical(std::string_view s) { // upper case, '-' as '_'
    std::string out(s);
    for (char& c : out) c = c == '-' ? '_' : char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::optional<bool> flag(const Section& s, std::string_view key) {
    const std::optional<std::string> v = s.get(key);
    if (!v || v->empty()) return std::nullopt;
    const std::string c = canonical(*v);
    if (c == "0" || c == "FALSE" || c == "NO") return false;
    return true; // 1, TERRAIN (CAST_SHADOWS: only with the sun low; taken as on)
}

std::vector<float> numbers(const std::vector<std::string>& parts, size_t from) {
    std::vector<float> out;
    for (size_t i = from; i < parts.size() && out.size() < 4; ++i) {
        char* end = nullptr;
        const float f = std::strtof(parts[i].c_str(), &end);
        if (end == parts[i].c_str()) break;
        out.push_back(f);
    }
    return out;
}

} // namespace

bool material_matches(std::string_view pattern, std::string_view material, std::string_view shader,
                      const std::vector<std::string>& textures) {
    const size_t colon = pattern.find(':');
    if (colon == std::string_view::npos) return name_matches(pattern, material);
    const std::string kind = canonical(pattern.substr(0, colon));
    const std::string_view value = pattern.substr(colon + 1);
    if (kind == "MATERIAL") return name_matches(value, material);
    if (kind == "SHADER") return name_matches(value, shader);
    if (kind == "TEXTURE") {
        for (const std::string& t : textures)
            if (name_matches(value, t)) return true;
        return false;
    }
    return false; // (other properties: not read)
}

std::vector<SceneChange> read_scene_changes(const Ini& ini, std::vector<std::string>& notes) {
    std::vector<SceneChange> out;
    std::map<std::string, int> unread; // a key or value not read: how many sections had it
    const auto keep_patterns = [&](std::vector<std::string> v) {
        // Queries in braces ('{ a & b }') and properties other than material:, shader:, texture: are not read.
        const size_t before = v.size();
        v.erase(std::remove_if(v.begin(), v.end(), [](const std::string& p) {
                    if (p.empty() || p.find('{') != std::string::npos) return true;
                    const size_t colon = p.find(':');
                    if (colon == std::string::npos) return false;
                    const std::string kind = canonical(std::string_view(p).substr(0, colon));
                    return kind != "MATERIAL" && kind != "SHADER" && kind != "TEXTURE";
                }),
                v.end());
        if (v.size() != before) ++unread["queries other than names, material:, shader:, texture:"];
        return v;
    };
    for (const char* prefix : {"SHADER_REPLACEMENT_", "MESH_ADJUSTMENT_"})
        for (const Section* s : ini.starting(prefix)) {
            if (s->number("ACTIVE").value_or(1) == 0) continue;
            SceneChange c;
            c.mesh_adjustment = prefix[0] == 'M';
            c.materials = keep_patterns(s->list("MATERIALS")), c.meshes = keep_patterns(s->list("MESHES"));
            if (c.materials.empty() && c.meshes.empty()) continue;
            if (c.mesh_adjustment) {
                const std::optional<bool> renderable = flag(*s, "IS_RENDERABLE"), active = flag(*s, "IS_ACTIVE");
                if (renderable || active) c.drawn = renderable.value_or(true) && active.value_or(true);
            } else {
                c.drawn = flag(*s, "IS_VISIBLE");
            }
            c.transparent = flag(*s, "IS_TRANSPARENT");
            c.casts_shadows = flag(*s, "CAST_SHADOWS");
            if (const std::optional<std::string> b = s->get("BLEND_MODE"); b && !b->empty()) {
                const std::string m = canonical(*b);
                if (m == "OPAQUE") c.blend = 0, c.alpha_tested = false;
                else if (m == "ALPHA_TEST") c.blend = 0, c.alpha_tested = true;
                else if (m == "ALPHA_BLEND") c.blend = 1, c.alpha_tested = false;
                else if (m == "ALPHA_TO_COVERAGE") c.blend = 2; // (not in CSP's wiki; the kn5's own mode of that name)
                else ++unread["BLEND_MODE " + m];
            }
            for (const auto& [key, value] : s->keys) {
                const bool prop = key.rfind("PROP_", 0) == 0;
                if (prop) {
                    const std::vector<std::string> parts = split_values(value);
                    if (parts.size() >= 2)
                        if (std::vector<float> v = numbers(parts, 1); !v.empty()) c.props.emplace_back(parts[0], std::move(v));
                } else if (key.rfind("KEY_", 0) == 0) {
                    const std::optional<std::string> v = s->get("VALUE_" + key.substr(4));
                    if (v)
                        if (std::vector<float> n = numbers(split_values(*v), 0); !n.empty()) c.props.emplace_back(value, std::move(n));
                } else if (key == "SHADER") {
                    if (!value.empty()) c.shader = value;
                } else if (key.rfind("RESOURCE_", 0) == 0) {
                    // RESOURCE_n names a slot; RESOURCE_FILE_n its picture. Other kinds (colours, ...): not read.
                    const std::string n = key.substr(9);
                    if (!n.empty() && std::all_of(n.begin(), n.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) {
                        if (const std::optional<std::string> f = s->get("RESOURCE_FILE_" + n); f && !f->empty() && !value.empty())
                            c.files.emplace_back(value, *f);
                        else ++unread["RESOURCE_n without a RESOURCE_FILE_n"];
                    } else if (key.rfind("RESOURCE_FILE_", 0) != 0) {
                        ++unread[key.substr(0, key.find_last_of('_')) + "_n"];
                    }
                } else if (key == "CULL_MODE" || key == "DEPTH_MODE" || key.rfind("SHADER_OVERRIDE", 0) == 0) {
                    ++unread[key];
                }
            }
            out.push_back(std::move(c));
        }
    for (const auto& [what, count] : unread)
        notes.push_back("shader replacements: " + what + " not read (" + std::to_string(count) + " sections)");
    return out;
}

} // namespace openac::csp
