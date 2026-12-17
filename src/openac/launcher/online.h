#pragma once
// The launcher's session as a lobby's settings, and back (docs/LAUNCHER.md "Online"): the host's track, layout, mode,
// weather, time and traffic go in the lobby's summary on the service, and every guest's launcher shows them, locked, and
// drives with them (its own car kept), when its open-ac is the host's version ("ver"). The summary holds a few short
// fields (net::LobbySettings::extra: twelve at most, all of them taken).

#include "openac/launcher/session.h"
#include "openac/net/lobby.h"

#include <string>

namespace openac::launcher {

// The lobby's settings for `s`, hosted with `seats` players in all and named `name` (empty: the host's name).
net::LobbySettings lobby_settings_of(const Session& s, int seats, const std::string& name);

// `s` (a guest's) with the host's track, layout, mode and conditions from `settings`; its car, skin and folder kept.
// What the summary doesn't say is kept as it was.
void take_lobby_settings(Session& s, const net::LobbySettings& settings);

// The modes a lobby can have, in the launcher's words ("freeroam", "race") and the service's ("free_roam", "race").
std::string lobby_mode(const std::string& session_mode);
std::string session_mode(const std::string& lobby_mode);

} // namespace openac::launcher
