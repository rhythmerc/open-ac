#include "openac/configs/repo.h"

#include "openac/base/json.h"

#include <mbedtls/sha1.h>

#include <algorithm>
#include <cctype>
#include <set>

namespace openac::configs {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool starts_with(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }
bool ends_with_nocase(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && lower(s.substr(s.size() - suffix.size())) == suffix;
}

std::string trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

// A track's or a car's id from a config's path ("config/tracks/imola.ini" -> "imola"); "" for a shared one.
std::string track_of(std::string_view path) {
    if (!starts_with(path, "config/tracks/")) return "";
    std::string_view rest = path.substr(14);
    if (rest.find('/') != std::string_view::npos) return "";
    if (const size_t dunder = rest.find("__"); dunder != std::string_view::npos) return std::string(rest.substr(0, dunder));
    if (!ends_with_nocase(rest, ".ini")) return "";
    return std::string(rest.substr(0, rest.size() - 4));
}
bool shared_car_folder(std::string_view path) {
    return starts_with(path, "config/cars/common/") || starts_with(path, "config/cars/generic/");
}
std::string car_of(std::string_view path) {
    if (!starts_with(path, "config/cars/") || shared_car_folder(path) || !ends_with_nocase(path, ".ini")) return "";
    const size_t slash = path.rfind('/');
    return std::string(path.substr(slash + 1, path.size() - slash - 1 - 4));
}

} // namespace

const Entry* Tree::find(std::string_view path) const {
    const std::string want = lower(path);
    for (const Entry& e : files)
        if (e.path.size() == want.size() && lower(e.path) == want) return &e;
    return nullptr;
}

std::string branch_commit(std::string_view text) {
    const auto doc = json::parse(text);
    return doc ? (*doc)["commit"]["sha"].as_string() : "";
}

std::optional<Tree> parse_tree(std::string_view text, const std::string& commit) {
    const auto doc = json::parse(text);
    if (!doc || !(*doc)["tree"].is_array()) return std::nullopt;
    Tree t;
    t.commit = commit;
    for (const json::Value& e : (*doc)["tree"].as_array()) {
        if (e["type"].as_string() != "blob") continue;
        const std::string& path = e["path"].as_string();
        if (!starts_with(path, "config/") && !starts_with(path, "textures/")) continue;
        t.files.push_back({path, e["sha"].as_string(), u64(e["size"].as_number())});
    }
    std::sort(t.files.begin(), t.files.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });
    return t;
}

std::string write_held(const Held& held) {
    json::Value files;
    for (const auto& [path, sha] : held.files) files.set(path, sha);
    if (files.is_null()) files = json::Value(json::Value::Object{});
    json::Value doc;
    doc.set("commit", held.commit);
    doc.set("files", files);
    if (!held.lfs.empty()) {
        json::Value lfs;
        for (const auto& [path, size] : held.lfs) lfs.set(path, double(size));
        doc.set("lfs", lfs);
    }
    return doc.write(1);
}

Held read_held(std::string_view text) {
    Held h;
    const auto doc = json::parse(text);
    if (!doc) return h;
    h.commit = (*doc)["commit"].as_string();
    for (const auto& [path, sha] : (*doc)["files"].as_object()) h.files[path] = sha.as_string();
    for (const auto& [path, size] : (*doc)["lfs"].as_object()) h.lfs[path] = u64(size.as_number());
    return h;
}

std::string write_tree(const Tree& tree) {
    json::Value files = json::Value(json::Value::Array{});
    for (const Entry& e : tree.files) files.push(json::Value(json::Value::Array{e.path, e.sha, double(e.size)}));
    json::Value doc;
    doc.set("commit", tree.commit);
    doc.set("files", files);
    return doc.write();
}

std::optional<Tree> read_tree(std::string_view text) {
    const auto doc = json::parse(text);
    if (!doc || !(*doc)["files"].is_array()) return std::nullopt;
    Tree t;
    t.commit = (*doc)["commit"].as_string();
    for (const json::Value& e : (*doc)["files"].as_array()) {
        const auto& a = e.as_array();
        if (a.size() == 3) t.files.push_back({a[0].as_string(), a[1].as_string(), u64(a[2].as_number())});
    }
    return t;
}

