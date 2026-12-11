#include "openac/formats/zip.h"

#include "base/gzip.h"

#include <cstdint>
#include <exception>

namespace openac {

std::optional<std::vector<ZipEntry>> read_zip(const gt3r::Bytes& bytes) {
    const size_t size = bytes.size();
    auto u16_at = [&](size_t at) { return uint32_t(bytes[at]) | uint32_t(bytes[at + 1]) << 8; };
    auto u32_at = [&](size_t at) { return u16_at(at) | u16_at(at + 2) << 16; };

    // The end record (22 bytes and a comment of up to 64 KiB): signature PK\5\6, the entries at 10 (u16), the central
    // directory's offset at 16 (u32).
    if (size < 22) return std::nullopt;
    size_t end = size - 22;
    const size_t lowest = size > 22 + 65535 ? size - 22 - 65535 : 0;
    while (u32_at(end) != 0x06054b50) {
        if (end == lowest) return std::nullopt;
        --end;
    }
    const uint32_t count = u16_at(end + 10);
    size_t at = u32_at(end + 16);

    std::vector<ZipEntry> entries;
    for (uint32_t i = 0; i < count; ++i) {
        // A central record (46 bytes, then the name, the extra field, the comment): signature PK\1\2, the method at 10,
        // the packed and unpacked sizes at 20 and 24, the name's, extra's and comment's lengths at 28, 30, 32, the
        // local record's offset at 42.
        if (at + 46 > size || u32_at(at) != 0x02014b50) return std::nullopt;
        const uint32_t method = u16_at(at + 10), packed = u32_at(at + 20), unpacked = u32_at(at + 24);
        const uint32_t name_len = u16_at(at + 28), extra_len = u16_at(at + 30), comment_len = u16_at(at + 32);
        const size_t local = u32_at(at + 42);
        if (at + 46 + name_len > size) return std::nullopt;
        ZipEntry e;
        e.name.assign(reinterpret_cast<const char*>(&bytes[at + 46]), name_len);
        at += 46 + size_t(name_len) + extra_len + comment_len;
        if (!e.name.empty() && e.name.back() == '/') continue; // a folder

        // The local record (30 bytes, then its own name and extra field, then the data): its lengths at 26 and 28.
        if (local + 30 > size || u32_at(local) != 0x04034b50) return std::nullopt;
        const size_t data = local + 30 + u16_at(local + 26) + u16_at(local + 28);
        if (data + packed > size) return std::nullopt;
        const gt3r::ByteSpan span(&bytes[data], packed);
        if (method == 0) {
            if (packed != unpacked) return std::nullopt;
            e.data.assign(span.begin(), span.end());
        } else if (method == 8) {
            try {
                e.data = gt3r::inflate_raw(span, unpacked);
            } catch (const std::exception&) {
                return std::nullopt;
            }
            if (e.data.size() != unpacked) return std::nullopt;
        } else {
            return std::nullopt;
        }
        entries.push_back(std::move(e));
    }
    return entries;
}

} // namespace openac
