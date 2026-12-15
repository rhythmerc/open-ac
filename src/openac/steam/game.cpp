#include "openac/steam/game.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

#include "base/file.h"
#include "openac/base/game_folder.h"

namespace openac::steam {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool starts_with(const std::string& s, const std::string& start) { return s.compare(0, start.size(), start) == 0; }
bool ends_with(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// "content/cars/<id>/..." or "content/tracks/<id>/...": the kind, the id and where the rest starts.
bool split(const std::string& path, bool& car, std::string& id, size_t& rest) {
    const std::string p = lower(path);
    for (const char* kind : {"content/cars/", "content/tracks/"}) {
        const std::string prefix = kind;
        if (!starts_with(p, prefix)) continue;
        const size_t end = p.find('/', prefix.size());
        if (end == std::string::npos || end == prefix.size()) return false;
        car = prefix == "content/cars/", id = path.substr(prefix.size(), end - prefix.size()), rest = end + 1;
        return true;
    }
    return false;
}

} // namespace

bool read_game(Client& client, u32 app, Game& out, std::string& error) {
    out = Game{};
    out.app = app;
    const std::vector<Client::License> licenses = client.licenses(error);
    if (licenses.empty()) {
        if (error.empty()) error = "the account has no licenses";
        return false;
    }
    const std::map<u32, KeyValue> packages = client.package_info(licenses, error);
    // A depot is the account's when a package of its licenses lists it, or lists the DLC app it belongs to.
    std::set<u32> owned, owned_apps;
    for (const auto& [id, kv] : packages)
        for (const KeyValue& p : kv.children) {
            if (const KeyValue* d = p.find("depotids"))
                for (const KeyValue& one : d->children) owned.insert(u32(std::strtoul(one.value.c_str(), nullptr, 10)));
            if (const KeyValue* a = p.find("appids"))
                for (const KeyValue& one : a->children) owned_apps.insert(u32(std::strtoul(one.value.c_str(), nullptr, 10)));
        }
    const std::map<u32, KeyValue> apps = client.app_info({app}, error);
    const auto info = apps.find(app);
    if (info == apps.end()) {
        if (error.empty()) error = "Steam sent no information for app " + std::to_string(app);
        return false;
    }
    const KeyValue* depots = info->second.at("appinfo/depots");
    if (!depots) {
        error = "the app's information lists no depots";
        return false;
    }
    for (const KeyValue& d : depots->children) {
        if (d.key.empty() || !std::isdigit(static_cast<unsigned char>(d.key[0]))) continue; // branches, baselanguages
        Depot depot;
        depot.id = u32(std::strtoul(d.key.c_str(), nullptr, 10));
        depot.name = d.get("name");
        // manifests/public: a gid of its own (older) or with "gid" and "size" under it
        std::string gid = d.get("manifests/public/gid");
        if (gid.empty()) gid = d.get("manifests/public");
        depot.manifest = std::strtoull(gid.c_str(), nullptr, 10);
        depot.size = std::strtoull(d.get("manifests/public/size", d.get("maxsize")).c_str(), nullptr, 10);
        depot.dlc_app = u32(std::strtoul(d.get("dlcappid").c_str(), nullptr, 10));
        depot.owned = owned.count(depot.id) > 0 || (depot.dlc_app && owned_apps.count(depot.dlc_app) > 0);
        out.depots.push_back(depot);
    }
    // Which DLC the store sells (extended/dlcavailableonstore): only those, and those owned, are counted as the game's
    // DLC. (Steam not answering: all of them.)
    std::vector<u32> dlc_apps;
    for (const Depot& d : out.depots)
        if (d.dlc_app && std::find(dlc_apps.begin(), dlc_apps.end(), d.dlc_app) == dlc_apps.end()) dlc_apps.push_back(d.dlc_app);
    if (!dlc_apps.empty()) {
        std::string why;
        const std::map<u32, KeyValue> dlc_info = client.app_info(dlc_apps, why);
        if (!dlc_info.empty())
            for (Depot& d : out.depots)
                if (d.dlc_app) {
                    const auto i = dlc_info.find(d.dlc_app);
                    d.dlc_sold = i != dlc_info.end() && i->second.get("appinfo/extended/dlcavailableonstore") == "1";
                }
    }
    // The game's own depots before the DLC's: a DLC's file wins over the game's (make_catalog).
    std::stable_sort(out.depots.begin(), out.depots.end(), [](const Depot& a, const Depot& b) { return !a.dlc_app && b.dlc_app; });
    out.servers = client.content_servers(error);
    std::stable_sort(out.servers.begin(), out.servers.end(), [](const auto& a, const auto& b) { return a.load < b.load; });
    if (out.servers.empty()) {
        if (error.empty()) error = "Steam listed no content servers";
        return false;
    }
    return true;
}

HttpResponse cdn_get(const std::vector<Client::ContentServer>& servers, const std::string& path) {
    HttpResponse r;
    for (const Client::ContentServer& server : servers) {
        r = http_get((server.https ? "https://" : "http://") + server.host + path);
        if (r.status == 200) return r;
    }
    if (servers.empty()) r.error = "no content servers";
    return r;
}

std::optional<Manifest> depot_manifest(Client& client, const Game& game, Depot& d, const std::string& cache, std::string& error) {
    if (d.key.empty()) {
        s32 result = 0;
        const std::optional<Bytes> key = client.depot_key(game.app, d.id, result);
        if (!key) {
            error = "no key: " + Client::eresult_name(result);
            return std::nullopt;
        }
        d.key = *key;
    }
    const std::string kept = cache + "/" + std::to_string(d.id) + "_" + std::to_string(d.manifest) + ".manifest";
    std::optional<Bytes> raw = gt3r::read_host_file(kept);
    if (!raw) {
        const u64 code = client.manifest_request_code(game.app, d.id, d.manifest, "public", error);
        if (!code) return std::nullopt;
        HttpResponse r = cdn_get(game.servers, "/depot/" + std::to_string(d.id) + "/manifest/" + std::to_string(d.manifest) + "/5/" + std::to_string(code));
        if (r.status != 200) {
            error = "manifest: " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error);
            return std::nullopt;
        }
        gt3r::host_make_dir(cache);
        gt3r::write_host_file(kept, r.body);
        raw = std::move(r.body);
    }
    try {
        return read_manifest(*raw, d.key);
    } catch (const std::exception& e) {
        gt3r::host_remove(kept); // (read again next time)
        error = e.what();
        return std::nullopt;
    }
}

