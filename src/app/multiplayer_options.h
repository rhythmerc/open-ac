#pragma once

#include <string>

namespace openac::app {

// Multiplayer (docs/MULTIPLAYER.md): a session hosted or joined before the drive is read, each player's car their own.
struct MultiplayerOptions {
    bool host = false;      // --host
    std::string connect;    // --connect <address>: the host's ("host" or "host:port")
    int port = 47630;       // the host's (--port; net::kDefaultPort)
    int players = 2;        // the host's: how many in all, itself among them, before the drive starts (--players)
    std::string name;       // ours, as the others see it (--name); empty: the machine's user's
    double wait_s = 600;    // for them, or for the host
    bool on() const { return host || !connect.empty(); }
};

} // namespace openac::app
