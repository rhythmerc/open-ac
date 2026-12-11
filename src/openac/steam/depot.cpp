#include "openac/steam/depot.h"

#include <cstring>

#include <LzmaDec.h>
#include <mbedtls/aes.h>
#include <mbedtls/sha1.h>
#include <zlib.h>

#include "base/gzip.h"
#include "openac/steam/net.h"
#include "openac/steam/protobuf.h"

namespace openac::steam {

Sha1 sha1(ByteSpan data) {
    Sha1 out;
    mbedtls_sha1(data.data(), data.size(), out.data());
    return out;
}

std::string hex(ByteSpan data) {
    static const char* digits = "0123456789abcdef";
    std::string s;
    for (u8 b : data) {
        s.push_back(digits[b >> 4]);
        s.push_back(digits[b & 15]);
    }
    return s;
}

Bytes decrypt_symmetric(ByteSpan data, ByteSpan key) {
    if (key.size() != 32) throw FormatError("steam: a depot key is 32 bytes");
    if (data.size() < 32 || data.size() % 16) throw FormatError("steam: encrypted data of an odd size");
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_dec(&aes, key.data(), 256);
    u8 iv[16];
    mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_DECRYPT, data.data(), iv);
    Bytes out(data.size() - 16);
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, out.size(), iv, data.data() + 16, out.data());
    mbedtls_aes_free(&aes);
    const u8 pad = out.empty() ? 0 : out.back();
    if (pad == 0 || pad > 16 || pad > out.size()) throw FormatError("steam: decryption failed (wrong key?)");
    for (size_t i = out.size() - pad; i < out.size(); ++i)
        if (out[i] != pad) throw FormatError("steam: decryption failed (wrong key?)");
    out.resize(out.size() - pad);
    return out;
}

Bytes encrypt_symmetric(ByteSpan data, ByteSpan key, ByteSpan iv) {
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, key.data(), 256);
    Bytes out(16);
    mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, iv.data(), out.data());
    Bytes padded(data.begin(), data.end());
    const u8 pad = u8(16 - data.size() % 16);
    padded.insert(padded.end(), pad, pad);
    u8 chain[16];
    std::memcpy(chain, iv.data(), 16);
    out.resize(16 + padded.size());
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, padded.size(), chain, padded.data(), out.data() + 16);
    mbedtls_aes_free(&aes);
    return out;
}

namespace {

u32 le32(ByteSpan d, size_t at) {
    if (at + 4 > d.size()) throw FormatError("steam: data runs past the end");
    return rd32(d, at);
}
u16 le16(ByteSpan d, size_t at) {
    if (at + 2 > d.size()) throw FormatError("steam: data runs past the end");
    return u16(d[at] | d[at + 1] << 8);
}

// The first file of a zip, through its central directory (local headers may leave the sizes to a trailing record).
Bytes first_zip_file(ByteSpan z) {
    if (z.size() < 22) throw FormatError("zip: too short");
    size_t end = z.size() - 22;
    for (;; --end) {
        if (le32(z, end) == 0x06054b50) break;
        if (end == 0 || z.size() - end > 22 + 65535) throw FormatError("zip: no end of central directory");
    }
    const size_t central = le32(z, end + 16);
    if (le32(z, central) != 0x02014b50) throw FormatError("zip: no central directory");
    const u16 method = le16(z, central + 10);
    const u32 packed = le32(z, central + 20);
    const u32 size = le32(z, central + 24);
    const size_t local = le32(z, central + 42);
    if (le32(z, local) != 0x04034b50) throw FormatError("zip: no local header");
    const size_t data = local + 30 + le16(z, local + 26) + le16(z, local + 28);
    if (data + packed > z.size()) throw FormatError("zip: a file runs past the end");
    const ByteSpan bytes = z.subspan(data, packed);
    if (method == 0) return Bytes(bytes.begin(), bytes.end());
    if (method == 8) return gt3r::inflate_raw(bytes, size);
    throw FormatError("zip: compressed in a way not read here");
}

bool is_zip(ByteSpan d) { return d.size() >= 4 && le32(d, 0) == 0x04034b50; }

constexpr u32 kPayloadMagic = 0x71F617D0;
constexpr u32 kMetadataMagic = 0x1F4812BE;

void copy_sha(Sha1& out, ByteSpan b) {
    if (b.size() == 20) std::memcpy(out.data(), b.data(), 20);
}

} // namespace

