#include "openac/formats/ac/kn5_model.h"

#include "openac/formats/ac/picture.h"
#include "openac/render/wet.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <unordered_map>

namespace openac::ac {

namespace scene = gt3r::scene;

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// a x b (row vectors: a first).
std::array<float, 16> mul_rows(const std::array<float, 16>& a, const std::array<float, 16>& b) {
    std::array<float, 16> r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k) r[size_t(i * 4 + j)] += a[size_t(i * 4 + k)] * b[size_t(k * 4 + j)];
    return r;
}

// p x m (row vectors), w = 1 for a point, 0 for a direction.
std::array<float, 3> apply(const std::array<float, 16>& m, const float p[3], float w) {
    std::array<float, 3> r{};
    for (int c = 0; c < 3; ++c) r[size_t(c)] = p[0] * m[size_t(c)] + p[1] * m[size_t(4 + c)] + p[2] * m[size_t(8 + c)] + w * m[size_t(12 + c)];
    return r;
}

// The node's shadow flag and its material's detail pictures (docs/formats/assetto_corsa.md "Materials"):
//  ksMultilayer, ksMultilayer_fresnel_nm: txMask's four channels weigh txDetailR, G, B and A, tiled multR .. multA
//      times a metre over the ground (the model's x and z); the base times their sum, times magicMult.
//  ksMultilayer_objsp: the same, each detail tiled over the mesh's UVs: multR .. multA are pairs (along u, along v).
//  ksPerPixelMultiMap*: txMaps (red the sun's specular, green its exponent, blue the reflection, times the
//      material's own); with useDetail 1, the base times txDetail, tiled detailUVMultiplier times.
//  Any other with fresnelC or fresnelMaxLevel above 0: a reflection from fresnelC, rising with fresnelEXP to at most
//      fresnelMaxLevel (or fresnelC, if more). ksMultilayer_fresnel_nm's ground reflects nothing in AC's picture:
//      its numbers (and tarmacSpecularMultiplier) weigh the sun's specular by the view, in place of ksSpecular.
//      The *SimpleRefl (ksPerPixelMultiMapSimpleRefl, ksPerPixelSimpleRefl) reflect the sky alone.
//  Custom Shaders Patch's *_emissive (ksPerPixelMultiMap_emissive, _AT_emissive, _NMDetail_emissive): the emission
//      times txEmissive's colour too, and not times the base picture with emSkipDiffuseMap 1; with emChannelsMode 1,
//      times txEmissive's red (its green, blue and alpha weigh ksEmissive1 .. 3, not drawn).
//  ksTree: lit by the sun in the shade too.
//  ksGrass: txVariation over the ground, its pair `scale` times a metre along x and z: the base times 1 + gain (it - 0.5).
} // namespace

bool thin_listed(std::string_view mesh) {
    // A track's meshes known to hold stays in front of what the lamps light (docs/LIGHTING.md "Thin parts"): a list,
    // not a rule over every mesh (one that told these stays from posts, lamps' arms, rails and walls everywhere was a
    // stack of limits fitted to them). Their names only.
    static constexpr std::string_view kListed[] = {
        "bayshore_chunk2_geo_daikoku_baybridge01_", // Shutoko Revival Project: Daikoku's bridge (Tsurumi Tsubasa), its stays
    };
    for (const std::string_view l : kListed)
        if (mesh == l) return true;
    return false;
}

