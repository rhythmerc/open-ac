#pragma once
// The install's identity for the lobby service (docs/MULTIPLAYER.md "Lobbies"): an Ed25519 key, made from the system's
// entropy the first time and kept in the player's own files. It signs the install in (the service's nonce), and its tag
// tells two players of the same name apart.

#include "openac/base/types.h"

#include <array>
#include <optional>
#include <string>

namespace openac::net {

struct Identity {
    std::array<u8, 32> seed{};       // the secret: the key pair is made from it
    std::array<u8, 32> public_key{};
};

// The file it is kept in: identity.key in the player's own files (openac/base/user_data.h).
std::string identity_file();
// The key in `file`, or a new one written there when there is none. None, with `error`, when one can be neither read
// nor written (a malformed file is never replaced: that would change who the player is).
std::optional<Identity> load_identity(const std::string& file, std::string* error = nullptr);
// A new key (tests).
Identity make_identity();

std::array<u8, 64> sign(const Identity& id, ByteSpan message);
bool verify(const std::array<u8, 32>& public_key, const std::array<u8, 64>& signature, ByteSpan message);
// The public key as base64url without padding, as the service takes it.
std::string public_key_text(const Identity& id);

} // namespace openac::net
