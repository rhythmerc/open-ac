#pragma once
// Traffic lanes put together for the tests: a zip of files (as a traffic package is) and a traffic tool's lane.

#include "base/gzip.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace traffic_files {

using gt3r::Bytes;

inline void put16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
inline void put32(Bytes& b, uint32_t v) { put16(b, v & 0xffff), put16(b, v >> 16); }
inline void putf(Bytes& b, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    put32(b, v);
}

// A zip of these files, each stored or (`deflate`) deflated; no checksums (nothing here reads them).
inline Bytes zip_of(const std::vector<std::pair<std::string, Bytes>>& files, bool deflate) {
    Bytes out, dir;
    for (const auto& [name, data] : files) {
        Bytes packed = data;
        if (deflate) {
            const Bytes z = gt3r::deflate_zlib(data); // zlib's 2-byte head and 4-byte tail around the raw stream
            packed.assign(z.begin() + 2, z.end() - 4);
        }
        const uint32_t local = uint32_t(out.size());
        put32(out, 0x04034b50), put16(out, 20), put16(out, 0), put16(out, deflate ? 8 : 0), put32(out, 0), put32(out, 0);
        put32(out, uint32_t(packed.size())), put32(out, uint32_t(data.size())), put16(out, uint16_t(name.size())), put16(out, 0);
        out.insert(out.end(), name.begin(), name.end());
        out.insert(out.end(), packed.begin(), packed.end());
        put32(dir, 0x02014b50), put16(dir, 20), put16(dir, 20), put16(dir, 0), put16(dir, deflate ? 8 : 0), put32(dir, 0);
        put32(dir, 0), put32(dir, uint32_t(packed.size())), put32(dir, uint32_t(data.size()));
        put16(dir, uint16_t(name.size())), put16(dir, 0), put16(dir, 0), put16(dir, 0), put16(dir, 0), put32(dir, 0);
        put32(dir, local);
        dir.insert(dir.end(), name.begin(), name.end());
    }
    const uint32_t at = uint32_t(out.size());
    out.insert(out.end(), dir.begin(), dir.end());
    put32(out, 0x06054b50), put16(out, 0), put16(out, 0), put16(out, uint16_t(files.size())), put16(out, uint16_t(files.size()));
    put32(out, uint32_t(dir.size())), put32(out, at), put16(out, 0);
    return out;
}

// A traffic tool's lane (version -1): points along x from `x0`, 30 m apart, at height 1, radius 500 + i, camber 0.01.
inline Bytes lane_file(int points, float x0 = 0) {
    Bytes b;
    put32(b, 0xffffffffu), put32(b, uint32_t(points));
    for (int i = 0; i < points; ++i) putf(b, x0 + 30.0f * i), putf(b, 1), putf(b, 0), putf(b, 500.0f + i), putf(b, 0.01f);
    return b;
}

// A track's own racing line (its ai/fast_lane.ai, version 7): `points` of them 30 m apart.
inline Bytes racing_line(int points) {
    Bytes b;
    put32(b, 7), put32(b, uint32_t(points)), put32(b, 0), put32(b, 0);
    for (int i = 0; i < points; ++i) putf(b, 30.0f * i), putf(b, 0), putf(b, 0), putf(b, 30.0f * i), put32(b, uint32_t(i));
    put32(b, uint32_t(points));
    for (int i = 0; i < points * 18; ++i) putf(b, 0);
    return b;
}

} // namespace traffic_files