Manifest read_manifest(ByteSpan data, ByteSpan depot_key) {
    Bytes unzipped;
    if (is_zip(data)) {
        unzipped = first_zip_file(data);
        data = unzipped;
    }
    ByteSpan payload, metadata;
    size_t at = 0;
    while (at + 8 <= data.size()) {
        const u32 magic = le32(data, at), n = le32(data, at + 4);
        if (at + 8 + n > data.size()) break; // the end marker has no length
        if (magic == kPayloadMagic) payload = data.subspan(at + 8, n);
        else if (magic == kMetadataMagic) metadata = data.subspan(at + 8, n);
        at += 8 + n;
    }
    if (payload.empty() || metadata.empty()) throw FormatError("steam: not a depot manifest");
    const pb::Message meta(metadata);
    Manifest m;
    m.depot = u32(meta.number(1));
    m.id = meta.number(2);
    m.original_size = meta.number(5);
    const bool encrypted = meta.number(4);
    if (encrypted && depot_key.size() != 32) throw FormatError("steam: the manifest's names need the depot's key");
    for (ByteSpan mapping : pb::Message(payload).all_bytes(1)) {
        const pb::Message fm(mapping);
        ManifestFile f;
        f.path = fm.string(1);
        if (encrypted) {
            const Bytes plain = decrypt_symmetric(base64_decode(f.path), depot_key);
            f.path.assign(reinterpret_cast<const char*>(plain.data()), plain.size());
        }
        while (!f.path.empty() && f.path.back() == '\0') f.path.pop_back();
        for (char& c : f.path)
            if (c == '\\') c = '/';
        f.size = fm.number(2);
        f.flags = u32(fm.number(3));
        copy_sha(f.sha, fm.bytes(5));
        for (ByteSpan chunk : fm.all_bytes(6)) {
            const pb::Message cm(chunk);
            ChunkRef c;
            copy_sha(c.sha, cm.bytes(1));
            c.crc = u32(cm.number(2));
            c.offset = cm.number(3);
            c.size = u32(cm.number(4));
            c.compressed_size = u32(cm.number(5));
            f.chunks.push_back(c);
        }
        m.files.push_back(std::move(f));
    }
    return m;
}

namespace {

void* lzma_alloc(ISzAllocPtr, size_t size) { return ::operator new(size, std::nothrow); }
void lzma_free(ISzAllocPtr, void* p) { ::operator delete(p); }

// Valve's LZMA wrapper: "VZa", 4 bytes, 5 bytes of LZMA properties, the stream, then the plain bytes' CRC-32 and
// size and "zv".
Bytes read_vz(ByteSpan d) {
    if (d.size() < 22 || d[0] != 'V' || d[1] != 'Z' || d[2] != 'a' || d[d.size() - 2] != 'z' || d[d.size() - 1] != 'v')
        throw FormatError("steam: not an LZMA chunk");
    const u32 crc = le32(d, d.size() - 10);
    const u32 size = le32(d, d.size() - 6);
    Bytes out(size);
    SizeT out_size = size;
    SizeT in_size = d.size() - 12 - 10;
    ELzmaStatus status;
    const ISzAlloc alloc = {lzma_alloc, lzma_free};
    const SRes r = LzmaDecode(out.data(), &out_size, d.data() + 12, &in_size, d.data() + 7, LZMA_PROPS_SIZE,
                              LZMA_FINISH_ANY, &status, &alloc);
    if (r != SZ_OK || out_size != size) throw FormatError("steam: an LZMA chunk did not decode");
    if (u32(crc32(0, out.data(), uInt(out.size()))) != crc) throw FormatError("steam: an LZMA chunk's CRC differs");
    return out;
}

} // namespace

Bytes read_chunk(ByteSpan data, ByteSpan depot_key, const ChunkRef& ref) {
    const Bytes plain = decrypt_symmetric(data, depot_key);
    Bytes out;
    if (plain.size() >= 3 && plain[0] == 'V' && plain[1] == 'Z' && plain[2] == 'a') out = read_vz(plain);
    else if (is_zip(plain)) out = first_zip_file(plain);
    else if (plain.size() >= 4 && plain[0] == 'V' && plain[1] == 'S' && plain[2] == 'Z')
        throw FormatError("steam: a zstd chunk (not read yet)");
    else throw FormatError("steam: a chunk compressed in a way not read here");
    if (out.size() != ref.size) throw FormatError("steam: a chunk's size differs from its manifest's");
    if (sha1(out) != ref.sha) throw FormatError("steam: a chunk's SHA-1 differs from its manifest's");
    return out;
}

} // namespace openac::steam
