#include "openac/stream/track_cost.h"

#include "openac/formats/ac/track.h"

#include "base/file.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <utility>

namespace openac::stream {

namespace {

// A model's file read in order through a window: what is wanted read, what is not skipped without being read.
class Cursor {
public:
    explicit Cursor(gt3r::File& f) : f_(f), buffer_(1 << 16) {}
    u64 at() const { return at_; }
    u64 left() const { return f_.size() - at_; }
    void skip(u64 n) {
        if (n > left()) throw FormatError("cut short");
        at_ += n;
    }
    void read(void* out, size_t n) {
        if (n > left()) throw FormatError("cut short");
        auto* o = static_cast<u8*>(out);
        while (n > 0) {
            if (at_ < start_ || at_ >= start_ + filled_) {
                start_ = at_, filled_ = size_t(std::min<u64>(buffer_.size(), f_.size() - at_));
                f_.read_at(start_, buffer_.data(), filled_);
            }
            const size_t from = size_t(at_ - start_), take = std::min(n, filled_ - from);
            std::memcpy(o, buffer_.data() + from, take);
            o += take, n -= take, at_ += take;
        }
    }
    u32 u32_() {
        u8 b[4];
        read(b, 4);
        return u32(b[0]) | u32(b[1]) << 8 | u32(b[2]) << 16 | u32(b[3]) << 24;
    }
    u8 u8_() {
        u8 b;
        read(&b, 1);
        return b;
    }
    float f32() {
        const u32 v = u32_();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    std::string str() {
        const u32 n = u32_();
        if (n > 65536) throw FormatError("a name too long");
        std::string s(n, '\0');
        read(s.data(), n);
        return s;
    }

private:
    gt3r::File& f_;
    std::vector<u8> buffer_;
    u64 at_ = 0, start_ = 0;
    size_t filled_ = 0;
};

u32 be32(const u8* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
u32 le32(const u8* p) { return u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24; }

// A picture's width and height from the first bytes of its file (`head`, `n` of them): DDS, PNG, or JPEG's frame.
bool picture_size(const u8* head, size_t n, u32& w, u32& h) {
    if (n >= 20 && std::memcmp(head, "DDS ", 4) == 0) return h = le32(head + 12), w = le32(head + 16), true;
    if (n >= 24 && std::memcmp(head, "\x89PNG", 4) == 0) return w = be32(head + 16), h = be32(head + 20), true;
    if (n >= 4 && head[0] == 0xFF && head[1] == 0xD8) {
        for (size_t at = 2; at + 9 < n;) {
            if (head[at] != 0xFF) return false;
            const u8 marker = head[at + 1];
            const size_t length = size_t(head[at + 2]) << 8 | head[at + 3];
            if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC)
                return h = u32(head[at + 5]) << 8 | head[at + 6], w = u32(head[at + 7]) << 8 | head[at + 8], true;
            at += 2 + length;
        }
    }
    return false;
}

using Matrix = std::array<float, 16>;

Matrix times(const Matrix& a, const Matrix& b) { // row vectors: a then b
    Matrix r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k) r[i * 4 + j] += a[i * 4 + k] * b[k * 4 + j];
    return r;
}

// A draw distance this far or none: drawn from anywhere on a track.
constexpr float kFar = 2000;

void read_node(Cursor& c, ModelCost& out, const Matrix& parent, const float offset[3], int depth) {
    if (depth > 256) throw FormatError("nodes nested too deep");
    const u32 kind = c.u32_();
    if (kind < 1 || kind > 3) throw FormatError("a node of kind " + std::to_string(kind));
    const std::string name = c.str();
    const u32 children = c.u32_();
    c.u8_(); // active
    Matrix world = parent;
    if (kind == 1) {
        Matrix m;
        for (float& f : m) f = c.f32();
        world = times(m, parent);
    } else {
        c.u8_(); // shadows
        const bool visible = c.u8_() != 0;
        c.u8_(); // transparent
        if (kind == 3) {
            const u32 bones = c.u32_();
            for (u32 b = 0; b < bones; ++b) c.str(), c.skip(64);
        }
        const u32 vertices = c.u32_();
        c.skip(u64(vertices) * (kind == 2 ? 44 : 76));
        const u32 indices = c.u32_();
        c.skip(u64(indices) * 2);
        c.skip(8); // material, layer
        c.f32();   // lod in
        const float lod_out = c.f32();
        ++out.meshes, out.vertices += vertices, out.triangles += indices / 3;
        if (visible && (lod_out <= 0 || lod_out >= kFar)) out.far_triangles += indices / 3;
        if (kind == 2) {
            float s[4];
            for (float& f : s) f = c.f32();
            c.u8_(); // renderable
            // Its center in the track's frame (a mesh's vertices are in its parent's).
            const float x = s[0] * world[0] + s[1] * world[4] + s[2] * world[8] + world[12] + offset[0];
            const float z = s[0] * world[2] + s[1] * world[6] + s[2] * world[10] + world[14] + offset[2];
            out.min_x = std::min(out.min_x, x), out.max_x = std::max(out.max_x, x);
            out.min_z = std::min(out.min_z, z), out.max_z = std::max(out.max_z, z);
            // A physical mesh (its name a number, then its surface's key: 1ROAD, 2GRASS): the ground driven on, its
            // whole sphere.
            size_t digits = 0;
            while (digits < name.size() && name[digits] >= '0' && name[digits] <= '9') ++digits;
            if (digits > 0 && digits < name.size() && name[digits] >= 'A' && name[digits] <= 'Z') {
                const float r = std::min(s[3], 500.0f); // (a huge ground plane's sphere would say nothing)
                out.ground_min_x = std::min(out.ground_min_x, x - r), out.ground_max_x = std::max(out.ground_max_x, x + r);
                out.ground_min_z = std::min(out.ground_min_z, z - r), out.ground_max_z = std::max(out.ground_max_z, z + r);
            }
        }
    }
    for (u32 i = 0; i < children; ++i) read_node(c, out, world, offset, depth + 1);
}

} // namespace

ModelCost model_cost(const std::string& file, const float position[3]) {
    static const float kNone[3] = {0, 0, 0};
    const float* offset = position ? position : kNone;
    ModelCost out;
    out.file = file;
    std::unique_ptr<gt3r::File> f;
    try {
        f = gt3r::File::open(file);
    } catch (const std::exception& e) {
        out.readable = false, out.why = e.what();
        return out;
    }
    if (!f) {
        out.readable = false, out.why = "cannot be opened";
        return out;
    }
    out.bytes = f->size();
    try {
        Cursor c(*f);
        char magic[6];
        c.read(magic, 6);
        if (std::memcmp(magic, "sc6969", 6) != 0) throw FormatError("not a model this reads (encrypted?)");
        const u32 version = c.u32_();
        if (version < 5 || version > 6) throw FormatError("version " + std::to_string(version));
        if (version > 5) c.u32_();
        const u32 textures = c.u32_();
        for (u32 t = 0; t < textures; ++t) {
            c.u32_();
            ModelCost::Picture p;
            p.name = c.str();
            p.size = c.u32_();
            const u64 start = c.at();
            u8 head[4096];
            const size_t n = size_t(std::min<u64>(sizeof head, p.size));
            c.read(head, n);
            p.known = picture_size(head, n, p.width, p.height);
            c.skip(start + p.size - c.at());
            out.pictures.push_back(std::move(p));
        }
        const u32 materials = c.u32_();
        for (u32 m = 0; m < materials; ++m) {
            c.str(), c.str();
            c.skip(6);
            const u32 values = c.u32_();
            for (u32 v = 0; v < values; ++v) c.str(), c.skip(40);
            const u32 slots = c.u32_();
            for (u32 s = 0; s < slots; ++s) c.str(), c.u32_(), c.str();
        }
        const Matrix identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        read_node(c, out, identity, offset, 0);
    } catch (const std::exception& e) {
        out.readable = false, out.why = e.what();
    }
    return out;
}

std::vector<LayoutCost> track_cost(const std::string& root, int max_picture) {
    std::vector<std::string> layouts = ac::track_layouts(root);
    if (layouts.empty()) layouts.push_back("");
    std::map<std::string, ModelCost> read; // each model once, by its file and place
    std::vector<LayoutCost> out;
    for (const std::string& name : layouts) {
        const auto layout = ac::track_layout(root, name);
        if (!layout) continue;
        LayoutCost l;
        l.layout = name;
        std::map<std::pair<std::string, u64>, bool> seen; // pictures by name and size
        float min_x = 1e30f, max_x = -1e30f, min_z = 1e30f, max_z = -1e30f;
        float gmin_x = 1e30f, gmax_x = -1e30f, gmin_z = 1e30f, gmax_z = -1e30f;
        for (const ac::TrackLayout::Model& m : layout->models) {
            const std::string key = m.file + "@" + std::to_string(m.position[0]) + "," + std::to_string(m.position[2]);
            auto it = read.find(key);
            if (it == read.end()) it = read.emplace(key, model_cost(root + "/" + m.file, m.position.data())).first;
            const ModelCost& mc = it->second;
            l.models.push_back(mc);
            l.file_bytes += mc.bytes, l.readable &= mc.readable;
            l.meshes += mc.meshes, l.vertices += mc.vertices, l.triangles += mc.triangles, l.far_triangles += mc.far_triangles;
            min_x = std::min(min_x, mc.min_x), max_x = std::max(max_x, mc.max_x);
            min_z = std::min(min_z, mc.min_z), max_z = std::max(max_z, mc.max_z);
            gmin_x = std::min(gmin_x, mc.ground_min_x), gmax_x = std::max(gmax_x, mc.ground_max_x);
            gmin_z = std::min(gmin_z, mc.ground_min_z), gmax_z = std::max(gmax_z, mc.ground_max_z);
            for (const ModelCost::Picture& p : mc.pictures) {
                if (!seen.emplace(std::pair{p.name, p.size}, true).second) continue;
                ++l.pictures, l.picture_file_bytes += p.size;
                if (p.known) {
                    u32 w = p.width, h = p.height;
                    while (max_picture > 0 && (w > u32(max_picture) || h > u32(max_picture)) && w > 1 && h > 1) w /= 2, h /= 2;
                    l.texels += u64(w) * h;
                }
                else ++l.unknown_pictures;
            }
        }
        if (max_x >= min_x) l.width = max_x - min_x, l.depth = max_z - min_z;
        if (gmax_x >= gmin_x) l.ground_width = gmax_x - gmin_x, l.ground_depth = gmax_z - gmin_z;
        out.push_back(std::move(l));
    }
    return out;
}

} // namespace openac::stream
