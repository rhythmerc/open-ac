#pragma once
// A picture prepared for the GPU ahead of time (docs/STREAMING.md "Pictures as the GPU holds them"): its mip chain, as
// the renderer makes it, each level ASTC 4x4 blocks (LDR, not sRGB: the renderer's pictures are UNORM).

#include "openac/base/types.h"
#include "openac/formats/ac/picture.h"

#include <vector>

namespace openac::stream {

struct PictureBlocks {
    u32 width = 0, height = 0, levels = 0;
    std::vector<u8> data; // each level's blocks, the largest first, down to 1 x 1
};

// Each level of `p`'s mip chain (gt3r::render::for_each_mip's, with its alpha test: -1 none) as ASTC 4x4. With an alpha
// test its alpha is weighed four times the colours, and the cover is kept for a threshold 8/255 higher, so the
// blocks' error leaves the texels lifted over it there. Safe from several threads at once (each its own encoder).
PictureBlocks astc_blocks(const ac::Picture& p, float alpha_test);

// The ASTC 4x4 blocks of a w x h level read back as texels. Throws FormatError when they cannot be.
ac::Picture astc_picture(const u8* blocks, size_t size, u32 w, u32 h);

// The bytes of a w x h level as ASTC 4x4 blocks.
inline size_t astc_level_bytes(u32 w, u32 h) { return size_t((w + 3) / 4) * ((h + 3) / 4) * 16; }

} // namespace openac::stream
