#pragma once
// The game's own files a drive reads beside a car's and a track's folders: content/sfx (the common sound bank),
// content/fonts, content/weather and content/texture/clouds, system/ (surfaces.ini, assetto_corsa.ini) and cfg/
// (audio.ini), in an install's layout. On a PC they are in the install the car and the track came from; on the Quest
// in the app's own storage, its cars and tracks in the open-ac folder (android/README.md).

#include "base/file.h"

#include <string>
#include <vector>

namespace openac {

// The game's own files a drive cannot do without, as paths in an install: one set, "Assetto Corsa's base files" to
// the player, sent to the headset together (assetto_corsa.ini is not among them: the drive does without it).
inline const std::vector<std::string>& base_files() {
    static const std::vector<std::string> files{"system/data/surfaces.ini", "cfg/audio.ini", "content/sfx/common.bank",
                                                "content/sfx/GUIDs.txt", "content/fonts", "content/weather",
                                                "content/texture/clouds"};
    return files;
}

// Whether the install at `game` has every one of them.
inline bool has_base_files(const std::string& game) {
    if (game.empty()) return false;
    for (const std::string& f : base_files())
        if (!gt3r::host_path_exists(game + "/" + f)) return false;
    return true;
}

// The install's folder: `game` (`--game`) when given, else the one `car_or_track` is in (its folder's "../../..",
// content/cars/<name>), as text: a path in the headset's open-ac folder is a content:// URI.
inline std::string game_folder(const std::string& game, const std::string& car_or_track) {
    if (!game.empty()) return game;
    std::string f = car_or_track;
    while (f.size() > 1 && f.back() == '/') f.pop_back();
    return f + "/../../..";
}

} // namespace openac
