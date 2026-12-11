#pragma once
// Files fetched from Steam's content servers (docs/STEAM.md "Downloads"): each file's chunks on several connections at
// once, decrypted, uncompressed and checked, and written in order as they arrive, so no file is ever held whole (a
// track's model can be larger than the headset would give the app).

#include <atomic>
#include <string>
#include <vector>

#include "openac/base/types.h"
#include "openac/steam/client.h"
#include "openac/steam/depot.h"

namespace openac::steam {

struct FetchFile {
    const ManifestFile* file = nullptr;
    const Bytes* key = nullptr; // its depot's
    u32 depot = 0;
    std::string to; // where it goes: a host path (base/file.h), also a picked folder's on Android
};

struct FetchProgress {
    std::atomic<u64> done{0}; // bytes written
    std::atomic<u64> wire{0}; // bytes downloaded
};

// Every file, on `threads` connections; the folders above each made. False, with `error` set, on the first failure (a
// chunk no server gives whole, a file that cannot be written), or once `stop` is set; what was written stays.
bool fetch_files(const std::vector<Client::ContentServer>& servers, const std::vector<FetchFile>& files, FetchProgress& progress,
                 const std::atomic<bool>& stop, std::string& error, int threads = 8);

} // namespace openac::steam
