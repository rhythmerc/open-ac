#pragma once

#include <string>

namespace openac::app {

// Multiplayer (docs/MULTIPLAYER.md): a session hosted or joined before the drive is read, each player's car their own.
struct MultiplayerOptions {
    bool host = false;      // --host: through the lobby service, the code printed to give the others
    std::string join;       // --join <code>: the lobby's
    bool lobby = true;      // the host's through the lobby service (--no-lobby: on its port, for --connect)
    std::string lobby_url;  // --lobby-url (OPENAC_LOBBY_URL); empty: net::kLobbyUrl
    bool relay_only = false; // a guest's: through the lobby service's relay only, to try it (--relay)
    std::string connect;    // --connect <address>: a host's without a lobby ("host" or "host:port")
    int port = 47630;       // the host's (--port; net::kDefaultPort)
    int players = 2;        // the host's: how many in all, itself among them, before the drive starts (--players)
    std::string name;       // ours, as the others see it (--name); empty: the machine's user's
    double wait_s = 600;    // for them, or for the host
    bool on() const { return host || !connect.empty() || !join.empty(); }
};

} // namespace openac::app