std::string path_in_item(const std::string& manifest_path) {
    bool car;
    std::string id;
    size_t rest;
    return split(manifest_path, car, id, rest) ? manifest_path.substr(rest) : "";
}

std::string item_key(const std::string& manifest_path) {
    bool car;
    std::string id;
    size_t rest;
    return split(manifest_path, car, id, rest) ? std::string(car ? "cars/" : "tracks/") + id : "";
}

Catalog make_catalog(std::vector<Manifest> manifests, int dlc_owned, int dlc_total) {
    Catalog c;
    c.manifests = std::move(manifests);
    c.dlc_owned = dlc_owned, c.dlc_total = dlc_total;
    // Each path once, the later depot's; items and their ids keyed without case (the first spelling kept).
    std::map<std::string, FileRef> by_path;
    std::map<std::string, std::string> spelling; // lower-case key -> key as first seen
    for (const Manifest& m : c.manifests)
        for (const ManifestFile& f : m.files)
            if (!f.is_folder()) by_path[lower(f.path)] = {&f, m.depot};
    std::vector<std::string> bases;
    for (const std::string& b : base_files()) bases.push_back(lower(b));
    for (const auto& [path, ref] : by_path) {
        for (const std::string& b : bases)
            if (path == b || starts_with(path, b + "/")) c.base_files.push_back(ref), c.base_bytes += ref.file->size;
        bool car;
        std::string id;
        size_t rest;
        if (!split(ref.file->path, car, id, rest)) continue;
        const std::string key = std::string(car ? "cars/" : "tracks/") + id;
        const auto [s, fresh] = spelling.try_emplace(lower(key), key);
        CatalogItem& item = c.items[s->second];
        if (fresh) item.car = car, item.id = id;
        item.files.push_back(ref), item.bytes += ref.file->size;
    }
    // Whole: its model there (a DLC's card alone, in the game's own depot, is not).
    for (auto it = c.items.begin(); it != c.items.end();) {
        const bool model = std::any_of(it->second.files.begin(), it->second.files.end(), [](const FileRef& r) {
            const std::string p = lower(path_in_item(r.file->path));
            return ends_with(p, ".kn5") && p.find('/') == std::string::npos;
        });
        it = model ? std::next(it) : c.items.erase(it);
    }
    return c;
}

std::vector<const FileRef*> show_files(const CatalogItem& item) {
    std::vector<const FileRef*> out;
    // A car: its ui file, and its first skin's (by name, as the launcher lists skins) preview, livery and name.
    // A track: every ui file and picture of its layouts.
    std::string first_skin;
    if (item.car)
        for (const FileRef& r : item.files) {
            const std::string p = path_in_item(r.file->path);
            if (lower(p).rfind("skins/", 0) != 0) continue;
            const size_t end = p.find('/', 6);
            if (end == std::string::npos) continue;
            const std::string skin = p.substr(6, end - 6);
            if (first_skin.empty() || skin < first_skin) first_skin = skin;
        }
    for (const FileRef& r : item.files) {
        const std::string p = path_in_item(r.file->path), l = lower(p);
        bool wanted;
        if (item.car) {
            const std::string skin = "skins/" + lower(first_skin) + "/";
            wanted = l == "ui/ui_car.json" || l == "ui/badge.png" ||
                     (!first_skin.empty() && (l == skin + "preview.jpg" || l == skin + "livery.png" || l == skin + "ui_skin.json"));
        } else {
            const bool ui = l.rfind("ui/", 0) == 0 && (ends_with(l, "/ui_track.json") || ends_with(l, "/preview.png") || ends_with(l, "/outline.png"));
            wanted = ui;
        }
        if (wanted) out.push_back(&r);
    }
    return out;
}

std::vector<std::string> layout_folders(const CatalogItem& item) {
    std::set<std::string> out;
    for (const FileRef& r : item.files) {
        const std::string p = path_in_item(r.file->path);
        const size_t slash = p.find('/');
        if (slash == std::string::npos || lower(p.substr(slash, 6)) != "/data/") continue;
        const std::string folder = p.substr(0, slash), l = lower(folder);
        if (l != "data" && l != "ui" && l != "ai" && l != "skins" && l != "extension") out.insert(folder);
    }
    return {out.begin(), out.end()};
}

} // namespace openac::steam
