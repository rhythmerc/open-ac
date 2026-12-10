#include "openac/formats/ac/kn5_write.h"

#include <cstring>

namespace openac::ac {

namespace {

struct Out {
    Bytes& b;
    void u8_(u32 v) { b.push_back(u8(v)); }
    void u32_(u32 v) {
        for (int k = 0; k < 4; ++k) b.push_back(u8(v >> (8 * k)));
    }
    void f32(float f) {
        u32 v;
        std::memcpy(&v, &f, 4);
        u32_(v);
    }
    void str(const std::string& s) {
        u32_(u32(s.size()));
        b.insert(b.end(), s.begin(), s.end());
    }
};

void write_node(const Kn5& m, size_t at, const std::vector<std::vector<size_t>>& children, Out& o) {
    const Kn5::Node& n = m.nodes[at];
    o.u32_(n.kind), o.str(n.name), o.u32_(u32(children[at].size())), o.u8_(n.active);
    if (n.kind == Kn5::Node::Transform) {
        for (float f : n.matrix) o.f32(f);
    } else {
        o.u8_(n.casts_shadows), o.u8_(n.visible), o.u8_(n.transparent);
        const bool skinned = n.kind == Kn5::Node::SkinnedMesh;
        if (skinned) {
            o.u32_(u32(n.bones.size()));
            for (size_t b = 0; b < n.bones.size(); ++b) {
                o.str(n.bones[b]);
                for (float f : b < n.bone_matrices.size() ? n.bone_matrices[b] : std::array<float, 16>{}) o.f32(f);
            }
        }
        o.u32_(u32(n.vertices.size()));
        for (size_t k = 0; k < n.vertices.size(); ++k) {
            const Kn5::Vertex& v = n.vertices[k];
            for (float f : v.pos) o.f32(f);
            for (float f : v.normal) o.f32(f);
            for (float f : v.uv) o.f32(f);
            for (float f : v.tangent) o.f32(f);
            if (skinned)
                for (float f : k < n.skin.size() ? n.skin[k] : std::array<float, 8>{}) o.f32(f);
        }
        o.u32_(u32(n.indices.size()));
        for (u16 i : n.indices) o.u8_(i & 0xff), o.u8_(i >> 8);
        o.u32_(n.material), o.u32_(n.layer), o.f32(n.lod_in), o.f32(n.lod_out);
        if (!skinned) {
            for (float f : n.sphere) o.f32(f);
            o.u8_(n.renderable);
        }
    }
    for (size_t c : children[at]) write_node(m, c, children, o);
}

} // namespace

void write_kn5_materials(const std::vector<Kn5::Material>& materials, Bytes& out) {
    Out o{out};
    o.u32_(u32(materials.size()));
    for (const Kn5::Material& mt : materials) {
        o.str(mt.name), o.str(mt.shader), o.u8_(mt.blend), o.u8_(mt.alpha_tested), o.u32_(mt.depth_mode);
        o.u32_(u32(mt.values.size()));
        // The value, then as 2, 3 and 4 lanes: written so that Kn5::parse takes back the same lanes.
        for (const auto& [key, l] : mt.values) {
            o.str(key);
            for (float f : {l[0], l[1], l[2], l[1], l[2], l[3], l[1], l[2], l[3], 0.0f}) o.f32(f);
        }
        o.u32_(u32(mt.textures.size()));
        for (const auto& [slot, picture] : mt.textures) o.str(slot), o.u32_(0), o.str(picture);
    }
}

void write_kn5_nodes(const Kn5& m, size_t root, Bytes& out) {
    std::vector<std::vector<size_t>> children(m.nodes.size());
    for (size_t i = 0; i < m.nodes.size(); ++i)
        if (m.nodes[i].parent >= 0 && size_t(m.nodes[i].parent) < m.nodes.size()) children[size_t(m.nodes[i].parent)].push_back(i);
    Out o{out};
    write_node(m, root, children, o);
}

Bytes write_kn5(const Kn5& m) {
    Bytes b;
    Out o{b};
    for (char c : std::string("sc6969")) o.u8_(u8(c));
    o.u32_(6), o.u32_(0);
    o.u32_(u32(m.textures.size()));
    for (const Kn5::Texture& t : m.textures) {
        o.u32_(1), o.str(t.name), o.u32_(u32(t.data.size()));
        b.insert(b.end(), t.data.begin(), t.data.end());
    }
    write_kn5_materials(m.materials, b);
    if (!m.nodes.empty()) write_kn5_nodes(m, 0, b);
    return b;
}

} // namespace openac::ac
