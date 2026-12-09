#include "openac/formats/ac/driver.h"

#include <algorithm>
#include <cstring>

namespace openac::ac {

std::map<std::string, std::array<float, 16>> parse_knh(ByteSpan d) {
    std::map<std::string, std::array<float, 16>> out;
    size_t o = 0;
    const auto need = [&](size_t n) {
        if (n > d.size() - o) throw FormatError("knh: cut short at " + std::to_string(o));
    };
    const auto u32_ = [&] {
        need(4);
        const u32 v = rd32(d, o);
        o += 4;
        return v;
    };
    // Depth first, as stored; a count of nodes still to read stands in for recursion (a deep file cannot overflow it).
    size_t left = 1, read = 0;
    while (left > 0) {
        --left;
        const u32 n = u32_();
        need(n);
        std::string name(reinterpret_cast<const char*>(d.data() + o), n);
        o += n;
        std::array<float, 16> m;
        need(64);
        std::memcpy(m.data(), d.data() + o, 64);
        o += 64;
        const u32 children = u32_();
        if (children > d.size()) throw FormatError("knh: a node with " + std::to_string(children) + " children");
        left += children;
        out.emplace(std::move(name), m); // (the first of a name)
        if (++read > d.size()) throw FormatError("knh: more nodes than bytes");
    }
    return out;
}

std::map<std::string, std::array<float, 16>> ksanim_frame(ByteSpan d, double at) {
    std::map<std::string, std::array<float, 16>> out;
    size_t o = 0;
    const auto need = [&](size_t n) {
        if (n > d.size() - o) throw FormatError("ksanim: cut short at " + std::to_string(o));
    };
    const auto u32_ = [&] {
        need(4);
        const u32 v = rd32(d, o);
        o += 4;
        return v;
    };
    const u32 version = u32_();
    if (version != 1 && version != 2) throw FormatError("ksanim: version " + std::to_string(version));
    const size_t frame_bytes = version == 1 ? 64 : 40;
    const u32 nodes = u32_();
    for (u32 i = 0; i < nodes; ++i) {
        const u32 n = u32_();
        need(n);
        std::string name(reinterpret_cast<const char*>(d.data() + o), n);
        o += n;
        const u32 frames = u32_();
        if (frames > d.size() / frame_bytes) throw FormatError("ksanim: " + std::to_string(frames) + " frames");
        need(frames * frame_bytes);
        if (frames > 0) {
            const size_t f = std::min(size_t(std::max(at, 0.0) * frames), size_t(frames) - 1);
            float v[16];
            std::memcpy(v, d.data() + o + f * frame_bytes, frame_bytes);
            std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            if (version == 1) {
                std::memcpy(m.data(), v, 64);
            } else { // the rotation's matrix turned for row vectors, each row its axis's scale
                const float x = v[0], y = v[1], z = v[2], w = v[3];
                const float r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)},
                                       {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)},
                                       {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)}};
                for (int row = 0; row < 3; ++row)
                    for (int c = 0; c < 3; ++c) m[size_t(4 * row + c)] = r[row][c] * v[7 + row];
                m[12] = v[4], m[13] = v[5], m[14] = v[6];
            }
            out.emplace(std::move(name), m);
        }
        o += frames * frame_bytes;
    }
    return out;
}

Kn5 posed_driver(const Kn5& driver, const std::map<std::string, std::array<float, 16>>& pose) {
    Kn5 out;
    out.version = driver.version, out.materials = driver.materials, out.nodes = driver.nodes;
    out.textures.reserve(driver.textures.size());
    for (const Kn5::Texture& t : driver.textures) out.textures.push_back({t.name, {}});
    for (Kn5::Node& n : out.nodes)
        if (n.kind == Kn5::Node::Transform)
            if (const auto it = pose.find(n.name); it != pose.end()) n.matrix = it->second;
    return out;
}

} // namespace openac::ac
