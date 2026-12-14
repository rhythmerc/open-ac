#pragma once
// A mod's archive (zip, 7z, RAR 4 and 5; libarchive): its files listed, and taken out one by one as they come, never
// the whole archive held. The archive may be any host path SDL opens, a picked Android document (content://) too.
// docs/MODS.md.

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace openac::mods {

struct ArchiveFile {
    std::string path; // as the archive names it: '/' between folders, none at either end
    uint64_t size = 0;
};

// The archive's files (not its folders), in its order. None, and `error` why, when it cannot be read.
std::optional<std::vector<ArchiveFile>> list_archive(const std::string& archive, std::string& error);

// Takes out each file `to` names a place for ("" leaves it): its folders made, the file written whole. `progress` is
// told the bytes written so far after each piece. False, and `error` why, when the archive or a file cannot be read or
// written (what was written before stays).
bool extract_archive(const std::string& archive, const std::function<std::string(const std::string& path)>& to, std::string& error,
                     const std::function<void(uint64_t written)>& progress = {},
                     const std::atomic<bool>* stop = nullptr);

} // namespace openac::mods
