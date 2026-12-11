#pragma once

// The files inside a zip archive (PKWARE's APPNOTE: the central directory at the end, each file stored or deflated).
// For packages that are zips by another name, such as a traffic server's `fast_lane.aip` (docs/formats/traffic.md).

#include "base/bytes.h"

#include <optional>
#include <string>
#include <vector>

namespace openac {

struct ZipEntry {
    std::string name; // as the archive spells it, folders included ('/')
    gt3r::Bytes data;
};

// Every file of the archive, in its central directory's order (folders left out). None when the bytes are not a zip
// this can read: no end record, an entry that runs past the end, or one packed other than stored or deflated.
std::optional<std::vector<ZipEntry>> read_zip(const gt3r::Bytes& bytes);

} // namespace openac
