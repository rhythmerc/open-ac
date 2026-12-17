#include "openac/mods/install.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/track.h"

#include "base/file.h"
#include "formats/png_reader.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace openac::mods {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string parent_of(const std::string& path) {
    const size_t cut = path.find_last_of('/');
    return cut == std::string::npos ? std::string() : path.substr(0, cut);
}

std::string name_of(const std::string& path) {
    const size_t cut = path.find_last_of('/');
    return cut == std::string::npos ? path : path.substr(cut + 1);
}

bool ends_with(const std::string& s, const char* end) {
    const size_t n = std::char_traits<char>::length(end);
    return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
}

bool is_archive(const std::string& name) {
    const std::string l = lower(name);
    return ends_with(l, ".zip") || ends_with(l, ".7z") || ends_with(l, ".rar");
}

// A traffic server's lane file: fast_lane*.ai.
bool is_lane_file(const std::string& lower_name) {
    return lower_name.size() >= 12 && lower_name.compare(0, 9, "fast_lane") == 0 && ends_with(lower_name, ".ai");
}

std::vector<std::string> parts_of(const std::string& path) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at < path.size()) {
        const size_t cut = path.find('/', at);
        out.push_back(path.substr(at, cut == std::string::npos ? std::string::npos : cut - at));
        if (cut == std::string::npos) break;
        at = cut + 1;
    }
    return out;
}

// What the folders round traffic lanes in `dir` say: a track (a tracks/<id> above them) and a layout (the folder they
// are in, or the one above its data/ or ai/; none when that is the track's own).
void traffic_hints(const std::string& dir, std::string& track, std::string& layout) {
    std::vector<std::string> p = parts_of(dir);
    if (!p.empty() && (lower(p.back()) == "data" || lower(p.back()) == "ai")) p.pop_back();
    for (size_t i = 0; i + 1 < p.size(); ++i)
        if (lower(p[i]) == "tracks") {
            track = p[i + 1];
            layout = i + 2 < p.size() ? p[i + 2] : "";
            return;
        }
    layout = p.empty() ? "" : p.back();
}

// `path` is `folder` or inside it ("" holds everything).
bool within(const std::string& path, const std::string& folder) {
    return folder.empty() || path == folder || (path.size() > folder.size() && path.compare(0, folder.size(), folder) == 0 && path[folder.size()] == '/');
}

// The archive's folders, each with the names (lower case) of the files directly in it and the paths of all below it.
struct Folder {
    std::set<std::string> files;   // directly in it
    std::set<std::string> folders; // directly in it
    std::vector<std::string> below; // every file below it (paths from the archive's top, lower case)
};

} // namespace

