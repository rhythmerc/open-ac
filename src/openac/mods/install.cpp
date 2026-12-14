#include "openac/mods/install.h"

#include "base/file.h"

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
        bool data = d.files.count("data.acd") > 0;
        if (!data && d.folders.count("data")) {
            const auto it = folders.find(path.empty() ? "data" : path + "/data");
            if (it == folders.end()) // (the archive spells it another way: look by lower case)
                for (const auto& [p, sub] : folders)
                    if (lower(p) == lower(path.empty() ? "data" : path + "/data")) data = std::any_of(sub.files.begin(), sub.files.end(), [](const std::string& n) { return ends_with(n, ".ini"); });
            if (it != folders.end()) data = std::any_of(it->second.files.begin(), it->second.files.end(), [](const std::string& n) { return ends_with(n, ".ini"); });
        }
        return data && has_kn5(d);
    };
    const auto is_track = [&](const std::string& path, const Folder& d) {
        const bool model = has_kn5(d) || std::any_of(d.files.begin(), d.files.end(), [](const std::string& n) {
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
        if (is_car(p, d)) f.kind = Found::Kind::Car;
        else if (is_track(p, d)) f.kind = Found::Kind::Track;
        else if (lower(name_of(parent_of(p))) == "skins" && !parent_of(parent_of(p)).empty() && !d.files.empty())
            f.kind = Found::Kind::Skin, f.car = name_of(parent_of(parent_of(p)));
        else continue;
        taken.push_back(p);
        out.found.push_back(f);
    }
    for (const ArchiveFile& file : files) {
        bool mine = false;
        for (Found& f : out.found)
            if (within(file.path, f.root)) f.bytes += file.size, mine = true;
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
    }
    return {};
}

bool install(const std::string& archive, const std::string& content, const std::string& scratch, int depth, Installed& out, std::string& error,
             uint64_t& written_before, const std::function<void(uint64_t, uint64_t)>& progress, const std::atomic<bool>* stop) {
    const auto files = list_archive(archive, error);
    if (!files) return false;
    const Contents c = find_contents(*files);
    uint64_t total = 0;
    for (const ArchiveFile& f : *files) total += f.size;
    std::vector<const Found*> going;
    std::set<std::string> cars_here; // the archive's own cars (a skin of one of them goes in with it)
    for (const Found& f : c.found)
        if (f.kind == Found::Kind::Car) cars_here.insert(f.id);
    for (const Found& f : c.found) {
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
        for (const Found* f : going)
            if (within(path, f->root)) return content + "/" + place_of(*f) + path.substr(f->root.size());
        if (depth < 2 && std::find(c.archives.begin(), c.archives.end(), path) != c.archives.end())
            return scratch + "/" + std::to_string(depth) + "-" + name_of(path);
        return {};
    };
    if (!going.empty() || !c.archives.empty()) {
        if (!extract_archive(archive, to, error, [&](uint64_t w) {
                written_before = base + w;
                if (progress) progress(written_before, base + total);
            }, stop))
            return false;
    }
    for (const std::string& inner : c.archives) {
        const std::string taken = scratch + "/" + std::to_string(depth) + "-" + name_of(inner);
        if (depth >= 2 || !gt3r::host_path_exists(taken)) {
            out.skipped.push_back(inner + ": an archive within an archive within an archive");
            continue;
        }
        std::string why;
        if (!install(taken, content, scratch, depth + 1, out, why, written_before, progress, stop)) {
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
                     const std::function<void(uint64_t written, uint64_t total)>& progress, const std::atomic<bool>* stop) {
    if (content.empty() || !gt3r::host_is_directory(content)) {
        error = content + ": no such folder";
        return false;
    }
    if (!gt3r::host_path_exists(scratch) && !gt3r::host_make_dir(scratch)) {
        error = scratch + ": cannot be made";
        return false;
    }
    uint64_t written = 0;
    return install(archive, content, scratch, 0, out, error, written, progress, stop);
}

} // namespace openac::mods
