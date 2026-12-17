#include "openac/formats/traffic_lanes.h"

#include "openac/formats/traffic_planner.h"
#include "openac/formats/zip.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace openac {

namespace {

uint32_t u32_at(const gt3r::Bytes& b, size_t at) {
    return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}
float f32_at(const gt3r::Bytes& b, size_t at) {
    const uint32_t v = u32_at(b, at);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

std::string trim(const std::string& s) {
    size_t a = 0, z = s.size();
    while (a < z && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
    while (z > a && (s[z - 1] == ' ' || s[z - 1] == '\t' || s[z - 1] == '\r')) --z;
    return s.substr(a, z - a);
}

// A value as YAML spells it plainly here: quotes taken off, a comment after " #" left out.
std::string scalar(std::string v) {
    v = trim(v);
    if (v.size() >= 2 && (v[0] == '"' || v[0] == '\'') && v.back() == v[0]) return v.substr(1, v.size() - 2);
    const size_t hash = v.find(" #");
    return hash == std::string::npos ? v : trim(v.substr(0, hash));
}

TrafficLanes::Signal signal_of(const std::string& v) {
    if (v == "Left") return TrafficLanes::Signal::left;
    if (v == "Right") return TrafficLanes::Signal::right;
    return TrafficLanes::Signal::none;
}

// config.yml as written: Track, Author, Version; Splines, a list of lanes, each with Name, ConnectEnd ("<lane>@<point>"),
// IndicateEnd and its distances, and Junctions, a list of Name, Start (a point of this lane), End ("<lane>@<point>"),
// Probability, IndicateWhenTaken/WhenNotTaken and their distances. Read by indentation: a list item at the first
// item's column is a lane, one further in a junction.
struct ConfigJunction {
    std::string name, end;
    int start = -1;
    float chance = 0, before = 75, after = 50;
    TrafficLanes::Signal taken = TrafficLanes::Signal::none, not_taken = TrafficLanes::Signal::none;
};
struct ConfigLane {
    std::string name, connect_end;
    TrafficLanes::Signal end_signal = TrafficLanes::Signal::none;
    float end_before = 150, end_after = 10;
    std::vector<ConfigJunction> junctions;
};
struct Config {
    std::string track, author;
    int version = 0;
    std::vector<ConfigLane> lanes;
};

Config parse_config(const std::string& text) {
    Config c;
    int lane_column = -1; // the column of a lane's keys (its item's dash + 2)
    bool in_splines = false;
    size_t at = 0;
    while (at <= text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(at, nl - at);
        at = nl + 1;
        size_t col = line.find_first_not_of(" \t");
        if (col == std::string::npos || line[col] == '#') continue;
        bool item = false;
        if (line[col] == '-' && (col + 1 == line.size() || line[col + 1] == ' ')) {
            item = true;
            const size_t key = line.find_first_not_of(' ', col + 1);
            if (key == std::string::npos) continue;
            col = key;
        }
        const size_t colon = line.find(':', col);
        if (colon == std::string::npos) continue;
        const std::string key = trim(line.substr(col, colon - col)), value = scalar(line.substr(colon + 1));
        const int column = int(col);

        if (column == 0 && !item) {
            in_splines = key == "Splines";
            if (key == "Track") c.track = value;
            else if (key == "Author") c.author = value;
            else if (key == "Version") c.version = std::atoi(value.c_str());
            continue;
        }
        if (!in_splines) continue;
        if (item && (lane_column < 0 || column <= lane_column)) {
            lane_column = column;
            c.lanes.emplace_back();
        } else if (item) {
            if (c.lanes.empty()) continue;
            c.lanes.back().junctions.emplace_back();
        }
        if (c.lanes.empty()) continue;
        ConfigLane& lane = c.lanes.back();
        if (column <= lane_column) {
            if (key == "Name") lane.name = value;
            else if (key == "ConnectEnd") lane.connect_end = value;
            else if (key == "IndicateEnd") lane.end_signal = signal_of(value);
            else if (key == "IndicateEndDistancePre") lane.end_before = std::strtof(value.c_str(), nullptr);
            else if (key == "IndicateEndDistancePost") lane.end_after = std::strtof(value.c_str(), nullptr);
        } else if (!lane.junctions.empty()) {
            ConfigJunction& j = lane.junctions.back();
            if (key == "Name") j.name = value;
            else if (key == "Start") j.start = std::atoi(value.c_str());
            else if (key == "End") j.end = value;
            else if (key == "Probability") j.chance = std::strtof(value.c_str(), nullptr);
            else if (key == "IndicateWhenTaken") j.taken = signal_of(value);
            else if (key == "IndicateWhenNotTaken") j.not_taken = signal_of(value);
            else if (key == "IndicateDistancePre") j.before = std::strtof(value.c_str(), nullptr);
            else if (key == "IndicateDistancePost") j.after = std::strtof(value.c_str(), nullptr);
        }
    }
    return c;
}

std::nullopt_t fail(std::string* error, const std::string& why) {
    if (error) *error = why;
    return std::nullopt;
}

} // namespace

int TrafficLanes::lane_named(const std::string& name) const {
    for (size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].name == name) return int(i);
    return -1;
}

std::optional<TrafficLanes::Lane> parse_traffic_lane(const gt3r::Bytes& b, const std::string& name) {
    if (b.size() < 8) return std::nullopt;
    const int32_t version = int32_t(u32_at(b, 0));
    const uint32_t count = u32_at(b, 4);
    if (count < 2) return std::nullopt;
    TrafficLanes::Lane lane;
    lane.name = name;
    lane.points.resize(count);
    if (version == -1) {
        // Each point 20 bytes: f32 x, y, z, radius, camber.
        if (b.size() < 8 + size_t(count) * 20) return std::nullopt;
        for (uint32_t i = 0; i < count; ++i) {
            const size_t at = 8 + size_t(i) * 20;
            lane.points[i] = {{f32_at(b, at), f32_at(b, at + 4), f32_at(b, at + 8)}, f32_at(b, at + 12), f32_at(b, at + 16)};
        }
    } else if (version == 7) {
        // docs/formats/assetto_corsa.md "fast_lane.ai": 16 bytes, the points (20 bytes each), the count again and each
        // point's 18 values: the 5th the radius, the 8th the camber and the 9th its side (1 or -1).
        const size_t more = 16 + size_t(count) * 20;
        if (b.size() < more + 4 + size_t(count) * 72 || u32_at(b, more) != count) return std::nullopt;
        for (uint32_t i = 0; i < count; ++i) {
            const size_t at = 16 + size_t(i) * 20, extra = more + 4 + size_t(i) * 72;
            lane.points[i] = {{f32_at(b, at), f32_at(b, at + 4), f32_at(b, at + 8)}, f32_at(b, extra + 16),
                              f32_at(b, extra + 28) * f32_at(b, extra + 32)};
        }
    } else {
        return std::nullopt;
    }
    for (auto& p : lane.points) {
        for (float v : p.position)
            if (!std::isfinite(v)) return std::nullopt;
        if (!std::isfinite(p.radius)) p.radius = 1000;
        if (!std::isfinite(p.camber)) p.camber = 0;
    }
    // A lane that doesn't come round may end anywhere: a last point with no bend of its own counts as straight.
    if (lane.points.back().radius < 1) lane.points.back().radius = 1000;
    const auto &a = lane.points.front().position, &z = lane.points.back().position;
    lane.loop = std::hypot(a[0] - z[0], a[1] - z[1], a[2] - z[2]) < 50;
    return lane;
}

std::optional<TrafficLanes> parse_traffic_package(const gt3r::Bytes& aip, std::string* error) {
    const auto entries = read_zip(aip);
    if (!entries) return fail(error, "not a zip archive");
    std::vector<std::pair<std::string, gt3r::Bytes>> files;
    for (const ZipEntry& e : *entries) {
        const size_t slash = e.name.find_last_of('/');
        files.emplace_back(slash == std::string::npos ? e.name : e.name.substr(slash + 1), e.data);
    }
    auto out = parse_traffic_files(files, error);
    if (out) out->kind = TrafficLanes::Kind::package;
    return out;
}

std::optional<TrafficLanes> parse_traffic_files(const std::vector<std::pair<std::string, gt3r::Bytes>>& files, std::string* error) {
    TrafficLanes out;
    out.kind = TrafficLanes::Kind::files;
    Config config;
    for (const auto& [base, data] : files) {
        if (base == "config.yml") {
            config = parse_config(std::string(data.begin(), data.end()));
        } else if (base.size() > 3 && base.compare(base.size() - 3, 3, ".ai") == 0) {
            auto lane = parse_traffic_lane(data, base);
            if (!lane) return fail(error, "lane " + base + " does not read");
            out.lanes.push_back(std::move(*lane));
        }
    }
    if (out.lanes.empty()) return fail(error, "no lane file (*.ai) in the package");
    out.track = config.track, out.author = config.author, out.version = config.version;

    // "<lane>@<point>"
    auto place = [&](const std::string& spec, int& lane, int& point) {
        const size_t at = spec.rfind('@');
        if (at == std::string::npos) return false;
        lane = out.lane_named(spec.substr(0, at));
        point = std::atoi(spec.c_str() + at + 1);
        return lane >= 0 && point >= 0 && point < int(out.lanes[lane].points.size());
    };
    for (const ConfigLane& cl : config.lanes) {
        const int from = out.lane_named(cl.name);
        if (from < 0) return fail(error, "config.yml names a lane not in the package: " + cl.name);
        if (!cl.connect_end.empty()) {
            TrafficLanes::Junction j;
            j.name = cl.name + " end";
            j.from_lane = from, j.from_point = int(out.lanes[from].points.size()) - 1;
            if (!place(cl.connect_end, j.to_lane, j.to_point))
                return fail(error, cl.name + "'s ConnectEnd is not a lane's point: " + cl.connect_end);
            j.lane_end = true;
            j.when_taken = cl.end_signal, j.signal_before = cl.end_before, j.signal_after = cl.end_after;
            out.junctions.push_back(j);
        }
        for (const ConfigJunction& cj : cl.junctions) {
            TrafficLanes::Junction j;
            j.name = cj.name;
            j.from_lane = from, j.from_point = cj.start;
            if (cj.start < 0 || cj.start >= int(out.lanes[from].points.size()))
                return fail(error, "junction " + cj.name + " starts past its lane's end");
            if (!place(cj.end, j.to_lane, j.to_point))
                return fail(error, "junction " + cj.name + " ends at no lane's point: " + cj.end);
            j.chance = std::clamp(cj.chance, 0.0f, 1.0f);
            j.when_taken = cj.taken, j.when_not_taken = cj.not_taken;
            j.signal_before = cj.before, j.signal_after = cj.after;
            out.junctions.push_back(j);
        }
    }
    return out;
}

namespace {

bool lane_file_name(const std::string& name) {
    // fast_lane*.ai, as a traffic server takes them (any case: a folder copied from Windows)
    std::string l = name;
    for (char& c : l) c = char(std::tolower(static_cast<unsigned char>(c)));
    return l.size() >= 12 && l.compare(0, 9, "fast_lane") == 0 && l.compare(l.size() - 3, 3, ".ai") == 0;
}

} // namespace

int traffic_lane_files(const std::string& folder, bool* config) {
    int n = 0;
    if (config) *config = false;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder)) {
        if (e.dir) continue;
        if (lane_file_name(e.name)) ++n;
        else if (config && e.name == "config.yml") *config = true;
    }
    return n;
}

