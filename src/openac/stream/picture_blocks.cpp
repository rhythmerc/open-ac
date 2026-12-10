#include "openac/stream/picture_blocks.h"

#include "render/gpu_context.h" // gt3r::render::for_each_mip

#include "astcenc.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

namespace openac::stream {
namespace {

// One encoder for each thread that asks, and one more weighing alpha four times the colours (an alpha-tested picture's:
// its outline is where alpha crosses the threshold): their tables are made once.
struct Codec {
    astcenc_context* context = nullptr;
    explicit Codec(float alpha_weight) {
        astcenc_config config{};
        // Medium: within about 1 dB of the slower settings on these pictures, at twice the speed of the next.
        if (astcenc_config_init(ASTCENC_PRF_LDR, 4, 4, 1, ASTCENC_PRE_MEDIUM, 0, &config) != ASTCENC_SUCCESS) return;
        config.cw_a_weight = alpha_weight;
        if (astcenc_context_alloc(&config, 1, &context) != ASTCENC_SUCCESS) context = nullptr;
    }
    ~Codec() {
        if (context) astcenc_context_free(context);
    }
};

astcenc_context* codec(bool alpha_tested = false) {
    thread_local Codec plain(1.0f), tested(4.0f);
    astcenc_context* c = (alpha_tested ? tested : plain).context;
    if (!c) throw std::runtime_error("the ASTC encoder could not start");
    return c;
}

constexpr astcenc_swizzle kAsIs{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
constexpr float kCoverMargin = 8.0f / 255.0f;

void encode(const u32* texels, u32 w, u32 h, std::vector<u8>& out, bool alpha_tested) {
    astcenc_context* c = codec(alpha_tested);
    void* slices[1] = {const_cast<u32*>(texels)};
    astcenc_image image{w, h, 1, ASTCENC_TYPE_U8, slices};
    const size_t at = out.size(), n = astc_level_bytes(w, h);
    out.resize(at + n);
    const astcenc_error e = astcenc_compress_image(c, &image, &kAsIs, out.data() + at, n, 0);
    astcenc_compress_reset(c);
    if (e != ASTCENC_SUCCESS) throw std::runtime_error(std::string("ASTC: ") + astcenc_get_error_string(e));
}

} // namespace

PictureBlocks astc_blocks(const ac::Picture& p, float alpha_test) {
    PictureBlocks b;
    if (p.width == 0 || p.height == 0 || p.rgba.size() < size_t(p.width) * p.height) return b;
    b.width = p.width, b.height = p.height, b.levels = 1;
    encode(p.rgba.data(), p.width, p.height, b.data, alpha_test >= 0);
    // The cover kept for a threshold a little over the alpha test's: the smaller levels' texels lifted to just over it
    // stay over it through the blocks' few levels of error (each level's texels a few more over it than the renderer
    // would make them).
    const float kept = alpha_test < 0 ? -1.0f : std::min(1.0f, alpha_test + kCoverMargin);
    gt3r::render::for_each_mip(p.rgba.data(), p.width, p.height, kept, [&](u32, u32 w, u32 h, const u32* texels) {
        encode(texels, w, h, b.data, alpha_test >= 0);
        ++b.levels;
    });
    return b;
}

ac::Picture astc_picture(const u8* blocks, size_t size, u32 w, u32 h) {
    if (w == 0 || h == 0 || size < astc_level_bytes(w, h)) throw FormatError("ASTC blocks cut short");
    astcenc_context* c = codec();
    ac::Picture p;
    p.width = w, p.height = h;
    p.rgba.resize(size_t(w) * h);
    void* slices[1] = {p.rgba.data()};
    astcenc_image image{w, h, 1, ASTCENC_TYPE_U8, slices};
    const astcenc_error e = astcenc_decompress_image(c, blocks, astc_level_bytes(w, h), &image, &kAsIs, 0);
    astcenc_decompress_reset(c);
    if (e != ASTCENC_SUCCESS) throw FormatError(std::string("ASTC: ") + astcenc_get_error_string(e));
    return p;
}

} // namespace openac::stream
