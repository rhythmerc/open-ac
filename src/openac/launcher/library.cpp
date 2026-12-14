#include "openac/launcher/library.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/track.h"

#include "base/file.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <set>
#include <set>
#include <thread>

namespace openac::launcher {

namespace {

std::string read_text(const std::string& path) {
    const auto bytes = gt3r::read_host_file(path);
    return bytes ? std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()) : std::string();
}

std::vector<std::string> folders_in(const std::string& dir) { // (by name)
    std::vector<std::string> out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir))
        if (e.dir && !e.name.empty() && e.name[0] != '.') out.push_back(e.name);
    return out;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool ends_with(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

constexpr unsigned kReaders = 8; // read_library's threads

// A model, or the pack that stands for them (stream/track_pack.h: a track sent with its pack alone).
bool has_model(const std::string& dir) {
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir))
        if (!e.dir && (ends_with(lower(e.name), ".kn5") || lower(e.name) == "open-ac.pack")) return true;
    return false;
}

// "350+bhp" 350, "1,495kg" 1495, "--kg" 0.
int figure(std::string s) {
    s.erase(std::remove(s.begin(), s.end(), ','), s.end());
    const auto n = ac::leading_number(s);
    return n && *n > 0 && *n < 1e6f ? int(std::lround(*n)) : 0;
}

// A track's length in metres: in metres in most files, in kilometres in some ("3.602", "5.8 km").
int metres(const std::string& s) {
    const float n = ac::leading_number(s).value_or(0);
    if (n <= 0 || n > 1e6f) return 0;
    return int(std::lround(n < 100 ? n * 1000 : n));
}

// ui_car.json's "tags": the first that starts with '#', without it.
std::string race_tag(const std::string& ui) {
    size_t at = ui.find("\"tags\"");
    if (at == std::string::npos || (at = ui.find('[', at)) == std::string::npos) return {};
    const std::string tags = ui.substr(at, std::min(ui.find(']', at), ui.size()) - at);
    if ((at = tags.find("\"#")) == std::string::npos) return {};
    const size_t end = tags.find('"', at + 2);
    std::string tag = end == std::string::npos ? std::string() : lower(tags.substr(at + 2, end - at - 2));
    while (!tag.empty() && tag.back() == ' ') tag.pop_back();
    return tag;
}

