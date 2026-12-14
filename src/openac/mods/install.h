#pragma once
// Mods installed from their archives into the player's content folder (the one with cars/ and tracks/): what an archive
// holds found by its folders, however it is packed (a content/ tree, cars/ or tracks/, the car's or track's folder
// alone, any of them under a folder of the release's own; several at once; archives within it), each put in its place.
// docs/MODS.md.

#include "openac/mods/mod_archive.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace openac::mods {

struct Found {
    enum class Kind { Car, Track, Skin };
    Kind kind = Kind::Car;
    std::string id;   // its folder's name: in cars/ or tracks/, or a skin's in its car's skins/
    std::string car;  // a skin's car (its folder's name)
    std::string root; // its folder in the archive
    uint64_t bytes = 0;
};

struct Contents {
    std::vector<Found> found;
    std::vector<std::string> archives; // archives within it, not in anything found (installed in turn)
    std::vector<std::string> left;     // the top-most folders and files of what is not installed (readmes, CSP's
                                       // extension/, apps, ...)
};

// What the archive's files hold. A car: a folder with `data.acd` or a `data/` of .ini files, and a .kn5 model. A track: a
// folder with a .kn5 or a `models*.ini`, and `ui/ui_track.json` (or a layout's `ui/<layout>/ui_track.json`) or
// `data/surfaces.ini` (or a layout's). A skin: a folder in a car's `skins/` where no car of the archive holds it. What
// is inside something found is its own.
Contents find_contents(const std::vector<ArchiveFile>& files);

struct Installed {
    std::vector<std::string> added, updated; // "cars/<id>", "tracks/<id>", "cars/<car>/skins/<id>"
    std::vector<std::string> skipped;        // with why ("cars/x/skins/y: no such car")
    std::vector<std::string> left;           // what the archives held that is not installed
};

// Installs what `archive` holds into `content` (the folder with cars/ and tracks/, made when missing): each car, track and skin written
// into its folder there over what was there (files of the same name replaced, others kept); archives within it in turn
// (taken out into `scratch`, a folder of the app's own, then removed). `progress`: the bytes written so far of
// `total`. False, and `error` why, when it cannot be read or written; what was written stays. Once `stop` is set it
// ends between two pieces of a file, that file removed ("stopped").
bool install_archive(const std::string& archive, const std::string& content, const std::string& scratch, Installed& out, std::string& error,
                     const std::function<void(uint64_t written, uint64_t total)>& progress = {}, const std::atomic<bool>* stop = nullptr);

} // namespace openac::mods
