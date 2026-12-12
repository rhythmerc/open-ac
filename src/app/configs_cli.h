#pragma once
// Custom Shaders Patch's configs, for a check from the command line (docs/CSP_CONFIGS.md):
//
//   open-ac --csp-configs check          is the copy the newest? (the set fetched when there is none)
//   open-ac --csp-configs update         brought to the newest
//   open-ac --csp-configs track <id>     a track's extras (the models its config names)
//
// --folder <dir>: another copy than the player's (<user data>/csp-configs).

namespace openac::app {

int configs_cli(int argc, char** argv);

} // namespace openac::app