u32 thin_parts_last(scene::Mesh& mesh) {
    // Its parts: triangles joined by a corner's place (to the millimetre; a seam's vertices are one place).
    const size_t nv = mesh.vertices.size(), nt = mesh.indices.size() / 3;
    if (nt == 0) return 0;
    std::vector<u32> up(nv);
    for (size_t v = 0; v < nv; ++v) up[v] = u32(v);
    const auto root = [&](u32 v) {
        while (up[v] != v) v = up[v] = up[up[v]];
        return v;
    };
    const auto join = [&](u32 a, u32 b) {
        a = root(a), b = root(b);
        if (a != b) up[std::max(a, b)] = std::min(a, b);
    };
    {
        std::unordered_map<std::uint64_t, u32> at;
        at.reserve(nv);
        for (size_t v = 0; v < nv; ++v) {
            const float* q = mesh.vertices[v].pos;
            const auto mm = [](float x) { return std::uint64_t(std::uint32_t(std::int32_t(std::lround(double(x) * 1000.0)))) & 0x1fffffu; };
            const auto [it, fresh] = at.try_emplace(mm(q[0]) | mm(q[1]) << 21 | mm(q[2]) << 42, u32(v));
            if (!fresh) join(u32(v), it->second);
        }
    }
    for (size_t t = 0; t < nt; ++t) {
        const u32* x = &mesh.indices[t * 3];
        if (x[0] >= nv || x[1] >= nv || x[2] >= nv) continue;
        join(x[0], x[1]), join(x[0], x[2]);
    }
    // Each part's spread: its vertices' covariance. Thin where it is much longer than it is wide (its second axis's
    // spread under kWide, its first at least kLonger times that) and leaning (its length between kLeaning and kUpright
    // of the way up, about 10 to 70 degrees: a bridge's stay; not a barrier, a rail or a kerb along the road, nor a post,
    // which the lights at low resolution must find where they are: a street lamp's post, beside its own bright lamp).
    // Long too (its spread along at least kLong, about 17 m: not a street lamp's arm, beside its own lamp). Daikoku's stays
    // (SRP): 0.51 m across (0.14 deep: flat), 20 to 70 along, half up.
    constexpr double kWide = 0.75, kLonger = 8, kLeaning = 0.17, kUpright = 0.94, kLong = 5;
    struct Part {
        double n = 0, s[3] = {}, ss[6] = {};
    };
    std::unordered_map<u32, Part> parts;
    for (size_t v = 0; v < nv; ++v) {
        Part& p = parts[root(u32(v))];
        const double x = mesh.vertices[v].pos[0], y = mesh.vertices[v].pos[1], z = mesh.vertices[v].pos[2];
        p.n += 1, p.s[0] += x, p.s[1] += y, p.s[2] += z;
        p.ss[0] += x * x, p.ss[1] += y * y, p.ss[2] += z * z, p.ss[3] += x * y, p.ss[4] += x * z, p.ss[5] += y * z;
    }
    std::unordered_map<u32, bool> thin;
    for (auto& [r, p] : parts) {
        const double m[3] = {p.s[0] / p.n, p.s[1] / p.n, p.s[2] / p.n};
        double c[3][3];
        c[0][0] = p.ss[0] / p.n - m[0] * m[0], c[1][1] = p.ss[1] / p.n - m[1] * m[1], c[2][2] = p.ss[2] / p.n - m[2] * m[2];
        c[0][1] = c[1][0] = p.ss[3] / p.n - m[0] * m[1], c[0][2] = c[2][0] = p.ss[4] / p.n - m[0] * m[2], c[1][2] = c[2][1] = p.ss[5] / p.n - m[1] * m[2];
        // Its two largest spreads: the first by power iteration, the second likewise with the first taken out.
        const auto largest = [](const double (&a)[3][3], double (&u)[3]) {
            u[0] = 0.577, u[1] = 0.578, u[2] = 0.579;
            double l = 0;
            for (int it = 0; it < 32; ++it) {
                double w[3];
                for (int i = 0; i < 3; ++i) w[i] = a[i][0] * u[0] + a[i][1] * u[1] + a[i][2] * u[2];
                l = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
                if (!(l > 1e-12)) return 0.0;
                for (int i = 0; i < 3; ++i) u[i] = w[i] / l;
            }
            return l;
        };
        double u[3], u2[3];
        const double l1 = largest(c, u);
        double c2[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) c2[i][j] = c[i][j] - l1 * u[i] * u[j];
        const double l2 = largest(c2, u2);
        thin[r] = p.n >= 3 && std::sqrt(l2) < kWide && std::sqrt(l1) >= std::max(kLonger * std::sqrt(l2), kLong) && std::fabs(u[1]) >= kLeaning && std::fabs(u[1]) <= kUpright;
    }
    std::vector<u32> wide, slim;
    wide.reserve(mesh.indices.size());
    for (size_t t = 0; t < nt; ++t) {
        const u32* x = &mesh.indices[t * 3];
        auto& to = x[0] < nv && thin[root(x[0])] ? slim : wide;
        to.insert(to.end(), x, x + 3);
    }
    if (slim.empty()) return 0;
    wide.insert(wide.end(), slim.begin(), slim.end());
    wide.insert(wide.end(), mesh.indices.begin() + std::ptrdiff_t(nt * 3), mesh.indices.end());
    mesh.indices = std::move(wide);
    return u32(slim.size());
}

