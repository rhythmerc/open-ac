// Steam's formats (openac/steam): protobuf fields, KeyValues, a depot manifest and chunks, all made here.

#include "test_framework.h"

#include "base/gzip.h"
#include "openac/steam/client.h"
#include "openac/steam/depot.h"
#include "openac/steam/game.h"
#include "openac/steam/keyvalues.h"
#include "openac/steam/net.h"
#include "openac/steam/protobuf.h"

#include <zlib.h>

#include <cstring>

using namespace openac;
using namespace openac::steam;

namespace {

Bytes bytes_of(std::string_view s) { return Bytes(s.begin(), s.end()); }

void put32(Bytes& b, u32 v) {
    for (int i = 0; i < 4; ++i) b.push_back(u8(v >> (8 * i)));
}
void put16(Bytes& b, u16 v) {
    b.push_back(u8(v));
    b.push_back(u8(v >> 8));
}

// A zip of one file, deflated, as a content server sends a manifest.
Bytes zip_of(ByteSpan file) {
    const Bytes z = gt3r::deflate_zlib(file);
    const ByteSpan raw = ByteSpan(z).subspan(2, z.size() - 6); // no zlib header or Adler-32
    const u32 crc = u32(crc32(0, file.data(), uInt(file.size())));
    Bytes out;
    put32(out, 0x04034b50);
    put16(out, 20), put16(out, 0), put16(out, 8), put16(out, 0), put16(out, 0);
    put32(out, crc), put32(out, u32(raw.size())), put32(out, u32(file.size()));
    put16(out, 1), put16(out, 0);
    out.push_back('z');
    out.insert(out.end(), raw.begin(), raw.end());
    const u32 central = u32(out.size());
    put32(out, 0x02014b50);
    put16(out, 20), put16(out, 20), put16(out, 0), put16(out, 8), put16(out, 0), put16(out, 0);
    put32(out, crc), put32(out, u32(raw.size())), put32(out, u32(file.size()));
    put16(out, 1), put16(out, 0), put16(out, 0), put16(out, 0), put16(out, 0);
    put32(out, 0), put32(out, 0);
    out.push_back('z');
    const u32 central_size = u32(out.size()) - central;
    put32(out, 0x06054b50);
    put16(out, 0), put16(out, 0), put16(out, 1), put16(out, 1);
    put32(out, central_size), put32(out, central);
    put16(out, 0);
    return out;
}

Bytes key32() {
    Bytes k(32);
    for (size_t i = 0; i < 32; ++i) k[i] = u8(i * 7 + 3);
    return k;
}
Bytes iv16() {
    Bytes v(16);
    for (size_t i = 0; i < 16; ++i) v[i] = u8(200 - i);
    return v;
}

} // namespace