Contents find_contents(const std::vector<ArchiveFile>& files) {
    std::map<std::string, Folder> folders; // by path as the archive has it
    for (const ArchiveFile& f : files) {
        std::string at = parent_of(f.path), child = name_of(f.path);
        folders[at].files.insert(lower(child));
        for (std::string p = at;; p = parent_of(p)) {
            folders[p].below.push_back(lower(f.path));
            if (p.empty()) break;
            folders[parent_of(p)].folders.insert(lower(name_of(p)));
        }
    }
    const auto has_kn5 = [&](const Folder& d) {
        return std::any_of(d.files.begin(), d.files.end(), [](const std::string& n) { return ends_with(n, ".kn5"); });
    };
    const auto is_car = [&](const std::string& path, const Folder& d) {
        // (a car's own data: its data.acd or data/car.ini; a track's data/ holds .ini files too)
        bool data = d.files.count("data.acd") > 0;
        if (!data && d.folders.count("data"))
            for (const auto& [p, sub] : folders)
                if (lower(p) == lower(path.empty() ? "data" : path + "/data")) data = data || sub.files.count("car.ini") > 0;
        return data && has_kn5(d);
    };
    const auto is_track = [&](const std::string& path, const Folder& d) {
        // (or its pack alone, open-ac.pack: stream/track_pack.h, its models left out)
        const bool model = has_kn5(d) || d.files.count("open-ac.pack") > 0 || std::any_of(d.files.begin(), d.files.end(), [](const std::string& n) {
                               return n.compare(0, 6, "models") == 0 && ends_with(n, ".ini");
                           });
        if (!model) return false;
        const std::string base = lower(path.empty() ? "" : path + "/");
        for (const std::string& f : d.below) {
            const std::string rest = f.substr(base.size());
            const size_t depth = size_t(std::count(rest.begin(), rest.end(), '/'));
            if ((ends_with(rest, "ui_track.json") && rest.compare(0, 3, "ui/") == 0 && depth <= 2) ||
                (ends_with(rest, "data/surfaces.ini") && depth <= 2))
                return true;
        }
        return false;
    };
    Contents out;
    std::vector<std::string> taken; // the folders found (what is inside them is theirs)
    const auto inside_taken = [&](const std::string& path) {
        return std::any_of(taken.begin(), taken.end(), [&](const std::string& t) { return within(path, t); });
    };
    // Outer folders first (a car's own folders are never cars), by depth.
    std::vector<std::string> order;
    for (const auto& [p, d] : folders) order.push_back(p);
    std::stable_sort(order.begin(), order.end(), [](const std::string& a, const std::string& b) {
        return std::count(a.begin(), a.end(), '/') + !a.empty() < std::count(b.begin(), b.end(), '/') + !b.empty();
    });
    for (const std::string& p : order) {
        if (inside_taken(p)) continue;
        const Folder& d = folders[p];
        Found f;
        f.root = p, f.id = name_of(p);
        if (p.empty()) continue; // (the archive's top is the car's or track's own folder without its name: not placeable)
        if (is_track(p, d)) f.kind = Found::Kind::Track; // (first: a track's surfaces.ini or ui_track.json are never a car's)
        else if (is_car(p, d)) f.kind = Found::Kind::Car;
        else if (lower(name_of(parent_of(p))) == "skins" && !parent_of(parent_of(p)).empty() && !d.files.empty())
            f.kind = Found::Kind::Skin, f.car = name_of(parent_of(parent_of(p)));
        else continue;
        taken.push_back(p);
        out.found.push_back(f);
    }
    // Traffic, outside everything found, by its files' names.
    {
        std::map<std::string, std::vector<std::string>> lane_files; // by folder: its fast_lane*.ai
        std::map<std::string, std::string> configs;                 // by folder: its config.yml
        std::set<std::string> packages;                             // folders with a fast_lane.aip
        const auto add = [&](TrafficLanes::Kind kind, const std::string& dir, std::vector<std::string> own) {
            Found f;
            f.kind = Found::Kind::Traffic, f.lanes = kind, f.root = dir, f.files = std::move(own);
            traffic_hints(dir, f.track_hint, f.layout_hint);
            f.id = !f.track_hint.empty() ? f.track_hint + (f.layout_hint.empty() ? "" : "/" + f.layout_hint) : f.layout_hint;
            out.found.push_back(f);
        };
        for (const ArchiveFile& f : files) {
            if (inside_taken(f.path)) continue;
            const std::string name = lower(name_of(f.path)), dir = parent_of(f.path);
            if (name == "fast_lane.aip") add(TrafficLanes::Kind::package, dir, {f.path}), packages.insert(dir);
            else if (name == "traffic.json") add(TrafficLanes::Kind::planner, dir, {f.path});
            else if (is_lane_file(name)) lane_files[dir].push_back(f.path);
            else if (name == "config.yml") configs[dir] = f.path;
        }
        for (auto& [dir, own] : lane_files) {
            if (packages.count(dir)) continue; // (a package beside them is what a server reads)
            if (const auto c = configs.find(dir); c != configs.end()) own.push_back(c->second);
            add(TrafficLanes::Kind::files, dir, own);
        }
    }
    for (const ArchiveFile& file : files) {
        bool mine = false;
        for (Found& f : out.found)
            if (f.kind == Found::Kind::Traffic ? std::find(f.files.begin(), f.files.end(), file.path) != f.files.end() : within(file.path, f.root))
                f.bytes += file.size, mine = true;
        if (mine) continue;
        if (is_archive(file.path)) {
            out.archives.push_back(file.path);
            continue;
        }
        // The top-most folder of it that holds nothing found ("" folders: the file itself).
        std::string top = file.path;
        for (std::string p = parent_of(file.path); !p.empty(); p = parent_of(p)) {
            const bool holds = std::any_of(out.found.begin(), out.found.end(), [&](const Found& f) { return within(f.root, p); }) ||
                               std::any_of(out.archives.begin(), out.archives.end(), [&](const std::string& a) { return within(a, p); });
            if (holds) break;
            top = p;
        }
        if (std::find(out.left.begin(), out.left.end(), top) == out.left.end()) out.left.push_back(top);
    }
    // (A folder named only as files' parents is "left" once: the archives' later files may have joined it.)
    out.left.erase(std::remove_if(out.left.begin(), out.left.end(),
                                  [&](const std::string& l) {
                                      return std::any_of(out.left.begin(), out.left.end(), [&](const std::string& o) { return o != l && within(l, o); });
                                  }),
                   out.left.end());
    return out;
}