namespace {

// What mirrors light in a car's material, by the numbers alone (docs/LIGHTING.md "Car paint": how well it holds over the
// game's own cars). The windscreen seen from inside (ksWindscreen) mirrors the cabin, which the reflection does not show.
render::MeshSurface::Coat coat_of(const Kn5::Material& mt, float fresnel_c, float fresnel_max) {
    using Coat = render::MeshSurface::Coat;
    if (mt.shader == "ksWindscreen") return Coat::None;
    if (mt.blend == 1) return fresnel_max >= 0.2f && mt.value("ksSpecularEXP", 0.0f) >= 100 ? Coat::Glass : Coat::None;
    if (mt.value("isAdditive", 0.0f) == 2.0f && fresnel_max > 0) return Coat::Lacquer;
    if (mt.shader.rfind("ksPerPixelMultiMap_damage", 0) == 0 && fresnel_max >= 0.15f) return Coat::Lacquer;
    return fresnel_c >= 0.15f ? Coat::Metal : Coat::None;
}

template <class TextureFor>
render::MeshSurface mesh_surface(const Kn5::Material& mt, const Kn5::Node& n, TextureFor&& texture_for) {
    render::MeshSurface s;
    s.casts_shadows = n.casts_shadows;
    s.takes_shadows = mt.shader != "ksTree";
    s.grass = mt.shader == "ksGrass";
    s.wet = render::wet_kind_named(mt.shader, mt.name, n.name);
    s.lod_in = n.lod_in, s.lod_out = n.lod_out;
    if (n.lod_out > 0 && n.sphere[3] > 0) { // (measured from its file's sphere: docs/STREAMING.md)
        s.lod_from = true;
        for (size_t k = 0; k < 3; ++k) s.lod_middle[k] = n.sphere[k];
        s.lod_out = std::max(n.lod_out, n.sphere[3]);
    }
    const float base = std::clamp(mt.value("fresnelC", 0.0f), 0.0f, 1.0f), max = mt.value("fresnelMaxLevel", 0.0f);
    if ((base > 0 || max > 0) && mt.shader != "ksMultilayer_fresnel_nm") {
        s.fresnel_c = base;
        s.fresnel_max = std::max(base, max);
        s.fresnel_exp = std::max(mt.value("fresnelEXP", 5.0f), 0.0f);
        s.coat = coat_of(mt, s.fresnel_c, s.fresnel_max);
        s.mirrors_sky = mt.shader.find("SimpleRefl") != std::string::npos;
    }
    if (mt.shader == "ksMultilayer_fresnel_nm") {
        s.glare = true;
        s.glare_c = std::max(mt.value("fresnelC", 0.0f), 0.0f), s.glare_tarmac = std::max(mt.value("tarmacSpecularMultiplier", 0.0f), 0.0f);
        s.glare_exp = std::max(mt.value("fresnelEXP", 0.0f), 0.0f), s.glare_max = std::max(max, 0.0f);
    }
    auto slot = [&](const char* name) {
        const auto t = mt.textures.find(name);
        return t == mt.textures.end() ? -1 : texture_for(t->second);
    };
    // A multiplier of 0 (or none) is taken as 1 (our reading).
    auto tiling = [&](const char* key) {
        const float v = mt.value(key, 1.0f);
        return v > 0 ? v : 1.0f;
    };
    const bool at_uvs = mt.shader == "ksMultilayer_objsp";
    if (mt.shader == "ksMultilayer" || mt.shader == "ksMultilayer_fresnel_nm" || at_uvs) {
        const int mask = slot("txMask");
        int detail[4];
        const char* slots[4] = {"txDetailR", "txDetailG", "txDetailB", "txDetailA"};
        const char* mults[4] = {"multR", "multG", "multB", "multA"};
        // ksMultilayer_fresnel_nm: a detail the material leaves out is black (measured on the test track's multilayer
        // lanes); the others' need all four (our reading, not measured).
        const bool nm = mt.shader == "ksMultilayer_fresnel_nm";
        bool all = mask >= 0;
        for (int k = 0; k < 4; ++k) {
            detail[k] = slot(slots[k]);
            if (detail[k] < 0 && nm) detail[k] = render::MeshSurface::kBlack;
            all = detail[k] != -1 && all;
        }
        if (all) {
            s.mask = mask;
            for (int k = 0; k < 4; ++k) {
                s.detail[k] = detail[k];
                if (!at_uvs) s.scale[k] = tiling(mults[k]);
                else if (const auto v = mt.values.find(mults[k]); v != mt.values.end()) {
                    if (v->second[1] > 0) s.scale[k] = v->second[1];
                    if (v->second[2] > 0) s.scale_v[k] = v->second[2];
                }
            }
            s.at_uvs = at_uvs;
            s.gain = mt.value("magicMult", 1.0f);
            if (nm) {
                // detailNMMult: its pair (u, v), as the game's own materials hold it.
                s.detail_normals = true;
                if (const int t = slot("txDetailNM"); t >= 0) s.detail_nm = t;
                if (const auto v = mt.values.find("detailNMMult"); v != mt.values.end())
                    s.nm_scale[0] = v->second[1], s.nm_scale[1] = v->second[2];
            }
        }
    } else if (mt.shader == "ksGrass") {
        const auto scale = mt.values.find("scale");
        if (const int shades = slot("txVariation"); shades >= 0 && scale != mt.values.end()) {
            s.detail[0] = shades, s.variation = true;
            s.scale[0] = scale->second[1], s.scale_v[0] = scale->second[2];
            s.gain = mt.value("gain", 0.0f);
        }
    } else if (mt.shader.rfind("ksPerPixelMultiMap", 0) == 0) {
        s.maps = slot("txMaps");
        if (const int detail = slot("txDetail"); detail >= 0 && mt.value("useDetail", 0.0f) > 0.5f) {
            s.detail[0] = detail;
            for (float& k : s.scale) k = tiling("detailUVMultiplier");
        }
    }
    if (const std::string_view sh = mt.shader; sh.size() > 9 && sh.substr(sh.size() - 9) == "_emissive") {
        s.emissive = slot("txEmissive");
        s.emissive_red = mt.value("emChannelsMode", 0.0f) > 0.5f;
        s.emissive_plain = mt.value("emSkipDiffuseMap", 0.0f) > 0.5f;
    }
    return s;
}

} // namespace

