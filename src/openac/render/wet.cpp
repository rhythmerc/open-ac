#include "openac/render/wet.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace openac::render {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool has_any(const std::string& s, std::initializer_list<const char*> words) {
    for (const char* w : words)
        if (s.find(w) != std::string::npos) return true;
    return false;
}

} // namespace

MeshSurface::Wet wet_kind_named(std::string_view shader, std::string_view material, std::string_view mesh) {
    if (shader == "ksGrass" || shader == "ksTree") return MeshSurface::Wet::Rough;
    const std::string names = lower(material) + " " + lower(mesh);
    if (has_any(names, {"grass", "gras_", "sand", "gravel", "dirt", "terrain", "soil", "mud", "bush", "tree", "leaf", "leaves", "hedge"}))
        return MeshSurface::Wet::Rough;
    if (shader == "ksMultilayer_fresnel_nm") return MeshSurface::Wet::Road;
    if (has_any(names, {"road", "asphalt", "tarmac", "kerb", "curb", "pitlane", "pit_lane", "pit lane"})) return MeshSurface::Wet::Road;
    return MeshSurface::Wet::Plain;
}

void wet_material(WetMaterial& m, MeshSurface::Wet kind, float wetness, float water) {
    const float w = std::clamp(wetness, 0.0f, 1.0f), standing = std::clamp(water, 0.0f, 1.0f);
    if (w <= 0 && standing <= 0) return;
    switch (kind) {
    case MeshSurface::Wet::Plain: {
        // Walls, buildings, signs: darker by CSP's default 35% as they soak, a little glossier.
        const float d = 1 - 0.35f * w;
        m.ambient *= d, m.diffuse *= d;
        m.exponent *= 1 + w;
        break;
    }
    case MeshSurface::Wet::Rough: {
        // Grass, sand, gravel: darker by half (between CSP's 35% and its soaking materials' 70%), no shine.
        const float d = 1 - 0.5f * w;
        m.ambient *= d, m.diffuse *= d;
        break;
    }
    case MeshSurface::Wet::Road: {
        // Asphalt: darker as it soaks (35%), more where water stands; its gloss towards water's as the film covers its
        // grain, sharper still on standing water; and the water's mirror: a share of what is around (the reflection
        // map, or the sky) rising to the glancing view, water's 2% square on.
        const float d = (1 - 0.35f * w) * (1 - 0.15f * standing);
        m.ambient *= d, m.diffuse *= d;
        m.exponent = m.exponent + (std::max(m.exponent, 60.0f) - m.exponent) * w + 120 * standing;
        if (m.glare_max > 0) { // (AC's tarmac: its specular is its glare's)
            m.glare_c += 0.1f * w;
            m.glare_max += (std::max(m.glare_max, 0.5f) - m.glare_max) * w;
        } else {
            m.specular += (std::max(m.specular, 0.4f) - m.specular) * w;
        }
        const float share = std::min(0.6f, 0.25f * w + 0.35f * standing);
        if (share > m.fresnel_max) {
            if (m.fresnel_max <= 0) m.fresnel_c = 0.02f, m.fresnel_exp = 5, m.fresnel_alpha = false;
            m.fresnel_max = share;
        }
        break;
    }
    }
}

} // namespace openac::render