std::optional<TrafficLanes> read_traffic_folder(const std::string& folder, std::string* error) {
    // In the order a server reads them (by name), config.yml first.
    std::vector<std::pair<std::string, gt3r::Bytes>> files;
    std::vector<std::string> names;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
        if (!e.dir && (lane_file_name(e.name) || e.name == "config.yml")) names.push_back(e.name);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        return (a == "config.yml") != (b == "config.yml") ? a == "config.yml" : a < b;
    });
    for (const std::string& n : names) {
        auto bytes = gt3r::read_host_file(folder + "/" + n);
        if (!bytes) return fail(error, "cannot read " + folder + "/" + n);
        files.emplace_back(n, std::move(*bytes));
    }
    if (names.empty()) return fail(error, "no lane file (fast_lane*.ai) in " + folder);
    auto out = parse_traffic_files(files, error);
    if (out) out->from = folder;
    return out;
}

std::optional<TrafficLanes> read_traffic_path(const std::string& path, std::string* error) {
    if (gt3r::host_is_directory(path)) return read_traffic_folder(path, error);
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) return fail(error, "cannot read " + path);
    std::string l = path;
    for (char& c : l) c = char(std::tolower(static_cast<unsigned char>(c)));
    const auto ends = [&](const char* e) { const size_t n = std::strlen(e); return l.size() >= n && l.compare(l.size() - n, n, e) == 0; };
    std::optional<TrafficLanes> out;
    if (ends(".json")) {
        out = parse_traffic_planner(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()), error);
    } else if (ends(".ai")) {
        const size_t slash = path.find_last_of('/');
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        auto lane = parse_traffic_lane(*bytes, name);
        if (!lane) return fail(error, path + " is not a lane file");
        out.emplace();
        out->kind = TrafficLanes::Kind::racing_line;
        out->lanes.push_back(std::move(*lane));
    } else {
        out = parse_traffic_package(*bytes, error);
    }
    if (out) out->from = path;
    return out;
}

