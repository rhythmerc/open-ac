#pragma once
// A Steam depot's files as its manifest lists them, and the chunks they are made of (docs/STEAM.md): a manifest, as a
// content server sends it, is a zip of one file holding its sections (the file list, its metadata, a signature); a
// chunk is AES-256 encrypted with the depot's key, then compressed (LZMA in Valve's "VZa" wrapper, or a zip).

#include <array>
#include <string>
#include <vector>

#include "openac/base/types.h"

namespace openac::steam {

using Sha1 = std::array<u8, 20>;

struct ChunkRef {
    Sha1 sha{}; // of the chunk's plain bytes: its id on the content servers
    u32 crc = 0;
    u64 offset = 0; // in the file
    u32 size = 0;
    u32 compressed_size = 0;
};

struct ManifestFile {
    std::string path; // '/' between folders
    u64 size = 0;
    u32 flags = 0;
    Sha1 sha{}; // of the whole file
    std::vector<ChunkRef> chunks;
    bool is_folder() const { return flags & 64; }
};

struct Manifest {
    u32 depot = 0;
    u64 id = 0;
    u64 original_size = 0;
    std::vector<ManifestFile> files;
};

// A manifest as a content server sends it (zipped or not); its file names decrypted with `depot_key` when encrypted.
// Throws FormatError when it is not one, or its names are encrypted and no key (32 bytes) is given.
Manifest read_manifest(ByteSpan data, ByteSpan depot_key);

// A chunk's plain bytes from what a content server sent: decrypted, uncompressed and checked against `ref` (its size
// and SHA-1). Throws FormatError when any of that fails.
Bytes read_chunk(ByteSpan data, ByteSpan depot_key, const ChunkRef& ref);

// AES-256: Steam's symmetric form (the IV encrypted in ECB as the first 16 bytes, then CBC with PKCS#7 padding).
Bytes decrypt_symmetric(ByteSpan data, ByteSpan key);
Bytes encrypt_symmetric(ByteSpan data, ByteSpan key, ByteSpan iv); // for tests

Sha1 sha1(ByteSpan data);
std::string hex(ByteSpan data);

} // namespace openac::steam
