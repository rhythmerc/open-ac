#include "openac/render/wet.h"

#include "openac/sim/track_collision.h"

#include <algorithm>
#include <cmath>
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
    auto rough = [](const std::string& s) {
        return has_any(s, {"grass", "gras_", "sand", "gravel", "dirt", "terrain", "soil", "mud", "bush", "tree", "leaf", "leaves", "hedge"});
    };
    auto road = [](const std::string& s) { return has_any(s, {"road", "asphalt", "tarmac", "kerb", "curb", "pitlane", "pit_lane", "pit lane"}); };
    const std::string mat = lower(material), node = lower(mesh);
    if (rough(mat)) return MeshSurface::Wet::Rough;
    if (road(mat)) return MeshSurface::Wet::Road;
    if (rough(node)) return MeshSurface::Wet::Rough;
    if (road(node)) return MeshSurface::Wet::Road;
    if (shader == "ksMultilayer_fresnel_nm") return MeshSurface::Wet::Layered;
    return MeshSurface::Wet::Plain;
}

bool paved(const sim::Surface& s) { return !s.wall && s.friction >= 0.85f && s.damping <= 0.02f; }

MeshSurface::Wet wet_kind_on_ground(const gt3r::scene::Mesh& mesh, const float offset[3], const sim::Ground& ground,
                                    MeshSurface::Wet named) {
    // (A layered mesh the ground can't tell is terrain: a track's mountains are off its ground and drawn with the same
    // shader as its tarmac.)
    const MeshSurface::Wet unsure = named == MeshSurface::Wet::Layered ? MeshSurface::Wet::Rough : named;
    const size_t triangles = mesh.indices.size() / 3;
    if (triangles == 0) return unsure;
    const auto& m = mesh.transform; // column-major
    auto world = [&](const float* p) {
        return sim::V3{m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12] + offset[0], m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13] + offset[1],
                       m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14] + offset[2]};
    };
    const size_t step = std::max<size_t>(1, triangles / 24);
    int tried = 0, on = 0, on_paved = 0, up = 0;
    for (size_t t = 0; t < triangles; t += step) {
        const gt3r::scene::Vertex* v[3];
        bool inside = true;
        for (int k = 0; k < 3; ++k) {
            const size_t i = mesh.indices[t * 3 + size_t(k)];
            if (i >= mesh.vertices.size()) inside = false;
            else v[k] = &mesh.vertices[i];
        }
        if (!inside) continue;
        ++tried;
        float n[3] = {}, p[3] = {};
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 3; ++c) n[c] += v[k]->normal[c], p[c] += v[k]->pos[c] / 3;
        const float ny = m[1] * n[0] + m[5] * n[1] + m[9] * n[2];
        const float len = std::sqrt((m[0] * n[0] + m[4] * n[1] + m[8] * n[2]) * (m[0] * n[0] + m[4] * n[1] + m[8] * n[2]) + ny * ny +
                                    (m[2] * n[0] + m[6] * n[1] + m[10] * n[2]) * (m[2] * n[0] + m[6] * n[1] + m[10] * n[2]));
        up += len > 0 && ny > 0.7f * len;
        const auto hit = ground.cast(world(p) + sim::V3{0, 0.15, 0}, {0, -1, 0}, 0.3);
        if (hit && hit->surface >= 0 && hit->normal.y > 0.5)
            if (const sim::Surface& under = ground.surface(hit->surface); !under.wall) ++on, on_paved += paved(under);
    }
    if (tried == 0) return unsure;
    if (on * 5 >= tried * 3) return on_paved * 2 >= on && up * 2 >= tried ? MeshSurface::Wet::Road : MeshSurface::Wet::Rough;
    if (named == MeshSurface::Wet::Road && up * 2 < tried) return MeshSurface::Wet::Plain;
    return unsure;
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
    case MeshSurface::Wet::Rough:
    case MeshSurface::Wet::Layered: {
        // Grass, sand, gravel: darker by half (between CSP's 35% and its soaking materials' 70%), no shine.
        const float d = 1 - 0.5f * w;
        m.ambient *= d, m.diffuse *= d;
        break;
    }
    case MeshSurface::Wet::Road: {
        // Asphalt: darker as it soaks (35%), more where water stands; its gloss towards water's as the film covers its
        // grain, sharper still on standing water; and the water's mirror: a share of what is around (the reflection
        // map, or the sky) rising to the glancing view, water's 2% square on, over the material's own (a film on top
        // of it, so not weighed by how much the material itself mirrors where).
        const float d = (1 - 0.35f * w) * (1 - 0.15f * standing);
        m.ambient *= d, m.diffuse *= d;
        m.exponent = m.exponent + (std::max(m.exponent, 60.0f) - m.exponent) * w + 120 * standing;
        if (m.glare_max > 0) { // (AC's tarmac: its specular is its glare's)
            m.glare_c += 0.1f * w;
            m.glare_max += (std::max(m.glare_max, 0.5f) - m.glare_max) * w;
        } else { // (the film's highlight at 0.4 at least, however little the material's maps leave of its own)
            m.specular += (std::max(m.specular, 0.4f) - m.specular) * w;
            m.water_specular = 0.4f * w;
        }
        m.water = std::min(0.6f, 0.25f * w + 0.35f * standing);
        break;
    }
    }
}

