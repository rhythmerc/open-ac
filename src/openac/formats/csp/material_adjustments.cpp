#include "openac/formats/csp/material_adjustments.h"

#include <algorithm>
#include <cctype>

namespace openac::csp {

namespace {

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

bool any_matches(const std::vector<std::string>& patterns, std::string_view name) {
    for (const std::string& p : patterns)
        if (!p.empty() && name_matches(p, name)) return true;
    return false;
}

} // namespace

std::vector<MaterialAdjustment> read_material_adjustments(const Ini& ini, std::vector<std::string>& notes) {
    std::vector<MaterialAdjustment> out;
    int skipped_keys = 0, filters = 0;
    for (const Section* s : ini.starting("MATERIAL_ADJUSTMENT_")) {
        if (s->number("ACTIVE").value_or(1) == 0) continue;
        MaterialAdjustment a;
        a.materials = s->list("MATERIALS"), a.meshes = s->list("MESHES");
        // CSP's filter expressions ('{ ... }') are not read.
        auto drop_filters = [&](std::vector<std::string>& v) {
            const size_t before = v.size();
            v.erase(std::remove_if(v.begin(), v.end(), [](const std::string& p) { return p.find('{') != std::string::npos; }), v.end());
            filters += int(before - v.size());
        };
        drop_filters(a.materials), drop_filters(a.meshes);
        a.condition = s->get("CONDITION").value_or("");
        bool emissive = false;
        for (int k = 0; k < 16; ++k) {
            const auto key = s->get("KEY_" + std::to_string(k));
            if (!key) continue;
            if (upper(*key) != "KSEMISSIVE") {
                ++skipped_keys;
                continue;
            }
            const auto on = s->get("VALUE_" + std::to_string(k)), off = s->get("VALUE_" + std::to_string(k) + "_OFF");
            if (on) {
                if (const auto c = parse_color(*on)) a.on = *c, emissive = true;
            }
            if (off) {
                if (const auto c = parse_color(*off)) a.off = *c, emissive = true;
            }
        }
        if (emissive && (!a.materials.empty() || !a.meshes.empty())) out.push_back(std::move(a));
    }
    if (skipped_keys) notes.push_back("material adjustments: " + std::to_string(skipped_keys) + " keys other than ksEmissive not read");
    if (filters) notes.push_back("material adjustments: " + std::to_string(filters) + " filter expressions not read");
    return out;
}

int adjustment_for(const std::vector<MaterialAdjustment>& list, std::string_view material, std::string_view mesh) {
    for (size_t i = 0; i < list.size(); ++i)
        if (any_matches(list[i].materials, material) || any_matches(list[i].meshes, mesh)) return int(i);
    return -1;
}

} // namespace openac::csp
