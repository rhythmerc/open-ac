#pragma once
// Mods installed from their archives into the player's content folder (the one with cars/ and tracks/): what an archive
// holds found by its folders, however it is packed (a content/ tree, cars/ or tracks/, the car's or track's folder
// alone, any of them under a folder of the release's own; several at once; archives within it), each put in its place.
// Traffic lanes for a track (a package, lane files, the traffic planner's traffic.json) go into the player's traffic
// folder, `traffic/<track>[/<layout>]`, never into the track's. docs/MODS.md.

#include "openac/formats/traffic_lanes.h"
#include "openac/mods/mod_archive.h"

#include <optional>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace openac::mods {

struct Found {
    enum class Kind { Car, Track, Skin, Traffic };
    Kind kind = Kind::Car;
    std::string id;   // its folder's name: in cars/ or tracks/, or a skin's in its car's skins/
    std::string car;  // a skin's car (its folder's name)
    std::string root; // its folder in the archive
    uint64_t bytes = 0;
    // Traffic: its own files (a fast_lane.aip; fast_lane*.ai and their config.yml; a traffic.json), the rest of its
    // folder left (a surfaces.ini made for CSP's scripts, a server's settings); and what the folders round them say: a
    // track (a `tracks/<id>` above them) and a layout (the folder they are in, or the one above its `data` or `ai`).
    TrafficLanes::Kind lanes = TrafficLanes::Kind::package;
    std::vector<std::string> files;
    std::string track_hint, layout_hint;
};

struct Contents {
    std::vector<Found> found;
    std::vector<std::string> archives; // archives within it, not in anything found (installed in turn)
    std::vector<std::string> left;     // the top-most folders and files of what is not installed (readmes, CSP's
                                       // extension/, apps, ...)
};

// What the archive's files hold. A car: a folder with `data.acd` or `data/car.ini`, and a .kn5 model. A track: a
// folder with a .kn5 or a `models*.ini`, and `ui/ui_track.json` (or a layout's `ui/<layout>/ui_track.json`) or
// `data/surfaces.ini` (or a layout's). A skin: a folder in a car's `skins/` where no car of the archive holds it. What
// is inside something found is its own. Traffic, outside all of those: a `fast_lane.aip`, a folder's `fast_lane*.ai`
// (with its config.yml), a `traffic.json`; the archive itself when it is a package (its top a folder of lane files).
Contents find_contents(const std::vector<ArchiveFile>& files);

// Where traffic lanes go: a track (its folder's name) and a layout ("": every layout of it). The track the lanes name
// (a package's config.yml: a server takes a package for that track alone), else `track_hint`; then its layout named
// `layout_hint`, if it has one so named. Without either: the installed tracks' layouts whose maps have the lanes on
// their roads (data/map.ini and map.png: 3 in 4 of their points on the road it draws): the one named `layout_hint`,
// else the only one, else the track when they are all one track's. None, and `error` why, when no installed track could be meant, or more than one.
struct TrafficTarget {
    std::string track, layout;
    bool installed = false; // the track is in content/tracks (lanes may come before their track)
};
std::optional<TrafficTarget> place_traffic(const std::string& content, const TrafficLanes& lanes, const std::string& track_hint,
                                           const std::string& layout_hint, std::string& error);

struct Installed {
    std::vector<std::string> added, updated; // "cars/<id>", "tracks/<id>", "cars/<car>/skins/<id>",
                                             // "traffic/<track>[/<layout>]"
    std::vector<std::string> skipped;        // with why ("cars/x/skins/y: no such car")
    std::vector<std::string> left;           // what the archives held that is not installed
};

// Installs what `archive` holds into `content` (the folder with cars/ and tracks/, made when missing): each car, track and skin written
// into its folder there over what was there (files of the same name replaced, others kept); archives within it in turn
// (taken out into `scratch`, a folder of the app's own, then removed). `progress`: the bytes written so far of
// `total`. False, and `error` why, when it cannot be read or written; what was written stays. Once `stop` is set it
// ends between two pieces of a file, that file removed ("stopped").
// `traffic_for`: the track (its folder's name) traffic lanes go to, whatever they or their folders say.
bool install_archive(const std::string& archive, const std::string& content, const std::string& scratch, Installed& out, std::string& error,
                     const std::function<void(uint64_t written, uint64_t total)>& progress = {}, const std::atomic<bool>* stop = nullptr,
                     const std::string& traffic_for = {});

} // namespace openac::mods
