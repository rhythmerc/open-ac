#include "openac/formats/ac/kn5.h"

#include <cstring>

namespace openac::ac {

namespace {

class Reader {
public:
    explicit Reader(ByteSpan d) : d_(d) {}
    void need(size_t n) const {
        if (n > d_.size() - o_) throw FormatError("kn5: cut short at " + std::to_string(o_));
    }
    u8 u8_() {
        need(1);
        return d_[o_++];
    }
    u32 u32_() {
        need(4);
        const u32 v = rd32(d_, o_);
        o_ += 4;
        return v;
    }
    float f32() {
        const u32 v = u32_();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    std::string str() {
        const u32 n = u32_();
        need(n);
        std::string s(reinterpret_cast<const char*>(d_.data() + o_), n);
        o_ += n;
        return s;
    }
    ByteSpan take(size_t n) {
        need(n);
        const ByteSpan s = d_.subspan(o_, n);
        o_ += n;
        return s;
    }
    size_t at() const { return o_; }
    size_t left() const { return d_.size() - o_; }

private:
    ByteSpan d_;
    size_t o_ = 0;
};

void read_node(Reader& r, Kn5& out, int parent, int depth) {
    if (depth > 256) throw FormatError("kn5: nodes nested too deep");
    Kn5::Node n;
    const u32 kind = r.u32_();
    if (kind < 1 || kind > 3) throw FormatError("kn5: node kind " + std::to_string(kind) + " at " + std::to_string(r.at()));
    n.kind = Kn5::Node::Kind(kind);
    n.name = r.str();
    n.parent = parent;
    const u32 children = r.u32_();
    n.active = r.u8_() != 0;
    if (n.kind == Kn5::Node::Transform) {
        for (float& f : n.matrix) f = r.f32();
    } else {
        n.casts_shadows = r.u8_() != 0;
        n.visible = r.u8_() != 0;
        n.transparent = r.u8_() != 0;
        if (n.kind == Kn5::Node::SkinnedMesh) {
            const u32 bones = r.u32_();
            r.need(size_t(bones) * 68);
            for (u32 b = 0; b < bones; ++b) {
                n.bones.push_back(r.str());
                std::array<float, 16> m{};
                for (float& f : m) f = r.f32();
                n.bone_matrices.push_back(m);
            }
        }
        const u32 count = r.u32_();
        const size_t stride = n.kind == Kn5::Node::Mesh ? 44 : 76; // a skinned vertex adds 4 weights and 4 bone numbers
        r.need(size_t(count) * stride);
        n.vertices.resize(count);
        for (Kn5::Vertex& v : n.vertices) {
            for (float& f : v.pos) f = r.f32();
            for (float& f : v.normal) f = r.f32();
            for (float& f : v.uv) f = r.f32();
            for (float& f : v.tangent) f = r.f32();
            if (stride > 44) {
                std::array<float, 8> k{};
                for (float& f : k) f = r.f32();
                n.skin.push_back(k);
            }
        }
        const u32 indices = r.u32_();
        r.need(size_t(indices) * 2);
        n.indices.resize(indices);
        for (u16& i : n.indices) {
            const ByteSpan b = r.take(2);
            i = u16(b[0] | b[1] << 8);
            if (i >= count) throw FormatError("kn5: mesh " + n.name + " names a vertex it lacks");
        }
        if (indices % 3) throw FormatError("kn5: mesh " + n.name + " has a partial triangle");
        n.material = r.u32_();
        if (n.material >= out.materials.size()) throw FormatError("kn5: mesh " + n.name + " names a material the file lacks");
        n.layer = r.u32_();
        n.lod_in = r.f32();
        n.lod_out = r.f32();
        if (n.kind == Kn5::Node::Mesh) { // (a skinned mesh's record ends at its detail distances)
            for (float& f : n.sphere) f = r.f32();
            n.renderable = r.u8_() != 0;
        }
    }
    const int self = int(out.nodes.size());
    out.nodes.push_back(std::move(n));
    if (children > r.left()) throw FormatError("kn5: cut short in " + out.nodes.back().name);
    for (u32 c = 0; c < children; ++c) read_node(r, out, self, depth + 1);
}

} // namespace

bool Kn5::looks_like(ByteSpan file) { return file.size() >= 10 && std::memcmp(file.data(), "sc6969", 6) == 0; }

Kn5 Kn5::parse(ByteSpan file, bool pictures) {
    if (!looks_like(file)) throw FormatError("kn5: not a model (no sc6969)");
    Reader r(file);
    r.take(6);
    Kn5 out;
    out.version = r.u32_();
    if (out.version < 5 || out.version > 6) throw FormatError("kn5: version " + std::to_string(out.version) + " is not read");
    if (out.version > 5) r.u32_();
    const u32 textures = r.u32_();
    for (u32 t = 0; t < textures; ++t) {
        Texture tx;
        r.u32_(); // in use
        tx.name = r.str();
        tx.size = r.u32_();
        tx.offset = r.at();
        const ByteSpan data = r.take(tx.size);
        if (pictures) tx.data.assign(data.begin(), data.end());
        out.textures.push_back(std::move(tx));
    }
    const u32 materials = r.u32_();
    for (u32 m = 0; m < materials; ++m) {
        Material mt;
        mt.name = r.str();
        mt.shader = r.str();
        mt.blend = r.u8_();
        mt.alpha_tested = r.u8_() != 0;
        mt.depth_mode = r.u32_();
        const u32 values = r.u32_();
        for (u32 v = 0; v < values; ++v) {
            const std::string key = r.str();
            std::array<float, 4> lanes{};
            lanes[0] = r.f32();
            // Then the value as 2, 3 and 4 lanes (a colour is in its 3 or 4, a pair in its 2): those that are not 0 kept,
            // the 4 first, then the 3.
            float v2[2], v3[3], v4[4];
            for (float& f : v2) f = r.f32();
            for (float& f : v3) f = r.f32();
            for (float& f : v4) f = r.f32();
            lanes[1] = v2[0], lanes[2] = v2[1];
            if (v3[0] != 0 || v3[1] != 0 || v3[2] != 0) lanes[1] = v3[0], lanes[2] = v3[1], lanes[3] = v3[2];
            if (v4[0] != 0 || v4[1] != 0 || v4[2] != 0) lanes[1] = v4[0], lanes[2] = v4[1], lanes[3] = v4[2];
            mt.values[key] = lanes;
        }
        const u32 slots = r.u32_();
        for (u32 s = 0; s < slots; ++s) {
            const std::string slot = r.str();
            r.u32_(); // its register
            mt.textures[slot] = r.str();
        }
        out.materials.push_back(std::move(mt));
    }
    read_node(r, out, -1, 0);
    return out;
}

void Kn5::parse_nodes(ByteSpan data, Kn5& into, int parent) {
    Reader r(data);
    read_node(r, into, parent, 0);
}

std::array<float, 16> Kn5::world(int node) const {
    std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (int n = node; n >= 0; n = nodes[n].parent) {
        if (nodes[n].kind != Node::Transform) continue;
        // m = m x parent (row vectors: the child's matrix first).
        const std::array<float, 16>& p = nodes[n].matrix;
        std::array<float, 16> r{};
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                for (int k = 0; k < 4; ++k) r[i * 4 + j] += m[i * 4 + k] * p[k * 4 + j];
        m = r;
    }
    return m;
}

int Kn5::find(const std::string& name) const {
    for (size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].name == name) return int(i);
    return -1;
}

} // namespace openac::ac
