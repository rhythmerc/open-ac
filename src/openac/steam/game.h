#pragma once
// A game on Steam as an account has it (docs/STEAM.md): its depots, which the account owns, their manifests (kept in a
// folder once read), and from them the catalog: each car and track the owned depots hold whole, with its files and
// size, and the game's base files (openac/base/game_folder.h).

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "openac/base/types.h"
#include "openac/steam/client.h"
#include "openac/steam/depot.h"
#include "openac/steam/net.h"

namespace openac::steam {

inline constexpr u32 kAssettoCorsa = 244210;

struct Depot {
    u32 id = 0;
    std::string name;
    u64 manifest = 0; // the public branch's; 0: no files
    u64 size = 0;
    u32 dlc_app = 0; // the DLC it belongs to; 0: the game's own
    bool dlc_sold = true; // its DLC sold in Steam's store (not one given out, as Assetto Corsa's Ferrari Hublot Esports pack)
    bool owned = false;
    Bytes key; // once Steam gave it
};

struct Game {
    u32 app = kAssettoCorsa;
    std::vector<Depot> depots; // as the app's information lists them: the game's own first, then the DLC
    std::vector<Client::ContentServer> servers; // the least loaded first
};

// The game's depots and which the account owns, and the content servers, from a client logged on. False, with `error`
// set, when Steam does not say.
bool read_game(Client& client, u32 app, Game& out, std::string& error);

// An owned depot's manifest: from `cache` (a folder) when it was read before, else from a content server (then kept
// there). The depot's key is asked for first when it has none. Nullopt, with `error` set, when Steam refuses either.
std::optional<Manifest> depot_manifest(Client& client, const Game& game, Depot& depot, const std::string& cache,
                                       std::string& error);

// GET from the content servers in turn until one answers 200.
HttpResponse cdn_get(const std::vector<Client::ContentServer>& servers, const std::string& path);

// One file of the catalog: where it is on Steam, and its path in an install ('/' between folders, as the manifest has
// it).
struct FileRef {
    const ManifestFile* file = nullptr;
    u32 depot = 0;
};

// A car or a track the owned depots hold whole (its model among its files).
struct CatalogItem {
    bool car = true;
    std::string id;              // its folder's name
    u64 bytes = 0;               // its files'
    std::vector<FileRef> files;  // under content/cars/<id>/ or content/tracks/<id>/
};

struct Catalog {
    std::vector<Manifest> manifests; // what the FileRefs point into
    std::map<std::string, CatalogItem> items; // by key: "cars/<id>", "tracks/<id>"
    std::vector<FileRef> base_files;          // the files of base_files(): folders' files included
    u64 base_bytes = 0;
    // The DLC whose depots gave their key, of those with files.
    int dlc_owned = 0, dlc_total = 0;
};

// From the owned depots' manifests, in the depots' order: a path in more than one is taken from the later (a DLC's).
// Paths compare without case, as the game's install does.
Catalog make_catalog(std::vector<Manifest> manifests, int dlc_owned, int dlc_total);

// The files of an item that the launcher's catalog shows it by (its ui files, its first skin's preview and livery, a
// track's layouts' pictures), as paths under the item's folder.
std::vector<const FileRef*> show_files(const CatalogItem& item);
// A track's layouts: the folders with a data/ folder in them (as ac::track_layouts finds them in an install).
std::vector<std::string> layout_folders(const CatalogItem& item);
// The path of a file under its item's folder ("ui/ui_car.json"), and the item's key a manifest path is under
// ("cars/abarth500" for content/cars/abarth500/...; "" for none).
std::string path_in_item(const std::string& manifest_path);
std::string item_key(const std::string& manifest_path);

} // namespace openac::steam
