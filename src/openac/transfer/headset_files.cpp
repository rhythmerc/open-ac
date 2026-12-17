#include "openac/transfer/headset_files.h"

#include "openac/formats/traffic_lanes.h"

#include "openac/base/game_folder.h"
#include "openac/base/json.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace openac::transfer {

namespace {

std::string parent_of(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == 0 || slash == std::string::npos ? "/" : path.substr(0, slash);
}

std::string name_of(const std::string& path) { return path.substr(path.rfind('/') + 1); }

bool exists(Device& device, const std::string& path) {
    const auto in = device.list(parent_of(path));
    return in && std::any_of(in->begin(), in->end(), [&](const Entry& e) { return e.name == name_of(path); });
}

// The folders down to `path`, made where missing.
bool make_folders(Device& device, const std::string& path) {
    if (path.empty() || path == "/") return true;
    if (exists(device, path)) return true;
    return make_folders(device, parent_of(path)) && device.make_folder(path);
}

// Every file in a folder on the headset, by its path in it.
void walk(Device& device, const std::string& folder, const std::string& in, std::map<std::string, std::uint64_t>& out) {
    if (const auto entries = device.list(folder))
        for (const Entry& e : *entries) {
            const std::string path = in.empty() ? e.name : in + "/" + e.name;
            if (e.folder) walk(device, folder + "/" + e.name, path, out);
            else out[path] = e.size;
        }
}

// Every file in a folder on the PC (`deep`: and in the folders in it).
void walk_pc(const std::string& folder, const std::string& in, bool deep, std::vector<File>& out) {
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder)) {
        const std::string path = in.empty() ? e.name : in + "/" + e.name;
        if (e.dir && deep) walk_pc(folder + "/" + e.name, path, true, out);
        else if (!e.dir) out.push_back({folder + "/" + e.name, path, e.size});
    }
}

int hex(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

} // namespace

std::string library_in_session(const std::string& session_json) {
    const auto v = json::parse(session_json);
    if (!v || !(*v)["folder"].is_string()) return {};
    std::string uri = (*v)["folder"].as_string();
    const size_t tree = uri.find("/tree/");
    if (uri.rfind("content://com.android.externalstorage.documents/", 0) != 0 || tree == std::string::npos) return {};
    uri = uri.substr(tree + 6);
    uri = uri.substr(0, uri.find('/')); // (a document in the tree after it)
    std::string id;
    for (size_t i = 0; i < uri.size(); ++i)
        if (uri[i] == '%' && i + 2 < uri.size() && hex(uri[i + 1]) >= 0 && hex(uri[i + 2]) >= 0)
            id += char(hex(uri[i + 1]) * 16 + hex(uri[i + 2])), i += 2;
        else
            id += uri[i];
    // "primary:Documents/open-ac": the shared storage's (a memory card's is "<its id>:...").
    if (id.rfind("primary:", 0) != 0) return {};
    std::string path = "/" + id.substr(8);
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    return path;
}

Contents read_contents(Device& device) {
    Contents c;
    c.app = device.list(parent_of(kAppFiles)).has_value();
    if (const auto session = device.read_text(std::string(kAppFiles) + "/session.json"))
        c.library = library_in_session(*session);
    if (c.library.empty()) c.library = kLibrary;
    const std::string base = std::string(kAppFiles) + "/" + kBaseFolder;
    c.base_files = c.app && std::all_of(base_files().begin(), base_files().end(),
                                        [&](const std::string& f) { return exists(device, base + "/" + f); });
    const auto unfinished = [](const std::string& name) {
        return name.size() > 6 && name[0] == '.' && name.compare(name.size() - 5, 5, ".part") == 0 ? name.substr(1, name.size() - 6)
                                                                                                  : std::string();
    };
    for (const auto& [folder, ids] : {std::pair{"cars", &c.cars}, std::pair{"tracks", &c.tracks}})
        if (const auto entries = device.list(c.library + "/" + folder))
            for (const Entry& e : *entries) {
                if (!e.folder) continue;
                if (const std::string id = unfinished(e.name); !id.empty()) c.unfinished.push_back(std::string(folder) + "/" + id);
                else if (e.name[0] != '.') ids->push_back(e.name);
            }
    if (const auto entries = device.list(kAppFiles))
        for (const Entry& e : *entries)
            if (e.folder && unfinished(e.name) == kBaseFolder) c.unfinished.push_back(kBaseFolder);
    std::sort(c.cars.begin(), c.cars.end()), std::sort(c.tracks.begin(), c.tracks.end());
    return c;
}

std::uint64_t Item::bytes() const {
    std::uint64_t n = 0;
    for (const File& f : files) n += f.size;
    for (const File& f : traffic) n += f.size;
    return n;
}

std::uint64_t folder_bytes(Device& device, const std::string& folder) {
    std::map<std::string, std::uint64_t> files;
    walk(device, folder, "", files);
    std::uint64_t n = 0;
    for (const auto& [path, size] : files) n += size;
    return n;
}

