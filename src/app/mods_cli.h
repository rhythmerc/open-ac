#pragma once
// Mods installed from their archives, from the command line (docs/MODS.md):
//
//   open-ac --install-mod <archive> [--folder <dir>]   installed into the content folder
//   open-ac --install-mod <archive> --list              what it holds, nothing written
//
// --folder: an install or its content folder (the one with cars/ and tracks/); else the launcher's kept folder, else
// Steam's install.

namespace openac::app {

int mods_cli(int argc, char** argv);

} // namespace openac::app