std::vector<TrafficPlace> traffic_places(const std::vector<std::string>& traffic, const std::vector<std::string>& ai,
                                         const std::vector<std::string>& data) {
    using K = TrafficLanes::Kind;
    std::vector<TrafficPlace> out;
    const auto add = [&](K kind, const std::string& path, bool players) {
        for (const TrafficPlace& p : out)
            if (p.kind == kind && p.path == path) return; // (a track of one layout: its ai folder is the track's)
        out.push_back({kind, path, players});
    };
    for (const std::string& d : traffic) add(K::package, d + "/fast_lane.aip", true);
    for (const std::string& d : ai) add(K::package, d + "/fast_lane.aip", false);
    for (const std::string& d : traffic) add(K::files, d, true);
    for (const std::string& d : ai) add(K::files, d, false);
    for (const std::string& d : traffic) add(K::planner, d + "/traffic.json", true);
    for (const std::string& d : data) add(K::planner, d + "/traffic.json", false);
    if (!ai.empty()) add(K::racing_line, ai.front() + "/fast_lane.ai", false);
    return out;
}

namespace {

// Whether `p` is there: for lane files in the player's traffic folder any fast_lane*.ai; in a track's ai folder a
// config.yml or more than one (one alone is the racing line, which comes last).
bool place_there(const TrafficPlace& p) {
    if (p.kind != TrafficLanes::Kind::files) return gt3r::host_path_exists(p.path) && !gt3r::host_is_directory(p.path);
    bool config = false;
    const int n = traffic_lane_files(p.path, &config);
    return p.players ? n > 0 : n > 0 && (config || n > 1);
}

} // namespace

