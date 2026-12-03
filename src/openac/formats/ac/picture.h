#pragma once

// The pictures of Assetto Corsa's models and skins: DDS (DXT1, DXT3, DXT5, ATI1/BC4, ATI2/BC5 and uncompressed 32 and
// 24 bit), PNG, JPEG, TGA and BMP, decoded to RGBA. docs/formats/assetto_corsa.md "Pictures".

#include "openac/base/types.h"

#include <array>
#include <string>
#include <vector>

namespace openac::ac {

struct Picture {
    u32 width = 0, height = 0;
    std::vector<u32> rgba; // row-major, memory order R, G, B, A
};

// The picture's first (largest) level. Throws FormatError naming what it cannot read (a DDS format, a cut file).
Picture decode_picture(ByteSpan file);

// Halved (2 x 2 texels averaged) until neither side is over `most`.
Picture shrink_to(Picture p, u32 most);

// The mean color of the texels whose alpha is over half (0..1 each); all of them when none is.
std::array<float, 3> mean_color(const Picture& p);

} // namespace openac::ac
