#pragma once
// The launcher's lobby on the command line (docs/MULTIPLAYER.md "The launcher's lobby"), until the launcher has screens
// for it: `--lobby-wait` beside --host or --join waits in a lobby before the drive is read, as the launcher will.
//
//   open-ac --track <t> --car <c> --host --lobby-wait [--players <n>] [--start-with <n>]
//       opens the lobby (its code printed), shows the players as they join, and starts it once --start-with of them are
//       in, itself counted (--players, the most, by default); then the drive takes the lobby over
//   open-ac --track <t> --car <c> --join <code> --lobby-wait
//       joins it, shows the players, and drives once the host starts (at once when it already has: free roam)
//
// Both stop the lobby's calls and hand it to the drive, as the launcher hands it to the drive's process.

#include "multiplayer_options.h"

#include <string>

namespace openac::app {

// False, said why, when the lobby couldn't be opened or joined, or closed while waiting. `track`, `layout`: folders'
// names (the host's are the lobby's; a guest's are checked against them).
bool wait_in_lobby(MultiplayerOptions& multiplayer, const std::string& track, const std::string& layout, bool race);

} // namespace openac::app
