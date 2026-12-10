#include "openac/formats/ac/picture.h"

#include <algorithm>
#include <array>
#include <cstring>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#include "stb_image.h"
#define BCDEC_IMPLEMENTATION
#include "bcdec.h" // (third_party/bcdec: BC7)

namespace openac::ac {

namespace {

u32 pack(u32 r, u32 g, u32 b, u32 a) { return r | g << 8 | b << 16 | a << 24; }

// A 4x4 block's colors from its two 5:6:5 ends (DXT1's with transparent black when the first is not the larger).
void color_block(const u8* b, bool dxt1, u32 out[16]) {
    const u32 c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
    auto expand = [](u32 c, u32 lane[3]) {
        lane[0] = (c >> 11 & 31) * 255 / 31, lane[1] = (c >> 5 & 63) * 255 / 63, lane[2] = (c & 31) * 255 / 31;
    };
    u32 e0[3], e1[3];
    expand(c0, e0), expand(c1, e1);
    u32 pal[4];
    pal[0] = pack(e0[0], e0[1], e0[2], 255), pal[1] = pack(e1[0], e1[1], e1[2], 255);
    if (c0 > c1 || !dxt1) {
        pal[2] = pack((2 * e0[0] + e1[0]) / 3, (2 * e0[1] + e1[1]) / 3, (2 * e0[2] + e1[2]) / 3, 255);
        pal[3] = pack((e0[0] + 2 * e1[0]) / 3, (e0[1] + 2 * e1[1]) / 3, (e0[2] + 2 * e1[2]) / 3, 255);
    } else {
        pal[2] = pack((e0[0] + e1[0]) / 2, (e0[1] + e1[1]) / 2, (e0[2] + e1[2]) / 2, 255);
        pal[3] = 0;
    }
    const u32 bits = b[4] | b[5] << 8 | b[6] << 16 | u32(b[7]) << 24;
    for (int i = 0; i < 16; ++i) out[i] = pal[bits >> (2 * i) & 3];
}

// A 4x4 block of one 8-bit lane between two ends (DXT5's alpha, BC4, BC5's halves).
void lane_block(const u8* b, u8 out[16]) {
    const u32 a0 = b[0], a1 = b[1];
    u32 pal[8] = {a0, a1};
    if (a0 > a1)
        for (int i = 1; i < 7; ++i) pal[i + 1] = ((7 - i) * a0 + i * a1) / 7;
    else {
        for (int i = 1; i < 5; ++i) pal[i + 1] = ((5 - i) * a0 + i * a1) / 5;
        pal[6] = 0, pal[7] = 255;
    }
    u64 bits = 0;
    for (int i = 0; i < 6; ++i) bits |= u64(b[2 + i]) << (8 * i);
    for (int i = 0; i < 16; ++i) out[i] = u8(pal[bits >> (3 * i) & 7]);
}

enum class Dxt { One, Three, Five, Bc4, Bc5, Bc7 };

Picture decode_blocks(ByteSpan d, size_t o, u32 w, u32 h, Dxt kind) {
    const size_t block = kind == Dxt::One || kind == Dxt::Bc4 ? 8 : 16; // (BC7's 16 too)
    const u32 bw = (w + 3) / 4, bh = (h + 3) / 4;
    if (o + size_t(bw) * bh * block > d.size()) throw FormatError("dds: cut short");
    Picture p;
    p.width = w, p.height = h;
    p.rgba.assign(size_t(w) * h, 0);
    for (u32 by = 0; by < bh; ++by)
        for (u32 bx = 0; bx < bw; ++bx) {
            const u8* b = d.data() + o + (size_t(by) * bw + bx) * block;
            u32 px[16];
            switch (kind) {
            case Dxt::One: color_block(b, true, px); break;
            case Dxt::Three:
                color_block(b + 8, false, px);
                for (int i = 0; i < 16; ++i) px[i] = (px[i] & 0xFFFFFF) | u32((b[i / 2] >> (4 * (i & 1)) & 15) * 17) << 24;
                break;
            case Dxt::Five: {
                u8 a[16];
                lane_block(b, a);
                color_block(b + 8, false, px);
                for (int i = 0; i < 16; ++i) px[i] = (px[i] & 0xFFFFFF) | u32(a[i]) << 24;
                break;
            }
            case Dxt::Bc4: {
                u8 r[16];
                lane_block(b, r);
                for (int i = 0; i < 16; ++i) px[i] = pack(r[i], r[i], r[i], 255);
                break;
            }
            case Dxt::Bc5: {
                u8 r[16], g[16];
                lane_block(b, r), lane_block(b + 8, g);
                for (int i = 0; i < 16; ++i) px[i] = pack(r[i], g[i], 255, 255); // a normal map's x and y
                break;
            }
            case Dxt::Bc7: bcdec_bc7(b, px, 16); break; // (its texels' bytes red, green, blue, alpha: as pack's)
            }
            for (int i = 0; i < 16; ++i) {
                const u32 x = bx * 4 + i % 4, y = by * 4 + i / 4;
                if (x < w && y < h) p.rgba[size_t(y) * w + x] = px[i];
            }
        }
    return p;
}

int lowest_bit(u32 m) {
    for (int i = 0; i < 32; ++i)
        if (m >> i & 1) return i;
    return 0;
}

u32 lane(u32 texel, u32 mask) {
    if (!mask) return 255;
    const u32 v = (texel & mask) >> lowest_bit(mask), top = mask >> lowest_bit(mask);
    return v * 255 / top;
}

Picture decode_dds(ByteSpan d) {
    if (d.size() < 128) throw FormatError("dds: cut short");
    const u32 h = rd32(d, 12), w = rd32(d, 16);
    if (!w || !h || w > 16384 || h > 16384) throw FormatError("dds: size " + std::to_string(w) + "x" + std::to_string(h));
    const u32 pf_flags = rd32(d, 80);
    char fourcc[5] = {};
    std::memcpy(fourcc, d.data() + 84, 4);
    if (pf_flags & 4) { // a FourCC
        const std::string f = fourcc;
        if (f == "DXT1") return decode_blocks(d, 128, w, h, Dxt::One);
        if (f == "DXT2" || f == "DXT3") return decode_blocks(d, 128, w, h, Dxt::Three);
        if (f == "DXT4" || f == "DXT5") return decode_blocks(d, 128, w, h, Dxt::Five);
        if (f == "ATI1" || f == "BC4U") return decode_blocks(d, 128, w, h, Dxt::Bc4);
        if (f == "ATI2" || f == "BC5U") return decode_blocks(d, 128, w, h, Dxt::Bc5);
        if (f == "DX10") {
            if (d.size() < 148) throw FormatError("dds: cut short");
            const u32 format = rd32(d, 128);
            if (format >= 70 && format <= 72) return decode_blocks(d, 148, w, h, Dxt::One);
            if (format >= 73 && format <= 75) return decode_blocks(d, 148, w, h, Dxt::Three);
            if (format >= 76 && format <= 78) return decode_blocks(d, 148, w, h, Dxt::Five);
            if (format >= 79 && format <= 81) return decode_blocks(d, 148, w, h, Dxt::Bc4);
            if (format >= 82 && format <= 84) return decode_blocks(d, 148, w, h, Dxt::Bc5);
            if (format >= 97 && format <= 99) return decode_blocks(d, 148, w, h, Dxt::Bc7);
            throw FormatError("dds: DXGI format " + std::to_string(format) + " is not read");
        }
        throw FormatError("dds: format " + f + " is not read");
    }
    // Uncompressed texels of 8 to 32 bits, each lane by its mask; a luminance picture (flag 0x20000) has its one lane
    // in the red mask, shown as gray.
    const u32 bits = rd32(d, 88);
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) throw FormatError("dds: " + std::to_string(bits) + "-bit texels are not read");
    const bool luminance = (pf_flags & 0x20000) != 0;
    const u32 rm = rd32(d, 92), gm = luminance ? rm : rd32(d, 96), bm = luminance ? rm : rd32(d, 100), am = (pf_flags & 1) ? rd32(d, 104) : 0;
    const size_t step = bits / 8;
    if (128 + size_t(w) * h * step > d.size()) throw FormatError("dds: cut short");
    Picture p;
    p.width = w, p.height = h;
    p.rgba.resize(size_t(w) * h);
    for (size_t i = 0; i < p.rgba.size(); ++i) {
        const u8* t = d.data() + 128 + i * step;
        u32 texel = 0;
        for (size_t k = 0; k < step; ++k) texel |= u32(t[k]) << (8 * k);
        p.rgba[i] = pack(lane(texel, rm), lane(texel, gm), lane(texel, bm), lane(texel, am));
    }
    return p;
}

} // namespace