std::optional<TrafficPlace> find_traffic_lanes(const std::vector<TrafficPlace>& places) {
    for (const TrafficPlace& p : places)
        if (place_there(p)) return p;
    return std::nullopt;
}

std::optional<TrafficLanes> read_traffic_lanes(const std::vector<TrafficPlace>& places, std::string* error) {
    const auto found = find_traffic_lanes(places);
    if (!found) {
        std::string looked;
        for (const TrafficPlace& p : places)
            if (p.kind == TrafficLanes::Kind::files) looked += (looked.empty() ? "" : ", ") + p.path;
        return fail(error, "no traffic lanes (fast_lane.aip, lane files, traffic.json or a racing line) in " + looked);
    }
    auto out = read_traffic_path(found->path, error);
    if (out) out->kind = found->kind;
    return out;
}

std::string traffic_folder(const std::string& track_root) {
    std::string f = track_root;
    while (f.size() > 1 && f.back() == '/') f.pop_back();
    const size_t a = f.rfind('/');
    if (a == std::string::npos) return "../traffic/" + f;
    const std::string id = f.substr(a + 1), tracks = f.substr(0, a);
    const size_t b = tracks.rfind('/');
    return (b == std::string::npos ? std::string(".") : tracks.substr(0, b)) + "/traffic/" + id;
}

std::string lanes_credit(const TrafficLanes& lanes) {
    double metres = 0;
    for (const TrafficLanes::Lane& lane : lanes.lanes)
        for (size_t i = 1; i < lane.points.size(); ++i) {
            const auto& a = lane.points[i - 1].position;
            const auto& b = lane.points[i].position;
            metres += std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
        }
    const size_t n = lanes.lanes.size();
    const std::string km = std::to_string(int(std::lround(metres / 1000))) + " km";
    if (lanes.kind == TrafficLanes::Kind::racing_line) return "The racing line \xC2\xB7 " + km;
    std::string line = std::to_string(n) + (n == 1 ? " lane, " : " lanes, ") + std::to_string(int(std::lround(metres / 1000))) + " km";
    return lanes.author.empty() ? line : "Lanes by " + lanes.author + " \xC2\xB7 " + line;
}

} // namespace openac
