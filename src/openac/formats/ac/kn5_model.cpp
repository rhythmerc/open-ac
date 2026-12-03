#include "openac/formats/ac/kn5_model.h"

#include "openac/formats/ac/picture.h"

#include <cctype>
#include <cmath>
#include <map>

namespace openac::ac {

namespace scene = gt3r::scene;

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// p x m (row vectors), w = 1 for a point, 0 for a direction.
std::array<float, 3> apply(const std::array<float, 16>& m, const float p[3], float w) {
    std::array<float, 3> r{};
    for (int c = 0; c < 3; ++c) r[size_t(c)] = p[0] * m[size_t(c)] + p[1] * m[size_t(4 + c)] + p[2] * m[size_t(8 + c)] + w * m[size_t(12 + c)];
    return r;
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

scene::Model kn5_model(const Kn5& m, const Kn5ModelOptions& opt, std::vector<std::string>& notes) {
    const std::vector<bool> all = opt.take ? std::vector<bool>{} : active_nodes(m);
    const std::vector<bool>& take = opt.take ? *opt.take : all;
    scene::Model model;
    std::map<std::string, int> texture_index; // by the picture's name, lower case
    std::map<std::string, const Kn5::Texture*> by_name;
    for (const Kn5::Texture& t : m.textures) by_name[lower(t.name)] = &t;
    auto texture_for = [&](const std::string& name) -> int {
        const std::string low = lower(name);
        if (const auto it = texture_index.find(low); it != texture_index.end()) return it->second;
        int index = -1;
        const Bytes* data = nullptr;
        if (opt.replace)
            if (const auto r = opt.replace->find(low); r != opt.replace->end()) data = &r->second;
        if (!data)
            if (const auto it = by_name.find(low); it != by_name.end() && !it->second->data.empty()) data = &it->second->data;
        if (!data)
            notes.push_back("picture " + name + " is not in the model");
        else try {
                Picture p = shrink_to(decode_picture(*data), opt.max_picture);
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
        if (n.kind == Kn5::Node::SkinnedMesh) {
            notes.push_back("skinned mesh " + n.name + " is left out");
            continue;
        }
        if (n.material >= m.materials.size()) {
            notes.push_back("mesh " + n.name + " names no material");
            continue;
        }
        const std::array<float, 16> world = m.world(n.parent);
        scene::Mesh mesh;
        mesh.name = n.name;
        mesh.node = int(i);
        mesh.vertices.reserve(n.vertices.size());
        for (const Kn5::Vertex& v : n.vertices) {
            const auto p = apply(world, v.pos, 1), nn = apply(world, v.normal, 0);
            scene::Vertex sv;
            for (int k = 0; k < 3; ++k) sv.pos[k] = p[size_t(k)];
            const float len = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
            if (len > 0)
                for (int k = 0; k < 3; ++k) sv.normal[k] = nn[size_t(k)] / len;
            sv.uv[0] = v.uv[0], sv.uv[1] = v.uv[1];
            mesh.vertices.push_back(sv);
        }
        mesh.indices.assign(n.indices.begin(), n.indices.end());
        const Kn5::Material& mt = m.materials[n.material];
        scene::Primitive p;
        p.index_count = u32(mesh.indices.size());
        if (const auto t = mt.textures.find("txDiffuse"); t != mt.textures.end()) p.texture = texture_for(t->second);
        if (mt.blend == 1 || mt.shader == "ksWindscreen") p.flags |= scene::kAlphaBlend;
        if (mt.alpha_tested || mt.blend == 2) p.flags |= scene::kAlphaTest;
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
    }
    model.compute_bounds();
    return model;
}

} // namespace openac::ac
