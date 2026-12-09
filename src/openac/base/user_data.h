#pragma once
// The player's own files: their HUD packages and layouts (docs/HUD.md). On the Quest, the app's storage
// (/sdcard/Android/data/org.openac.app/files); on a PC, SDL's folder for the app (~/.local/share/open-ac on Linux,
// %APPDATA%\open-ac on Windows), or OPENAC_DATA_DIR when that is set.

#include <string>
#include <string_view>

namespace openac {

// The folder, with no '/' at the end; "" when there is none.
std::string user_data_folder();

// `text` as the file `path`, in a new file put in the old one's place: on the Quest a file pushed over adb is the
// shell's and cannot be written by the app, but the folder can. False when it cannot be written.
bool replace_user_file(const std::string& path, std::string_view text);

} // namespace openac