namespace {

std::string place_of(const Found& f) {
    switch (f.kind) {
    case Found::Kind::Car: return "cars/" + f.id;
    case Found::Kind::Track: return "tracks/" + f.id;
    case Found::Kind::Skin: return "cars/" + f.car + "/skins/" + f.id;
    case Found::Kind::Traffic: return {}; // (placed once its lanes are read: install_traffic)
    }
    return {};
}

// The installed tracks' layouts whose maps have the lanes on their roads: 9 in 10 of their points within the map's box
// (data/map.ini: from -X_OFFSET, -Z_OFFSET on, WIDTH and HEIGHT pixels of SCALE_FACTOR m, 50 m about), then 3 in 4
// on the road its map.png draws (a pixel = (world + OFFSET) / SCALE_FACTOR; within 2 pixels of one not clear). The box
// alone takes in too much: SRP's map is 18 km by 27 km about the world's middle, where most tracks are.
// Only the layouts named `only` when it is given. (The same map in several layouts, as SRP's, looked at once.)
std::vector<TrafficTarget> tracks_under(const std::string& content, const TrafficLanes& lanes, const std::string& only = {}) {
    std::vector<std::array<float, 3>> points;
    size_t total = 0;
    for (const auto& l : lanes.lanes) total += l.points.size();
    const size_t every = std::max<size_t>(1, total / 2000);
    size_t k = 0;
    for (const auto& l : lanes.lanes)
        for (const auto& p : l.points)
            if (k++ % every == 0) points.push_back(p.position);
    std::vector<TrafficTarget> out;
    if (points.empty()) return out;
    const std::string tracks = content + "/tracks";
    std::map<size_t, bool> seen; // by the map's files: whether the lanes are on its roads
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(tracks)) {
        if (!e.dir) continue;
        std::vector<std::string> layouts = ac::track_layouts(tracks + "/" + e.name);
        if (layouts.empty()) layouts.push_back("");
        for (const std::string& l : layouts) {
            if (!only.empty() && lower(l) != lower(only)) continue;
            const std::string at = tracks + "/" + e.name + (l.empty() ? "" : "/" + l);
            const auto text = gt3r::read_host_file(at + "/data/map.ini");
            if (!text) continue;
            const ac::AcIni ini = ac::AcIni::parse(std::string_view(reinterpret_cast<const char*>(text->data()), text->size()));
            const float scale = ini.number("PARAMETERS", "SCALE_FACTOR", 0);
            if (!(scale > 0)) continue;
            const float xo = ini.number("PARAMETERS", "X_OFFSET", 0), zo = ini.number("PARAMETERS", "Z_OFFSET", 0);
            const float x1 = -xo + ini.number("PARAMETERS", "WIDTH", 0) * scale, z1 = -zo + ini.number("PARAMETERS", "HEIGHT", 0) * scale;
            size_t in = 0;
            for (const auto& p : points) in += p[0] >= -xo - 50 && p[0] <= x1 + 50 && p[2] >= -zo - 50 && p[2] <= z1 + 50;
            if (in * 10 < points.size() * 9) continue;
            const auto png = gt3r::read_host_file(at + "/map.png");
            if (!png) continue;
            const size_t key = std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(png->data()), png->size())) * 31 +
                               std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(text->data()), text->size()));
            if (const auto known = seen.find(key); known != seen.end()) {
                if (known->second) out.push_back({e.name, l, true});
                continue;
            }
            gt3r::PngImage map;
            try {
                map = gt3r::decode_png(*png);
            } catch (...) {
                continue;
            }
            const auto drawn = [&](int x, int z) {
                return x >= 0 && z >= 0 && x < int(map.width) && z < int(map.height) && (map.rgba[size_t(z) * map.width + size_t(x)] >> 24) != 0;
            };
            size_t on = 0;
            for (const auto& p : points) {
                const int px = int((p[0] + xo) / scale), pz = int((p[2] + zo) / scale);
                bool hit = false;
                for (int dz = -2; dz <= 2 && !hit; dz += 2)
                    for (int dx = -2; dx <= 2 && !hit; dx += 2) hit = drawn(px + dx, pz + dz);
                on += hit;
            }
            seen[key] = on * 4 >= points.size() * 3;
            if (seen[key]) out.push_back({e.name, l, true});
        }
    }
    return out;
}

} // namespace

