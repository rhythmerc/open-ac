#pragma once
// The player's own files: their HUD packages and layouts (docs/HUD.md). On the Quest, the app's storage
// (/sdcard/Android/data/org.openac.app/files); on a PC, SDL's folder for the app (~/.local/share/open-ac on Linux,
// %APPDATA%\open-ac on Windows), or OPENAC_DATA_DIR when that is set.

#include <string>

namespace openac {

// The folder, with no '/' at the end; "" when there is none.
std::string user_data_folder();

} // namespace openac
