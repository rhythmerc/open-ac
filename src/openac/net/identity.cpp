#include "openac/net/identity.h"

#include "openac/base/user_data.h"
#include "openac/steam/net.h"

#include <cstring>
#include <fstream>
#include <sstream>

extern "C" {
#include "monocypher-ed25519.h"
#include "monocypher.h"
}

namespace openac::net {

namespace {

constexpr const char* kHeader = "open-ac identity 1";

void fill_public(Identity& id) {
    std::array<u8, 32> seed = id.seed; // (wiped by Monocypher)
    std::array<u8, 64> secret{};
    crypto_ed25519_key_pair(secret.data(), id.public_key.data(), seed.data());
    crypto_wipe(secret.data(), secret.size());
}

} // namespace

std::string identity_file() {
    const std::string folder = user_data_folder();
    return folder.empty() ? std::string() : folder + "/identity.key";
}

Identity make_identity() {
    Identity id;
    const Bytes r = steam::random_bytes(32);
    std::memcpy(id.seed.data(), r.data(), 32);
    fill_public(id);
    return id;
}

std::optional<Identity> load_identity(const std::string& file, std::string* error) {
    const auto fail = [&](const std::string& why) -> std::optional<Identity> {
        if (error) *error = why;
        return std::nullopt;
    };
    if (file.empty()) return fail("no folder for the player's own files");
    if (std::ifstream in(file, std::ios::binary); in) {
        std::string header, key;
        std::getline(in, header), std::getline(in, key);
        if (!header.empty() && header.back() == '\r') header.pop_back();
        if (!key.empty() && key.back() == '\r') key.pop_back();
        const Bytes seed = steam::base64_decode(key, true);
        if (header != kHeader || seed.size() != 32) return fail(file + " isn't an identity this open-ac can read");
        Identity id;
        std::memcpy(id.seed.data(), seed.data(), 32);
        fill_public(id);
        return id;
    }
    Identity id = make_identity();
    std::string b64 = steam::base64_encode(ByteSpan(id.seed.data(), id.seed.size()));
    for (char& c : b64) c = c == '+' ? '-' : c == '/' ? '_' : c;
    while (!b64.empty() && b64.back() == '=') b64.pop_back();
    if (!replace_user_file(file, std::string(kHeader) + "\n" + b64 + "\n")) return fail("couldn't write " + file);
    return id;
}

std::array<u8, 64> sign(const Identity& id, ByteSpan message) {
    std::array<u8, 32> seed = id.seed, pub{};
    std::array<u8, 64> secret{}, signature{};
    crypto_ed25519_key_pair(secret.data(), pub.data(), seed.data());
    crypto_ed25519_sign(signature.data(), secret.data(), message.data(), message.size());
    crypto_wipe(secret.data(), secret.size());
    return signature;
}

bool verify(const std::array<u8, 32>& public_key, const std::array<u8, 64>& signature, ByteSpan message) {
    return crypto_ed25519_check(signature.data(), public_key.data(), message.data(), message.size()) == 0;
}

std::string public_key_text(const Identity& id) {
    std::string b64 = steam::base64_encode(ByteSpan(id.public_key.data(), id.public_key.size()));
    for (char& c : b64) c = c == '+' ? '-' : c == '/' ? '_' : c;
    while (!b64.empty() && b64.back() == '=') b64.pop_back();
    return b64;
}

} // namespace openac::net
