#pragma once
// The cars, tracks and weathers of an Assetto Corsa install's content folder, as the launcher shows them: names and
// figures from the game's ui files, and where its pictures are. docs/LAUNCHER.md.

#include <map>
#include <string>
#include <vector>

#include "openac/base/types.h"

namespace openac::launcher {

struct Car {
    std::string id; // its folder's name (content/cars/<id>)
    std::string name, brand;
    std::string kind;        // "Street", "Race"; another class as the file has it
    std::string group;       // the cars it races with: its first tag that starts with '#', in lower case ("gte-gt3"); "" none
    int bhp = 0, weight = 0; // weight in kg; 0: the file does not say
    std::string picture;     // its first skin's preview.jpg; may not exist
    // Steam's catalog (steam/service.h): not downloaded yet, its files' size, and the folder its ui files are in.
    bool here = true;
    u64 bytes = 0;
    std::string folder; // "" for the library's content/cars/<id>
};

struct Skin {
    std::string id, name;       // its folder's name; the name shown
    std::string picture, badge; // preview.jpg (the car in it) and livery.png (its colors); may not exist
};

struct Layout {
    std::string id;       // its folder's name; empty for a track of one layout
    std::string name;     // "GP", "Indy"; empty for a track of one layout
    int length = 0;       // m; 0: not said
    int boxes = 0;        // pit boxes; 0: not said
    std::string picture, outline; // preview.png (a photo) and outline.png (white on clear); may not exist
};

struct Track {
    std::string id, name, country;
    std::vector<Layout> layouts; // at least one
    bool here = true; // as a Car's
    u64 bytes = 0;
    std::string folder;
};

struct Weather {
    std::string id, name;
};

// The sky a weather is, for the launcher's rows: "fog", "clear" or "clouds", by the words in its folder's name and its
// own ("1_heavy_fog", "Mid Clear"); clouds for any other.
std::string weather_kind(const Weather& w);

struct Library {
    std::string content; // the folder holding cars/ and tracks/ (and weather/, unless read_library is given another)
    std::vector<Car> cars;         // by name
    std::vector<Track> tracks;     // by name
    std::vector<Weather> weathers; // by folder

    const Car* car(const std::string& id) const;
    const Track* track(const std::string& id) const;
    bool empty() const { return cars.empty() || tracks.empty(); }
    std::string car_folder(const std::string& id) const {
        const Car* c = car(id);
        return c && !c->folder.empty() ? c->folder : content + "/cars/" + id;
    }
    std::string track_folder(const std::string& id) const {
        const Track* t = track(id);
        return t && !t->folder.empty() ? t->folder : content + "/tracks/" + id;
    }
};

// What `content` holds, its weathers from `game_content`'s weather/ when that is given (the Quest's are in the app's
// storage, its cars and tracks in the open-ac folder). A car's or a track's folder without a model is left out, unless
// `models` is false (Steam's catalog: ui files and pictures alone).
Library read_library(const std::string& content, const std::string& game_content = "", bool models = true);
// The library and Steam's catalog as one: the catalog's cars and tracks the library lacks (by id, without case) added,
// not here, their folders the catalog's; `sizes` gives each one's size by key ("cars/<id>", "tracks/<id>").
Library with_catalog(const Library& library, const Library& catalog, const std::map<std::string, u64>& sizes);
// A car's ui_car.json (name, class, bhp...) and its first skin's picture, from its folder; `id` its id.
Car read_car(const std::string& folder, const std::string& id);
// A car's skins, by folder.
std::vector<Skin> car_skins(const std::string& car_folder);
std::vector<std::string> skin_ids(const std::string& car_folder); // their folders' names alone

// `folder` is an install, its content folder, or neither: its content folder, "" without cars and tracks in it.
std::string content_folder(const std::string& folder);
// How many cars and tracks read_library would find (their folders counted, not read).
void count_content(const std::string& content, int& cars, int& tracks);

// The game's install where Steam keeps it on this PC, in any of its libraries; "" when it is in none.
std::string find_install();
// The library folders a libraryfolders.vdf names.
std::vector<std::string> steam_libraries(const std::string& vdf);

// A track's name and its layouts', from the layouts' full names: "Brands Hatch - GP" and "Brands Hatch - Indy" are
// Brands Hatch's GP and Indy. A layout whose name is the track's own keeps it.
std::string shared_name(const std::vector<std::string>& names);
std::string layout_name(const std::string& full, const std::string& track);

} // namespace openac::launcher