Item folder_item(Kind kind, const std::string& id, const std::string& folder) {
    Item item{kind, id, {}, {}};
    walk_pc(folder, "", true, item.files);
    if (kind == Kind::Track)
        if (const std::string traffic = traffic_folder(folder); gt3r::host_is_directory(traffic)) walk_pc(traffic, "", true, item.traffic);
    return item;
}

Item base_files_item(const std::string& game) {
    Item item{Kind::BaseFiles, kBaseFolder, {}, {}};
    if (!has_base_files(game)) return item;
    for (const std::string& f : base_files()) {
        const std::string from = game + "/" + f;
        if (gt3r::host_is_directory(from)) {
            walk_pc(from, f, f != "content/texture/clouds", item.files);
        } else {
            const auto file = gt3r::File::open(from);
            item.files.push_back({from, f, file ? file->size() : 0});
        }
    }
    return item;
}

namespace {

Sent send_files(Device& device, const Item& item, const std::string& library,
                const std::function<bool(std::uint64_t, std::uint64_t)>& progress) {
    const auto failed = [&] { return device.connected() ? Sent::Failed : Sent::Gone; };
    const bool base = item.kind == Kind::BaseFiles;
    if (base && !device.list(parent_of(kAppFiles))) return device.connected() ? Sent::NoApp : Sent::Gone;
    const std::string parent = base ? std::string(kAppFiles)
                                    : library + (item.kind == Kind::Car ? "/cars" : item.kind == Kind::Traffic ? "/traffic" : "/tracks");
    const std::string part = parent + "/." + item.id + ".part", there = parent + "/" + item.id;
    if (!make_folders(device, parent)) return failed();

    // What arrived of it before: the files there whole count as sent; a file cut short goes again.
    std::map<std::string, std::uint64_t> arrived;
    walk(device, part, "", arrived);
    std::uint64_t done = 0, still = 0;
    std::vector<const File*> to_send;
    for (const File& f : item.files) {
        const auto a = arrived.find(f.path);
        if (a != arrived.end() && a->second == f.size) {
            done += f.size;
        } else {
            if (a != arrived.end() && !device.remove(part + "/" + f.path)) return failed();
            to_send.push_back(&f), still += f.size;
        }
    }
    if (const auto room = device.room(); !room) return failed();
    else if (still > room->free) return Sent::NoRoom;

    std::set<std::string> folders{part};
    for (const File* f : to_send)
        for (std::string in = parent_of(part + "/" + f->path); in.size() > part.size(); in = parent_of(in)) folders.insert(in);
    for (const std::string& f : folders) // (by name: each after the one it is in)
        if (!make_folders(device, f)) return failed();
    const std::uint64_t total = item.bytes();
    if (!progress(done, total)) return Sent::Stopped;
    for (const File* f : to_send) {
        bool stopped = false;
        const bool ok = device.send(f->from, part + "/" + f->path, [&](std::uint64_t n) {
            return !(stopped = !progress(done + n, total));
        });
        if (stopped) return Sent::Stopped;
        if (!ok) return failed();
        done += f->size;
    }

    // Into place, over the one there before.
    const std::string old_name = "." + item.id + ".old", old = parent + "/" + old_name;
    const bool replacing = exists(device, there);
    if (replacing) {
        if (exists(device, old)) device.remove(old);
        if (!device.rename(there, old_name)) return failed();
    }
    if (!device.rename(part, item.id)) {
        if (replacing) device.rename(old, item.id);
        return failed();
    }
    if (replacing) device.remove(old);
    return Sent::Done;
}

} // namespace

Sent send_item(Device& device, const Item& item, const std::string& library,
               const std::function<bool(std::uint64_t, std::uint64_t)>& progress) {
    if (item.traffic.empty()) return send_files(device, item, library, progress);
    Item lanes{Kind::Traffic, item.id, item.traffic, {}}, track{item.kind, item.id, item.files, {}};
    const std::uint64_t first = lanes.bytes(), then = track.bytes();
    if (const Sent s = send_files(device, lanes, library, [&](std::uint64_t d, std::uint64_t t) { return progress(d, t + then); }); s != Sent::Done)
        return s;
    return send_files(device, track, library, [&](std::uint64_t d, std::uint64_t t) { return progress(first + d, first + t); });
}

Figures room_figures(const Room& room, std::uint64_t cars, std::uint64_t tracks, std::uint64_t arriving) {
    Figures f;
    const std::uint64_t used = room.capacity > room.free ? room.capacity - room.free : 0;
    f.cars = std::min(cars, used), f.tracks = std::min(tracks, used - f.cars);
    f.other = used - f.cars - f.tracks;
    f.arriving = std::min(arriving, room.free), f.free = room.free - f.arriving;
    return f;
}

std::string time_left(double seconds) {
    const long s = std::max(1L, long(std::ceil(seconds)));
    if (s < 60) return std::to_string(s) + "s left";
    const long m = (s + 59) / 60;
    if (m < 60) return std::to_string(m) + "m left";
    return std::to_string(m / 60) + "h " + std::to_string(m % 60) + "m left";
}

} // namespace openac::transfer