TEST(steam_protobuf_round_trip) {
    pb::Writer inner;
    inner.string(1, "open-ac");
    pb::Writer w;
    w.varint(1, 65580);
    w.int32(2, -203);
    w.fixed64(3, 76561197960265728ull);
    w.fixed32(4, 0x3f800000); // 1.0f
    w.message(5, inner);
    w.varint(6, 7);
    w.varint(6, 9);
    const pb::Message m(w.data());
    CHECK(m.number(1) == 65580);
    CHECK(m.int32(2) == -203);
    CHECK(m.number(3) == 76561197960265728ull);
    CHECK(m.float32(4) == 1.0f);
    CHECK(m.message(5).string(1) == "open-ac");
    CHECK(m.number(6) == 9); // the last of a repeat
    CHECK(m.all_numbers(6) == std::vector<u64>({7, 9}));
    CHECK(!m.has(7));
    CHECK(m.number(7, 42) == 42);
    const Bytes cut(w.data().begin(), w.data().end() - 3);
    bool threw = false;
    try {
        pb::Message bad(cut);
    } catch (const FormatError&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(steam_text_keyvalues) {
    const KeyValue kv = parse_text_keyvalues(R"("appinfo"
{
    "appid"  "10"
    // a comment
    "depots"
    {
        "11" { "name" "Base \"content\"" "manifests" { "public" { "gid" "123" "size" "456" } } }
        "12" { "manifests" { "public" "789" } "dlcappid" "13" }
        "branches" { "public" { "buildid" "1" } }
    }
    "config" { "oslist" "windows" [$WIN32] }
})");
    CHECK(kv.get("appinfo/appid") == "10");
    CHECK(kv.get("APPINFO/Depots/11/name") == "Base \"content\""); // keys without case
    CHECK(kv.get("appinfo/depots/11/manifests/public/gid") == "123");
    CHECK(kv.get("appinfo/depots/12/manifests/public") == "789");
    CHECK(kv.get("appinfo/depots/12/dlcappid") == "13");
    CHECK(kv.get("appinfo/config/oslist") == "windows");
    CHECK(kv.at("appinfo/depots")->children.size() == 3);
    CHECK(kv.get("appinfo/nothing", "none") == "none");
}

TEST(steam_binary_keyvalues) {
    Bytes b;
    auto name = [&](std::string_view n) {
        b.insert(b.end(), n.begin(), n.end());
        b.push_back(0);
    };
    b.push_back(0), name("1000");
    b.push_back(2), name("packageid"), put32(b, 1000);
    b.push_back(1), name("name"), name("A package");
    b.push_back(0), name("depotids");
    b.push_back(2), name("0"), put32(b, 244211);
    b.push_back(2), name("1"), put32(b, 347990);
    b.push_back(8);
    b.push_back(7), name("big"), put32(b, 1), put32(b, 1);
    b.push_back(8);
    b.push_back(8);
    const KeyValue kv = parse_binary_keyvalues(b);
    CHECK(kv.get("1000/packageid") == "1000");
    CHECK(kv.get("1000/name") == "A package");
    CHECK(kv.at("1000/depotids")->children.size() == 2);
    CHECK(kv.get("1000/depotids/1") == "347990");
    CHECK(kv.get("1000/big") == "4294967297");
}

TEST(steam_symmetric_crypto) {
    const Bytes plain = bytes_of("content/cars/zeta/zeta.kn5");
    const Bytes sealed = encrypt_symmetric(plain, key32(), iv16());
    CHECK(sealed.size() == 16 + 32);
    CHECK(decrypt_symmetric(sealed, key32()) == plain);
    Bytes wrong = key32();
    wrong[0] ^= 1;
    bool threw = false;
    try {
        decrypt_symmetric(sealed, wrong); // padding that does not hold up
    } catch (const FormatError&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(steam_manifest_with_encrypted_names) {
    // Two files and a folder; names encrypted and base64'd as Steam has them, '\' between folders.
    const Bytes body = bytes_of("zeta's model");
    pb::Writer chunk;
    const Sha1 sha = sha1(body);
    chunk.bytes(1, ByteSpan(sha.data(), 20));
    chunk.fixed32(2, 1234);
    chunk.varint(3, 0);
    chunk.varint(4, body.size());
    chunk.varint(5, 99);
    auto name = [&](std::string_view n) {
        Bytes with_null = bytes_of(n);
        with_null.push_back(0);
        return base64_encode(encrypt_symmetric(with_null, key32(), iv16()));
    };
    pb::Writer file;
    file.string(1, name("content\\cars\\zeta\\zeta.kn5"));
    file.varint(2, body.size());
    file.varint(3, 0);
    file.bytes(5, ByteSpan(sha.data(), 20));
    file.message(6, chunk);
    pb::Writer folder;
    folder.string(1, name("content\\cars\\zeta"));
    folder.varint(3, 64);
    pb::Writer payload;
    payload.message(1, file);
    payload.message(1, folder);
    pb::Writer meta;
    meta.varint(1, 244211);
    meta.varint(2, 4950336537810395690ull);
    meta.boolean(4, true);
    meta.varint(5, body.size());
    Bytes manifest;
    put32(manifest, 0x71F617D0), put32(manifest, u32(payload.data().size()));
    manifest.insert(manifest.end(), payload.data().begin(), payload.data().end());
    put32(manifest, 0x1F4812BE), put32(manifest, u32(meta.data().size()));
    manifest.insert(manifest.end(), meta.data().begin(), meta.data().end());
    put32(manifest, 0x1B81B817), put32(manifest, 0);
    put32(manifest, 0x32C415AB);

    const Manifest m = read_manifest(zip_of(manifest), key32());
    CHECK(m.depot == 244211);
    CHECK(m.id == 4950336537810395690ull);
    CHECK(m.files.size() == 2);
    CHECK(m.files[0].path == "content/cars/zeta/zeta.kn5");
    CHECK(m.files[0].size == body.size());
    CHECK(m.files[0].sha == sha);
    CHECK(m.files[0].chunks.size() == 1);
    CHECK(m.files[0].chunks[0].size == body.size());
    CHECK(m.files[0].chunks[0].compressed_size == 99);
    CHECK(m.files[1].is_folder());
    CHECK(m.files[1].path == "content/cars/zeta");
    bool threw = false;
    try {
        read_manifest(manifest, {}); // encrypted names, no key
    } catch (const FormatError&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(steam_lzma_chunk) {
    // "open-ac test chunk, " 40 times, LZMA-compressed (lc 3, lp 0, pb 2, a 64 KiB dictionary), in Valve's wrapper.
    std::string text;
    for (int i = 0; i < 40; ++i) text += "open-ac test chunk, ";
    const Bytes plain = bytes_of(text);
    const u8 props[5] = {0x5d, 0x00, 0x00, 0x01, 0x00};
    const u8 stream[] = {0x00, 0x37, 0x9c, 0x08, 0xce, 0x8d, 0xf0, 0xb4, 0x5a, 0xb3, 0x0a, 0xed, 0x09,
                         0x43, 0x3d, 0x45, 0x05, 0xb5, 0x4c, 0xd9, 0x37, 0x7d, 0x8e, 0xa8, 0xb8, 0xd3,
                         0x5f, 0x9f, 0x66, 0x3c, 0xa1, 0xff, 0xff, 0xfc, 0xf6, 0xa0, 0x00};
    Bytes vz = bytes_of("VZa");
    put32(vz, 0);
    vz.insert(vz.end(), props, props + 5);
    vz.insert(vz.end(), stream, stream + sizeof stream);
    put32(vz, u32(crc32(0, plain.data(), uInt(plain.size()))));
    put32(vz, u32(plain.size()));
    vz.push_back('z');
    vz.push_back('v');
    ChunkRef ref;
    ref.sha = sha1(plain);
    ref.size = u32(plain.size());
    CHECK(read_chunk(encrypt_symmetric(vz, key32(), iv16()), key32(), ref) == plain);

    ChunkRef other = ref; // a chunk that is not the one the manifest names
    other.sha[0] ^= 1;
    bool threw = false;
    try {
        read_chunk(encrypt_symmetric(vz, key32(), iv16()), key32(), other);
    } catch (const FormatError&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(steam_zipped_chunk) {
    const Bytes plain = bytes_of("a chunk zipped instead, as older depots have them");
    ChunkRef ref;
    ref.sha = sha1(plain);
    ref.size = u32(plain.size());
    CHECK(read_chunk(encrypt_symmetric(zip_of(plain), key32(), iv16()), key32(), ref) == plain);
}

TEST(steam_token_claims) {
    // A JWT's middle part: {"sub":"76561197960265729","exp":1800000000}, base64url without padding.
    const std::string claims = R"({"sub":"76561197960265729","exp":1800000000})";
    std::string b64 = base64_encode(bytes_of(claims));
    for (char& c : b64) c = c == '+' ? '-' : c == '/' ? '_' : c;
    while (!b64.empty() && b64.back() == '=') b64.pop_back();
    const std::string token = "eyJhbGciOiJFZERTQSJ9." + b64 + ".c2lnbmF0dXJl";
    CHECK(token_steam_id(token) == 76561197960265729ull);
    CHECK(token_expiry(token) == 1800000000);
    CHECK(token_steam_id("not a token") == 0);
}

namespace {

Manifest manifest_of(u32 depot, std::vector<std::pair<std::string, u64>> files) {
    Manifest m;
    m.depot = depot;
    for (const auto& [path, size] : files) {
        ManifestFile f;
        f.path = path, f.size = size;
        m.files.push_back(f);
    }
    return m;
}

const CatalogItem* catalog_item(const Catalog& c, const std::string& key) {
    const auto it = c.items.find(key);
    return it == c.items.end() ? nullptr : &it->second;
}

} // namespace

TEST(steam_catalog) {
    // The game's depot: a car whole, a DLC car's card alone, a track with two layouts, the base files.
    std::vector<Manifest> m;
    m.push_back(manifest_of(1, {{"content/cars/abarth500/abarth500.kn5", 100},
                                {"content/cars/abarth500/ui/ui_car.json", 2},
                                {"content/cars/abarth500/skins/red/preview.jpg", 5},
                                {"content/cars/abarth500/skins/blue/preview.jpg", 6},
                                {"content/cars/abarth500/skins/blue/livery.png", 1},
                                {"content/cars/ks_dlc_car/ui/dlc_ui_car.json", 3},
                                {"content/cars/ks_dlc_car/ui/badge.png", 4},
                                {"content/tracks/ring/ring.kn5", 1000},
                                {"content/tracks/ring/gp/data/surfaces.ini", 7},
                                {"content/tracks/ring/short/data/surfaces.ini", 7},
                                {"content/tracks/ring/ui/gp/ui_track.json", 1},
                                {"content/tracks/ring/ui/gp/preview.png", 9},
                                {"content/tracks/ring/ui/short/outline.png", 8},
                                {"system/data/surfaces.ini", 11},
                                {"content/fonts/a.txt", 12},
                                {"content/fontsx/not.txt", 13}}));
    // A DLC's depot: the DLC car whole, its card again (the DLC's own wins), in another case.
    m.push_back(manifest_of(2, {{"content/cars/ks_dlc_car/ks_dlc_car.kn5", 200}, {"content/cars/KS_DLC_CAR/ui/badge.png", 40}}));
    const Catalog c = make_catalog(std::move(m), 1, 2);
    CHECK(c.items.size() == 3);
    const CatalogItem* car = catalog_item(c, "cars/abarth500");
    CHECK(car && car->car && car->id == "abarth500" && car->bytes == 114 && car->files.size() == 5);
    const CatalogItem* dlc = catalog_item(c, "cars/ks_dlc_car");
    CHECK(dlc && dlc->bytes == 3 + 40 + 200); // the badge once, the DLC's
    const CatalogItem* ring = catalog_item(c, "tracks/ring");
    CHECK(ring && !ring->car);
    CHECK(layout_folders(*ring) == std::vector<std::string>({"gp", "short"}));
    CHECK(c.base_files.size() == 2 && c.base_bytes == 23); // not content/fontsx
    CHECK(c.dlc_owned == 1 && c.dlc_total == 2);

    // What the launcher shows a car by: its ui file, its first skin by name (blue).
    std::vector<std::string> shown;
    for (const FileRef* r : show_files(*car)) shown.push_back(path_in_item(r->file->path));
    std::sort(shown.begin(), shown.end());
    CHECK(shown == std::vector<std::string>({"skins/blue/livery.png", "skins/blue/preview.jpg", "ui/ui_car.json"}));
    shown.clear();
    for (const FileRef* r : show_files(*ring)) shown.push_back(path_in_item(r->file->path));
    std::sort(shown.begin(), shown.end());
    CHECK(shown == std::vector<std::string>({"ui/gp/preview.png", "ui/gp/ui_track.json", "ui/short/outline.png"}));

    CHECK(item_key("content/tracks/ring/ui/gp/preview.png") == "tracks/ring");
    CHECK(item_key("content/cars/") == "");
    CHECK(item_key("system/data/surfaces.ini") == "");
    CHECK(path_in_item("content/cars/abarth500/ui/ui_car.json") == "ui/ui_car.json");
}