std::optional<TrafficTarget> place_traffic(const std::string& content, const TrafficLanes& lanes, const std::string& track_hint,
                                           const std::string& layout_hint, std::string& error) {
    const std::string tracks = content + "/tracks";
    const auto layout_named = [&](const std::string& track) -> std::string {
        if (layout_hint.empty()) return {};
        for (const std::string& l : ac::track_layouts(tracks + "/" + track))
            if (lower(l) == lower(layout_hint)) return l;
        return {};
    };
    if (const std::string named = !lanes.track.empty() ? lanes.track : track_hint; !named.empty()) {
        TrafficTarget t{named, "", false};
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(tracks))
            if (e.dir && lower(e.name) == lower(named)) t.track = e.name, t.installed = true; // (the installed one's spelling)
        if (t.installed) t.layout = layout_named(t.track);
        return t;
    }
    // (a layout of the name the folders give first: the one meant, mostly, and found without reading every map)
    if (!layout_hint.empty())
        if (const std::vector<TrafficTarget> named = tracks_under(content, lanes, layout_hint); named.size() == 1) return named.front();
    const std::vector<TrafficTarget> under = tracks_under(content, lanes);
    if (under.empty()) {
        error = "its roads are on no installed track's map";
        return std::nullopt;
    }
    for (const TrafficTarget& t : under)
        if (!layout_hint.empty() && lower(t.layout) == lower(layout_hint)) return t;
    if (under.size() == 1) return under.front();
    if (std::all_of(under.begin(), under.end(), [&](const TrafficTarget& t) { return t.track == under.front().track; }))
        return TrafficTarget{under.front().track, "", true};
    std::string names;
    for (const TrafficTarget& t : under)
        if (names.find(t.track) == std::string::npos) names += (names.empty() ? "" : ", ") + t.track;
    error = "its roads could be on any of " + names;
    return std::nullopt;
}

namespace {

// The archive is itself the lanes: a fast_lane.aip picked as it is (its top a folder of lane files), or a traffic.json.
bool whole_package(const Found& f, const std::string& archive) {
    return f.root.empty() && ((f.lanes == TrafficLanes::Kind::files && ends_with(lower(archive), ".aip")) ||
                              (f.lanes == TrafficLanes::Kind::planner && ends_with(lower(archive), ".json")));
}

// Traffic found, its files taken out into `taken` (by their names; or `archive` itself, a package): read, placed and
// copied into traffic/<track>[/<layout>], what was there of the same kind removed first (an older package's lane
// files would be read in place of a new one's).
void install_traffic(const Found& f, const std::string& taken, const std::string& archive, const std::string& content,
                     const std::string& traffic_for, Installed& out) {
    const bool whole = whole_package(f, archive);
    std::string why;
    std::optional<TrafficLanes> lanes;
    if (whole) lanes = read_traffic_path(archive, &why);
    else if (f.lanes == TrafficLanes::Kind::files) lanes = read_traffic_folder(taken, &why);
    else lanes = read_traffic_path(taken + "/" + name_of(f.files.front()), &why);
    const std::string what = (f.root.empty() ? name_of(archive) : f.root) + ": traffic";
    if (!lanes) {
        out.skipped.push_back(what + " that doesn't read (" + why + ")");
        return;
    }
    if (!traffic_for.empty()) lanes->track.clear(); // (the player's word over the package's)
    const auto target = place_traffic(content, *lanes, traffic_for.empty() ? f.track_hint : traffic_for, f.layout_hint, why);
    if (!target) {
        out.skipped.push_back(what + " for no track: " + why);
        return;
    }
    const std::string place = "traffic/" + target->track + (target->layout.empty() ? "" : "/" + target->layout);
    const std::string dest = content + "/" + place;
    const bool there = gt3r::host_path_exists(dest);
    if (!gt3r::host_make_dir(dest)) {
        out.skipped.push_back(what + ": " + dest + " cannot be made");
        return;
    }
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dest)) {
        const std::string n = lower(e.name);
        const bool planner = n == "traffic.json", server = n == "fast_lane.aip" || n == "config.yml" || is_lane_file(n);
        if (!e.dir && (f.lanes == TrafficLanes::Kind::planner ? planner : server)) gt3r::host_remove(dest + "/" + e.name);
    }
    bool ok = true;
    if (whole) {
        ok = gt3r::host_copy_file(archive, dest + (f.lanes == TrafficLanes::Kind::planner ? "/traffic.json" : "/fast_lane.aip"));
    } else {
        for (const std::string& file : f.files) {
            const std::string n = name_of(file);
            const std::string as = lower(n) == "fast_lane.aip" ? "fast_lane.aip" : lower(n) == "traffic.json" ? "traffic.json"
                                                                : lower(n) == "config.yml" ? "config.yml" : n;
            ok = gt3r::host_copy_file(taken + "/" + n, dest + "/" + as) && ok;
        }
    }
    if (!ok) {
        out.skipped.push_back(what + ": " + dest + " cannot be written");
        return;
    }
    (there ? out.updated : out.added).push_back(place + (target->installed ? "" : " (its track not installed yet)"));
}