// A folder's name made readable: "06_racing_blue" is "Racing blue".
std::string from_folder(const std::string& folder) {
    size_t at = 0;
    while (at < folder.size() && std::isdigit(static_cast<unsigned char>(folder[at]))) ++at;
    if (at == 0 || at >= folder.size() || (folder[at] != '_' && folder[at] != '-' && folder[at] != ' ')) at = 0;
    std::string out = folder.substr(at);
    std::replace(out.begin(), out.end(), '_', ' ');
    out.erase(0, std::min(out.find_first_not_of(" -"), out.size()));
    if (out.empty()) return folder;
    out[0] = char(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

template <typename T>
void by_name(std::vector<T>& v) {
    std::stable_sort(v.begin(), v.end(), [](const T& a, const T& b) { return lower(a.name) < lower(b.name); });
}

Track read_track(const std::string& folder, const std::string& id) {
    Track t;
    t.id = id;
    std::vector<std::string> ids = ac::track_layouts(folder), names;
    if (ids.empty()) ids.push_back("");
    for (const std::string& l : ids) {
        const std::string ui = folder + "/ui" + (l.empty() ? "" : "/" + l), text = read_text(ui + "/ui_track.json");
        Layout layout;
        layout.id = l;
        layout.length = metres(ac::ui_json_text(text, "length")), layout.boxes = figure(ac::ui_json_text(text, "pitboxes"));
        layout.picture = ui + "/preview.png", layout.outline = ui + "/outline.png";
        t.layouts.push_back(std::move(layout));
        names.push_back(ac::ui_json_text(text, "name"));
        if (names.back().empty()) names.back() = l.empty() ? id : id + " - " + from_folder(l);
        if (t.country.empty()) t.country = ac::ui_json_text(text, "country");
    }
    if (t.country == "U.S.A." || t.country == "United States") t.country = "USA"; // (the game's own files have both)
    t.name = shared_name(names);
    if (ids.size() > 1)
        for (size_t i = 0; i < t.layouts.size(); ++i) t.layouts[i].name = layout_name(names[i], t.name);
    return t;
}

} // namespace

Car read_car(const std::string& folder, const std::string& id) {
    const std::string ui = read_text(folder + "/ui/ui_car.json");
    Car c;
    c.id = id;
    c.name = ac::ui_json_text(ui, "name"), c.brand = ac::ui_json_text(ui, "brand"), c.kind = ac::ui_json_text(ui, "class");
    if (c.name.empty()) c.name = id;
    if (!c.kind.empty()) c.kind[0] = char(std::toupper(static_cast<unsigned char>(c.kind[0])));
    c.group = race_tag(ui);
    c.bhp = figure(ac::ui_json_text(ui, "bhp")), c.weight = figure(ac::ui_json_text(ui, "weight"));
    if (const auto skins = folders_in(folder + "/skins"); !skins.empty()) c.picture = folder + "/skins/" + skins.front() + "/preview.jpg";
    return c;
}

std::string weather_kind(const Weather& w) {
    std::string words = w.id + " " + w.name;
    for (char& c : words) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (words.find("fog") != std::string::npos || words.find("mist") != std::string::npos) return "fog";
    if (words.find("clear") != std::string::npos || words.find("sun") != std::string::npos) return "clear";
    return "clouds";
}

const Car* Library::car(const std::string& id) const {
    for (const Car& c : cars)
        if (c.id == id) return &c;
    return nullptr;
}

const Track* Library::track(const std::string& id) const {
    for (const Track& t : tracks)
        if (t.id == id) return &t;
    return nullptr;
}

std::string shared_name(const std::vector<std::string>& names) {
    if (names.empty()) return {};
    std::string shared = names.front();
    for (const std::string& n : names) {
        size_t k = 0;
        while (k < shared.size() && k < n.size() && shared[k] == n[k]) ++k;
        // Whole words only.
        const auto word_ends = [&](const std::string& s) { return k >= s.size() || s[k] == ' '; };
        if (!word_ends(shared) || !word_ends(n))
            while (k > 0 && shared[k - 1] != ' ') --k;
        shared.resize(k);
    }
    while (!shared.empty() && (shared.back() == ' ' || shared.back() == '-' || shared.back() == '(' || shared.back() == ',' || shared.back() == ':'))
        shared.pop_back();
    return shared.empty() ? names.front() : shared;
}

std::string layout_name(const std::string& full, const std::string& track) {
    if (full.compare(0, track.size(), track) != 0) return full;
    std::string rest = full.substr(track.size());
    rest.erase(0, std::min(rest.find_first_not_of(" -,:"), rest.size()));
    if (rest.size() > 2 && rest.front() == '(' && rest.find(')') == rest.size() - 1) rest = rest.substr(1, rest.size() - 2);
    return rest.empty() ? track : rest;
}

Library read_library(const std::string& content, const std::string& game_content, bool models) {
    Library lib;
    lib.content = content;
    // Side by side: on the Quest each file is a call to Android's documents provider, which answers several at once.
    const std::vector<std::string> car_ids = folders_in(content + "/cars"), track_ids = folders_in(content + "/tracks");
    std::vector<std::optional<Car>> cars(car_ids.size());
    std::vector<std::optional<Track>> tracks(track_ids.size());
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i; (i = next++) < car_ids.size() + track_ids.size();) {
            if (i < car_ids.size()) {
                if (const std::string folder = lib.content + "/cars/" + car_ids[i]; !models || has_model(folder)) cars[i] = read_car(folder, car_ids[i]);
            } else {
                const size_t t = i - car_ids.size();
                if (const std::string folder = lib.content + "/tracks/" + track_ids[t]; !models || has_model(folder)) tracks[t] = read_track(folder, track_ids[t]);
            }
        }
    };
    std::vector<std::thread> threads;
    for (unsigned k = 1; k < kReaders; ++k) threads.emplace_back(work);
    work();
    for (std::thread& t : threads) t.join();
    for (std::optional<Car>& c : cars)
        if (c) lib.cars.push_back(std::move(*c));
    for (std::optional<Track>& t : tracks)
        if (t) lib.tracks.push_back(std::move(*t));
    by_name(lib.cars), by_name(lib.tracks);
    const std::string weather = (game_content.empty() ? content : game_content) + "/weather";
    for (const std::string& id : folders_in(weather)) {
        const std::string text = read_text(weather + "/" + id + "/weather.ini");
        if (text.empty()) continue;
        const auto name = ac::AcIni::parse(text).get("LAUNCHER", "NAME");
        lib.weathers.push_back({id, name && !name->empty() ? *name : from_folder(id)});
    }
    return lib;
}