Picture decode_picture(ByteSpan file) {
    if (file.size() >= 4 && std::memcmp(file.data(), "DDS ", 4) == 0) return decode_dds(file);
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load_from_memory(file.data(), int(file.size()), &w, &h, &n, 4);
    if (!px) throw FormatError(std::string("picture: ") + stbi_failure_reason());
    Picture p;
    p.width = u32(w), p.height = u32(h);
    p.rgba.resize(size_t(w) * h);
    std::memcpy(p.rgba.data(), px, p.rgba.size() * 4);
    stbi_image_free(px);
    return p;
}

Picture shrink_to(Picture p, u32 most) {
    while (p.width > most || p.height > most) {
        const u32 w = std::max(1u, p.width / 2), h = std::max(1u, p.height / 2);
        std::vector<u32> out(size_t(w) * h);
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x) {
                u32 sum[4] = {};
                for (u32 dy = 0; dy < 2; ++dy)
                    for (u32 dx = 0; dx < 2; ++dx) {
                        const u32 t = p.rgba[size_t(std::min(p.height - 1, y * 2 + dy)) * p.width + std::min(p.width - 1, x * 2 + dx)];
                        for (int c = 0; c < 4; ++c) sum[c] += t >> (8 * c) & 255;
                    }
                out[size_t(y) * w + x] = pack(sum[0] / 4, sum[1] / 4, sum[2] / 4, sum[3] / 4);
            }
        p.rgba = std::move(out), p.width = w, p.height = h;
    }
    return p;
}

std::array<float, 3> mean_color(const Picture& p) {
    for (int pass = 0; pass < 2; ++pass) {
        double sum[3] = {};
        size_t n = 0;
        for (u32 t : p.rgba) {
            if (pass == 0 && (t >> 24) <= 128) continue;
            for (int c = 0; c < 3; ++c) sum[c] += t >> (8 * c) & 255;
            ++n;
        }
        if (n) return {float(sum[0] / n / 255), float(sum[1] / n / 255), float(sum[2] / n / 255)};
    }
    return {1, 1, 1};
}

} // namespace openac::ac