void wet_car_material(WetMaterial& m, float wetness) {
    const float w = std::clamp(wetness, 0.0f, 1.0f);
    if (w <= 0) return;
    // How much it mirrors of its own: none to a little (tyres, plastics, leather: a fresnel at most 0.05) to paint's,
    // glass's and chrome's (0.3 and up).
    const float mirrors = std::clamp((m.fresnel_max - 0.05f) / 0.25f, 0.0f, 1.0f);
    if (m.fresnel_max > 0) {
        const float more = 1 + w * (1 + mirrors);
        m.fresnel_c = std::min(m.fresnel_c * more, 1.0f);
        m.fresnel_max = std::min(std::max(m.fresnel_max * more, m.fresnel_c), 1.0f);
        m.fresnel_exp /= 1 + w * mirrors;
    }
    m.exponent = std::max(m.exponent * (1 + w * mirrors), m.exponent + (std::max(m.exponent, 40.0f) - m.exponent) * w);
    m.specular = std::max(m.specular * (1 + 0.5f * w), m.specular + (std::max(m.specular, 0.25f) - m.specular) * w);
    m.water_specular = 0.25f * w;
    m.water = 0.5f * w;
    m.darker = w * (0.3f - 0.15f * mirrors);
}

PuddleShading puddle_shading(const WetMaterial& dry, float wetness, float water) {
    PuddleShading p;
    const float w = std::clamp(wetness, 0.0f, 1.0f), standing = std::clamp(water, 0.0f, 1.0f);
    if (w <= 0 && standing <= 0) return p;
    // Water stands where the road and the pavement's hollows hold more than 7 mm with none standing, to -1 mm with all
    // of it: the hollows (puddles.frag, a standard deviation of 3 mm with the wide unevenness) then hold water over
    // about 3% of a level road at a tenth, 10% at 0.3, 30% at 0.6 and 60% at all of it, the deepest first.
    if (standing > 0) p.stands = 7 - 8 * standing;
    // Between the puddles the film is thinner than where it stands: a quarter of the standing water's gloss and mirror
    // (a film over the texture's peaks in the heaviest rain, within the texture in most).
    p.film_water = 0.25f * standing;
    // The film is whole over the road's drained parts too once it is wet through; drying, they go damp first: below
    // 2 mm under the road around them half dry, below 8 mm over it at a fifth.
    p.whole = 14 - 32 * w - (w > 0.8f ? 150 * (w - 0.8f) : 0.0f);
    WetMaterial wet = dry, damp = dry, pool = dry;
    wet_material(wet, MeshSurface::Wet::Road, w, p.film_water);
    wet_material(damp, MeshSurface::Wet::Road, 0.3f * w, 0);
    wet_material(pool, MeshSurface::Wet::Road, 1, 1);
    p.damp_gloss = wet.water > 0 ? std::clamp(damp.water / wet.water, 0.0f, 1.0f) : 1.0f;
    p.damp_color = wet.diffuse > 0 ? damp.diffuse / wet.diffuse : 1.0f;
    // Under standing water darker still than wet through: light into the water is held by it as into a soaked surface
    // (wet sand reflects half what dry does, Ångström's measurements as Lekner and Dorf give them).
    p.pool_color = wet.diffuse > 0 ? 0.8f * pool.diffuse / wet.diffuse : 1.0f;
    return p;
}

} // namespace openac::render