Library with_catalog(const Library& library, const Library& catalog, const std::map<std::string, u64>& sizes) {
    Library out = library;
    std::set<std::string> cars, tracks;
    for (const Car& c : library.cars) cars.insert(lower(c.id));
    for (const Track& t : library.tracks) tracks.insert(lower(t.id));
    const auto size = [&](const std::string& key) {
        const auto s = sizes.find(key);
        return s == sizes.end() ? u64(0) : s->second;
    };
    for (const Car& c : catalog.cars) {
        if (cars.count(lower(c.id))) continue;
        Car more = c;
        more.here = false, more.bytes = size("cars/" + c.id), more.folder = catalog.content + "/cars/" + c.id;
        out.cars.push_back(std::move(more));
    }
    for (const Track& t : catalog.tracks) {
        if (tracks.count(lower(t.id))) continue;
        Track more = t;
        more.here = false, more.bytes = size("tracks/" + t.id), more.folder = catalog.content + "/tracks/" + t.id;
        out.tracks.push_back(std::move(more));
    }
    by_name(out.cars), by_name(out.tracks);
    return out;
}

std::vector<std::string> skin_ids(const std::string& car_folder) { return folders_in(car_folder + "/skins"); }

std::vector<Skin> car_skins(const std::string& car_folder) {
    std::vector<Skin> out;
    for (const std::string& id : folders_in(car_folder + "/skins")) {
        const std::string folder = car_folder + "/skins/" + id;
        std::string name = ac::ui_json_text(read_text(folder + "/ui_skin.json"), "skinname");
        out.push_back({id, name.empty() ? from_folder(id) : name, folder + "/preview.jpg", folder + "/livery.png"});
    }
    return out;
}

std::string content_folder(const std::string& folder) {
    std::string f = folder;
    if (const char* home = std::getenv("HOME"); home && (f == "~" || f.compare(0, 2, "~/") == 0)) f = home + f.substr(1);
    while (f.size() > 1 && (f.back() == '/' || f.back() == '\\')) f.pop_back();
    if (f.empty()) return {};
    for (const std::string& c : {f + "/content", f})
        if (gt3r::host_path_exists(c + "/cars") && gt3r::host_path_exists(c + "/tracks")) return c;
    return {};
}

void count_content(const std::string& content, int& cars, int& tracks) {
    const auto with_model = [&](const std::string& in) {
        const std::vector<std::string> all = folders_in(in);
        return int(std::count_if(all.begin(), all.end(), [&](const std::string& f) { return has_model(in + "/" + f); }));
    };
    cars = content.empty() ? 0 : with_model(content + "/cars"), tracks = content.empty() ? 0 : with_model(content + "/tracks");
}

std::vector<std::string> steam_libraries(const std::string& vdf) {
    // "path"		"/home/someone/Games"  (a backslash written twice)
    std::vector<std::string> out;
    for (size_t at = vdf.find("\"path\""); at != std::string::npos; at = vdf.find("\"path\"", at)) {
        at = vdf.find('"', at + 6);
        if (at == std::string::npos) break;
        std::string path;
        for (++at; at < vdf.size() && vdf[at] != '"'; ++at) {
            if (vdf[at] == '\\' && at + 1 < vdf.size()) ++at;
            path += vdf[at];
        }
        if (!path.empty()) out.push_back(path);
    }
    return out;
}

std::string find_install() {
    std::vector<std::string> steam;
    if (const char* home = std::getenv("HOME"))
        for (const char* at : {"/.local/share/Steam", "/.steam/steam", "/.var/app/com.valvesoftware.Steam/.local/share/Steam"})
            steam.push_back(std::string(home) + at);
    for (const char* var : {"ProgramFiles(x86)", "ProgramFiles"})
        if (const char* dir = std::getenv(var)) steam.push_back(std::string(dir) + "/Steam");
    for (const std::string& s : steam) {
        std::vector<std::string> libraries = steam_libraries(read_text(s + "/steamapps/libraryfolders.vdf"));
        libraries.insert(libraries.begin(), s);
        for (const std::string& l : libraries)
            if (const std::string game = l + "/steamapps/common/assettocorsa"; !content_folder(game).empty()) return game;
    }
    return {};
}

} // namespace openac::launcher
