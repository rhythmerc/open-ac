#pragma once
// Assetto Corsa's base files put on the headset by hand: the open-ac folder's base/, in an install's layout
// (android/README.md "The game's files by hand"), copied into the app's storage, where a drive reads them.

#include <string>

namespace openac::transfer {

// The base/ folder beside the cars/ and tracks/ of `content` (a content folder in the open-ac folder: also beside that),
// when it holds every one of the base files (openac/base/game_folder.h); "" without one.
std::string base_folder_of(const std::string& content);

// The base files in `from` copied to `game`, which shows them only once all are there (and replaces what it had). False,
// and `error`, when one is missing or cannot be copied: `game` is then as it was.
bool copy_base_files(const std::string& from, const std::string& game, std::string& error);

} // namespace openac::transfer