bool in_set(std::string_view path) { return starts_with(path, "config/") && !ends_with_nocase(path, ".kn5"); }

std::string blob_sha(ByteSpan data) {
    const std::string head = "blob " + std::to_string(data.size()) + std::string(1, '\0');
    mbedtls_sha1_context c;
    mbedtls_sha1_init(&c);
    mbedtls_sha1_starts(&c);
    mbedtls_sha1_update(&c, reinterpret_cast<const unsigned char*>(head.data()), head.size());
    mbedtls_sha1_update(&c, data.data(), data.size());
    unsigned char out[20];
    mbedtls_sha1_finish(&c, out);
    mbedtls_sha1_free(&c);
    static const char hex[] = "0123456789abcdef";
    std::string s;
    for (unsigned char b : out) s += hex[b >> 4], s += hex[b & 15];
    return s;
}

std::optional<u64> lfs_size(ByteSpan data) {
    const std::string_view text(reinterpret_cast<const char*>(data.data()), std::min<size_t>(data.size(), 1024));
    if (!starts_with(text, "version https://git-lfs")) return std::nullopt;
    const size_t at = text.find("\nsize ");
    if (at == std::string_view::npos) return std::nullopt;
    return u64(std::strtoull(std::string(text.substr(at + 6, 24)).c_str(), nullptr, 10));
}

Plan plan_update(const Tree& tree, const Held& held) {
    Plan p;
    std::set<std::string> tracks, cars;
    for (const Entry& e : tree.files) {
        const auto h = held.files.find(e.path);
        const bool wanted = in_set(e.path) || h != held.files.end();
        if (!wanted || (h != held.files.end() && h->second == e.sha)) continue;
        p.fetch.push_back(e), p.bytes += e.size;
        if (std::string t = track_of(e.path); !t.empty()) tracks.insert(t);
        if (std::string c = car_of(e.path); !c.empty()) cars.insert(c);
    }
    std::set<std::string> there;
    for (const Entry& e : tree.files) there.insert(e.path);
    for (const auto& [path, sha] : held.files)
        if (!there.count(path)) p.remove.push_back(path);
    p.tracks.assign(tracks.begin(), tracks.end());
    p.cars.assign(cars.begin(), cars.end());
    return p;
}

const Entry* track_config(const Tree& tree, std::string_view id) {
    return tree.find("config/tracks/" + std::string(id) + ".ini");
}

std::vector<Entry> track_extras(const Tree& tree, std::string_view text, const Held& held) {
    std::vector<Entry> out;
    std::set<std::string> seen;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(at, end - at);
        at = end + 1;
        if (const size_t c = line.find_first_of(";"); c != std::string_view::npos) line = line.substr(0, c);
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string_view values = line.substr(eq + 1);
        size_t v = 0;
        while (v <= values.size()) {
            size_t comma = values.find(',', v);
            if (comma == std::string_view::npos) comma = values.size();
            std::string name = trim(values.substr(v, comma - v));
            v = comma + 1;
            if (name.size() >= 2 && name.front() == '"' && name.back() == '"') name = name.substr(1, name.size() - 2);
            if (!ends_with_nocase(name, ".kn5") || name.find('/') != std::string::npos || name.find('\\') != std::string::npos) continue;
            const Entry* e = tree.find("config/tracks/" + name);
            if (!e || !seen.insert(e->path).second) continue;
            const auto h = held.files.find(e->path);
            if (h != held.files.end() && h->second == e->sha) continue;
            out.push_back(*e);
        }
    }
    return out;
}

int count_tracks(const Tree& tree) {
    int n = 0;
    for (const Entry& e : tree.files)
        if (starts_with(e.path, "config/tracks/") && e.path.find('/', 14) == std::string::npos && ends_with_nocase(e.path, ".ini")) ++n;
    return n;
}

int count_cars(const Tree& tree) {
    int n = 0;
    for (const Entry& e : tree.files)
        if (!car_of(e.path).empty()) ++n;
    return n;
}

std::string url_path(std::string_view path) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : path) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || c == '/') out += char(c);
        else out += '%', out += hex[c >> 4], out += hex[c & 15];
    }
    return out;
}

} // namespace openac::configs