bool install(const std::string& archive, const std::string& content, const std::string& scratch, int depth, Installed& out, std::string& error,
             uint64_t& written_before, const std::function<void(uint64_t, uint64_t)>& progress, const std::atomic<bool>* stop,
             const std::string& traffic_for) {
    if (depth == 0 && ends_with(lower(archive), ".json")) { // (a traffic.json picked as it is: no archive)
        Found f;
        f.kind = Found::Kind::Traffic, f.lanes = TrafficLanes::Kind::planner, f.files = {"traffic.json"};
        install_traffic(f, {}, archive, content, traffic_for, out);
        return true;
    }
    const auto files = list_archive(archive, error);
    if (!files) return false;
    const Contents c = find_contents(*files);
    uint64_t total = 0;
    for (const ArchiveFile& f : *files) total += f.size;
    std::vector<const Found*> going;
    std::set<std::string> cars_here; // the archive's own cars (a skin of one of them goes in with it)
    for (const Found& f : c.found)
        if (f.kind == Found::Kind::Car) cars_here.insert(f.id);
    std::vector<std::pair<const Found*, std::string>> traffic; // and the folder its files are taken out into
    for (const Found& f : c.found) {
        if (f.kind == Found::Kind::Traffic) {
            traffic.push_back({&f, scratch + "/" + std::to_string(depth) + "-traffic-" + std::to_string(traffic.size())});
            continue;
        }
        const std::string place = place_of(f);
        if (f.kind == Found::Kind::Skin && !cars_here.count(f.car) && !gt3r::host_path_exists(content + "/cars/" + f.car)) {
            out.skipped.push_back(place + ": no such car");
            continue;
        }
        (gt3r::host_path_exists(content + "/" + place) ? out.updated : out.added).push_back(place);
        going.push_back(&f);
    }
    for (const std::string& l : c.left) out.left.push_back(l);
    const uint64_t base = written_before;
    const auto to = [&](const std::string& path) -> std::string {
        for (const auto& [f, dir] : traffic)
            if (std::find(f->files.begin(), f->files.end(), path) != f->files.end()) return whole_package(*f, archive) ? "" : dir + "/" + name_of(path);
        for (const Found* f : going)
            if (within(path, f->root)) return content + "/" + place_of(*f) + path.substr(f->root.size());
        if (depth < 2 && std::find(c.archives.begin(), c.archives.end(), path) != c.archives.end())
            return scratch + "/" + std::to_string(depth) + "-" + name_of(path);
        return {};
    };
    const bool unpack = std::any_of(traffic.begin(), traffic.end(), [&](const auto& t) { return !whole_package(*t.first, archive); });
    if (!going.empty() || !c.archives.empty() || unpack) {
        if (!extract_archive(archive, to, error, [&](uint64_t w) {
                written_before = base + w;
                if (progress) progress(written_before, base + total);
            }, stop))
            return false;
    }
    for (const auto& [f, dir] : traffic) {
        install_traffic(*f, dir, archive, content, traffic_for, out);
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir)) gt3r::host_remove(dir + "/" + e.name);
        gt3r::host_remove(dir);
    }
    for (const std::string& inner : c.archives) {
        const std::string taken = scratch + "/" + std::to_string(depth) + "-" + name_of(inner);
        if (depth >= 2 || !gt3r::host_path_exists(taken)) {
            out.skipped.push_back(inner + ": an archive within an archive within an archive");
            continue;
        }
        std::string why;
        if (!install(taken, content, scratch, depth + 1, out, why, written_before, progress, stop, traffic_for)) {
            if (stop && stop->load()) {
                gt3r::host_remove(taken);
                error = why;
                return false;
            }
            out.skipped.push_back(inner + ": " + why);
        }
        gt3r::host_remove(taken);
    }
    return true;
}

} // namespace

bool install_archive(const std::string& archive, const std::string& content, const std::string& scratch, Installed& out, std::string& error,
                     const std::function<void(uint64_t written, uint64_t total)>& progress, const std::atomic<bool>* stop,
                     const std::string& traffic_for) {
    if (content.empty() || !gt3r::host_is_directory(content)) {
        error = content + ": no such folder";
        return false;
    }
    if (!gt3r::host_path_exists(scratch) && !gt3r::host_make_dir(scratch)) {
        error = scratch + ": cannot be made";
        return false;
    }
    uint64_t written = 0;
    return install(archive, content, scratch, 0, out, error, written, progress, stop, traffic_for);
}

} // namespace openac::mods
