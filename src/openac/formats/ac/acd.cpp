#include "openac/formats/ac/acd.h"

#include <array>
#include <cctype>

namespace openac::ac {

std::string acd_key(std::string_view folder) {
    std::string name;
    for (char c : folder) name += char(std::tolower(static_cast<unsigned char>(c)));
    const size_t n = name.size();
    auto at = [&](size_t i) -> s64 { return static_cast<unsigned char>(name[i]); };
    // Only each number's lowest 8 bits are kept: the ones made by adding and multiplying keep them when they wrap, so
    // those run on 64 bits unsigned; the ones that divide stay small and run signed.
    std::array<u64, 8> k{};
    for (size_t i = 0; i < n; ++i) k[0] += u64(at(i));
    for (size_t i = 0; i + 1 < n; i += 2) k[1] = k[1] * u64(at(i)) - u64(at(i + 1));
    s64 third = 0;
    for (size_t i = 1; i + 3 < n; i += 3) third = third * at(i) / (at(i + 1) + 27) - (27 + at(i - 1));
    k[2] = u64(third);
    k[3] = 131;
    for (size_t i = 1; i < n; ++i) k[3] -= u64(at(i));
    k[4] = 66;
    for (size_t i = 1; i + 4 < n; i += 4) k[4] = k[4] * u64(at(i) + 15) * u64(at(i - 1) + 15) + 22;
    k[5] = 101;
    for (size_t i = 0; i + 2 < n; i += 2) k[5] -= u64(at(i));
    s64 seventh = 171;
    for (size_t i = 0; i + 2 < n; i += 2)
        if (at(i)) seventh %= at(i);
    k[6] = u64(seventh);
    s64 eighth = 171;
    for (size_t i = 0; i + 1 < n; ++i)
        if (at(i)) eighth = eighth / at(i) + at(i + 1);
    k[7] = u64(eighth);
    std::string key;
    for (size_t i = 0; i < k.size(); ++i) key += (i ? "-" : "") + std::to_string(k[i] & 0xFF);
    return key;
}

std::map<std::string, std::string> read_acd(ByteSpan pack, std::string_view key) {
    if (key.empty()) throw FormatError("data pack: no key");
    size_t o = 0;
    // A later layout starts with -1111 and a word before the files.
    if (pack.size() >= 8 && s32(rd32(pack, 0)) == -1111) o = 8;
    std::map<std::string, std::string> files;
    while (o < pack.size()) {
        if (o + 4 > pack.size()) throw FormatError("data pack: cut short in a file's name");
        const u32 name_size = rd32(pack, o);
        o += 4;
        if (name_size > pack.size() - o) throw FormatError("data pack: cut short in a file's name");
        std::string name(reinterpret_cast<const char*>(pack.data() + o), name_size);
        o += name_size;
        if (o + 4 > pack.size()) throw FormatError("data pack: cut short in " + name);
        const u32 size = rd32(pack, o);
        o += 4;
        if (size > (pack.size() - o) / 4) throw FormatError("data pack: cut short in " + name);
        std::string data(size, '\0');
        for (u32 i = 0; i < size; ++i) data[i] = char(u8(pack[o + 4 * size_t(i)] - u8(key[i % key.size()])));
        o += 4 * size_t(size);
        files[name] = std::move(data);
    }
    return files;
}

Bytes write_acd(const std::map<std::string, std::string>& files, std::string_view key) {
    Bytes out;
    auto word = [&](u32 v) {
        for (int b = 0; b < 4; ++b) out.push_back(u8(v >> (8 * b)));
    };
    for (const auto& [name, data] : files) {
        word(u32(name.size()));
        out.insert(out.end(), name.begin(), name.end());
        word(u32(data.size()));
        for (size_t i = 0; i < data.size(); ++i) word(u8(u8(data[i]) + u8(key[i % key.size()])));
    }
    return out;
}

} // namespace openac::ac