std::vector<bool> active_nodes(const Kn5& m) {
    std::vector<bool> take(m.nodes.size(), false);
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        const Kn5::Node& n = m.nodes[i];
        take[i] = n.active && (n.parent < 0 || take[size_t(n.parent)]);
    }
    return take;
}

scene::Model kn5_model(const Kn5& m, const Kn5ModelOptions& opt, std::vector<std::string>& notes, std::vector<render::MeshSurface>* surfaces) {
    if (surfaces) surfaces->clear();
    const std::vector<bool> all = opt.take ? std::vector<bool>{} : active_nodes(m);
    const std::vector<bool>& take = opt.take ? *opt.take : all;
    scene::Model model;
    std::map<std::string, int> texture_index; // by the picture's name, lower case
    std::map<std::string, const Kn5::Texture*> by_name;
    for (const Kn5::Texture& t : (opt.pictures ? opt.pictures : &m)->textures) by_name[lower(t.name)] = &t;
    auto texture_for = [&](const std::string& name) -> int {
        const std::string low = lower(name);
        if (const auto it = texture_index.find(low); it != texture_index.end()) return it->second;
        int index = -1;
        const Bytes* data = nullptr;
        if (opt.replace)
            if (const auto r = opt.replace->find(low); r != opt.replace->end()) data = &r->second;
        const auto known = by_name.find(low);
        if (!data && known != by_name.end() && !known->second->data.empty()) data = &known->second->data;
        const bool unread = !data && !opt.texels && opt.unread && known != by_name.end();
        std::optional<Picture> more;
        if (!data && !unread && opt.more_pictures) more = opt.more_pictures(low);
        if (more) {
            Picture p = shrink_to(std::move(*more), opt.max_picture);
            scene::Texture t;
            t.name = low;
            t.width = p.width, t.height = p.height;
            t.rgba = std::move(p.rgba);
            index = int(model.textures.size());
            model.textures.push_back(std::move(t));
        } else if (!data && !unread)
            notes.push_back("picture " + name + " is not in the model");
        else try {
                Picture p = opt.texels && data ? shrink_to(decode_picture(*data), opt.max_picture) : Picture{};
                scene::Texture t;
                t.name = low;
                t.width = p.width, t.height = p.height;
                t.rgba = std::move(p.rgba);
                index = int(model.textures.size());
                model.textures.push_back(std::move(t));
            } catch (const std::exception& e) {
                notes.push_back("picture " + name + ": " + e.what());
            }
        texture_index[low] = index;
        return index;
    };
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        const Kn5::Node& n = m.nodes[i];
        if (i >= take.size() || !take[i] || n.kind == Kn5::Node::Transform || !n.visible || !n.renderable || n.indices.empty())
            continue;
        if (n.material >= m.materials.size()) {
            notes.push_back("mesh " + n.name + " names no material");
            continue;
        }
        std::array<float, 16> world = m.world(n.parent);
        // A skinned mesh is drawn as its bones stand in the model: a vertex is its weights' sum over its bones of it
        // through the bone's matrix and then the bone node's place. A bone not in the model leaves its share out.
        std::vector<std::array<float, 16>> bone_world;
        if (n.kind == Kn5::Node::SkinnedMesh) {
            if (n.skin.size() != n.vertices.size() || n.bones.size() != n.bone_matrices.size()) {
                notes.push_back("skinned mesh " + n.name + " is left out: its weights do not match its vertices");
                continue;
            }
            for (size_t b = 0; b < n.bones.size(); ++b) {
                const int at = m.find(n.bones[b]);
                if (at < 0) notes.push_back("skinned mesh " + n.name + ": its bone " + n.bones[b] + " is not in the model");
                bone_world.push_back(at < 0 ? std::array<float, 16>{} : mul_rows(n.bone_matrices[b], m.world(at)));
            }
            if (!bone_world.empty()) world = bone_world[0];
        }
        const auto place = [&](const Kn5::Vertex& v, size_t k, float w) {
            if (bone_world.empty()) return apply(world, w > 0 ? v.pos : v.normal, w);
            std::array<float, 3> r{};
            for (int j = 0; j < 4; ++j) {
                const float weight = n.skin[k][size_t(j)], bone = n.skin[k][size_t(4 + j)];
                if (weight == 0 || bone < 0 || size_t(bone) >= bone_world.size()) continue;
                const auto q = apply(bone_world[size_t(bone)], w > 0 ? v.pos : v.normal, w);
                for (size_t c = 0; c < 3; ++c) r[c] += weight * q[c];
            }
            return r;
        };
        scene::Mesh mesh;
        mesh.name = n.name;
        mesh.node = int(i);
        mesh.vertices.reserve(n.vertices.size());
        for (size_t k = 0; k < n.vertices.size(); ++k) {
            const Kn5::Vertex& v = n.vertices[k];
            const auto p = place(v, k, 1), nn = place(v, k, 0);
            scene::Vertex sv;
            for (int k = 0; k < 3; ++k) sv.pos[k] = p[size_t(k)];
            const float len = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
            if (len > 0)
                for (int k = 0; k < 3; ++k) sv.normal[k] = nn[size_t(k)] / len;
            sv.uv[0] = v.uv[0], sv.uv[1] = v.uv[1];
            mesh.vertices.push_back(sv);
        }
        mesh.indices.assign(n.indices.begin(), n.indices.end());
        // A mirrored node (its frame's determinant below 0) turns its triangles' winding: they are turned back, so its
        // front faces stay counter-clockwise for back-face culling (render/forward.cpp).
        const float det = world[0] * (world[5] * world[10] - world[6] * world[9]) -
                          world[1] * (world[4] * world[10] - world[6] * world[8]) +
                          world[2] * (world[4] * world[9] - world[5] * world[8]);
        if (det < 0)
            for (size_t k = 0; k + 2 < mesh.indices.size(); k += 3) std::swap(mesh.indices[k + 1], mesh.indices[k + 2]);
        const u32 thin_tail = thin_listed(n.name) ? thin_parts_last(mesh) : 0;
        const Kn5::Material& mt = m.materials[n.material];
        scene::Primitive p;
        p.index_count = u32(mesh.indices.size());
        if (const auto t = mt.textures.find("txDiffuse"); t != mt.textures.end()) p.texture = texture_for(t->second);
        if (mt.blend == 1 || mt.shader == "ksWindscreen") p.flags |= scene::kAlphaBlend;
        if (mt.alpha_tested || mt.blend == 2) p.flags |= scene::kAlphaTest;
        // ksAlphaRef above 0 is the alpha a pixel must pass: an alpha-tested material's threshold (0 keeps the
        // renderer's 0.5), and a blended one's too (our reading: a windscreen's picture is mostly faint, alpha 0.1 ..
        // 0.5, under its 0.5, and only its dark border band shows in AC).
        if (const float ref = mt.value("ksAlphaRef", 0.0f); ref > 0 && (p.flags & (scene::kAlphaBlend | scene::kAlphaTest)))
            p.flags |= scene::kAlphaTest, p.alpha_ref = ref;
        // In AC an alpha-tested pixel covers about its alpha's share of the samples, and the faintest none: a card fainter
        // than 1/8 (Monza 1966's tree_shadow, its threshold 0.001) only casts its shadow.
        const float shadow_ref = p.alpha_ref;
        if ((p.flags & scene::kAlphaTest) && !(p.flags & scene::kAlphaBlend) && p.alpha_ref >= 0) p.alpha_ref = std::max(p.alpha_ref, 0.125f);
        // The material's own weights (its shader's values: ksAmbient, ksDiffuse, ksSpecular, ksSpecularEXP and the
        // ksEmissive colour); a missing one takes the value in parentheses.
        p.material.valid = true;
        const float amb = mt.value("ksAmbient", 0.5f), dif = mt.value("ksDiffuse", 0.5f), spe = mt.value("ksSpecular", 0.0f);
        for (int k = 0; k < 3; ++k) p.material.ambient[k] = amb, p.material.diffuse[k] = dif, p.material.specular[k] = spe;
        p.material.shininess = mt.value("ksSpecularEXP", 1.0f);
        if (const auto e = mt.values.find("ksEmissive"); e != mt.values.end())
            for (int k = 0; k < 3; ++k) p.material.emission[k] = e->second[size_t(k + 1)];
        mesh.primitives.push_back(p);
        model.meshes.push_back(std::move(mesh));
        if (surfaces) {
            surfaces->push_back(mesh_surface(mt, n, texture_for));
            surfaces->back().shadow_ref = shadow_ref;
            surfaces->back().thin_tail = surfaces->back().ground ? 0u : thin_tail;
        }
    }
    // A picture drawn only by alpha-tested meshes keeps its cover in its smaller mip levels (scene::Texture::alpha_test).
    // One that anything else draws or reads (a blended mesh, an opaque one's mask, a material's detail) is left alone.
    std::vector<float> tested(model.textures.size(), -1.0f);
    std::vector<bool> other(model.textures.size(), false);
    for (const scene::Mesh& mesh : model.meshes)
        for (const scene::Primitive& p : mesh.primitives) {
            if (p.texture < 0 || size_t(p.texture) >= tested.size()) continue;
            if ((p.flags & scene::kAlphaTest) && !(p.flags & scene::kAlphaBlend))
                tested[size_t(p.texture)] = std::max(tested[size_t(p.texture)], p.alpha_ref >= 0 ? p.alpha_ref : 0.5f);
            else
                other[size_t(p.texture)] = true;
        }
    if (surfaces)
        for (const render::MeshSurface& s : *surfaces)
            for (int t : {s.mask, s.maps, s.emissive, s.detail[0], s.detail[1], s.detail[2], s.detail[3]})
                if (t >= 0 && size_t(t) < other.size()) other[size_t(t)] = true;
    for (size_t k = 0; k < model.textures.size(); ++k)
        if (tested[k] >= 0 && !other[k]) model.textures[k].alpha_test = tested[k];
    model.compute_bounds();
    return model;
}

} // namespace openac::ac
