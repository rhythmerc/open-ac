#include "steam_cli.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#include <qrcodegen.hpp>

#include "formats/png_writer.h"
#include "openac/base/json.h"
#include "openac/base/user_data.h"
#include "openac/steam/client.h"
#include "openac/steam/depot.h"
#include "openac/steam/net.h"

namespace fs = std::filesystem;
using namespace openac;
using namespace openac::steam;

namespace openac::app {

namespace {

constexpr u32 kAssettoCorsa = 244210;

std::string steam_folder() { return user_data_folder() + "/steam"; }
std::string login_path() { return steam_folder() + "/login.json"; }
std::string manifest_cache() { return user_data_folder() + "/cache/steam/manifests"; }

bool read_file(const std::string& path, Bytes& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

bool write_file(const std::string& path, ByteSpan data) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return bool(f);
}

std::string text_of(const Bytes& b) { return std::string(b.begin(), b.end()); }

std::string megabytes(u64 bytes) {
    char s[32];
    std::snprintf(s, sizeof s, "%.1f MB", double(bytes) / 1e6);
    return s;
}

// --- the QR code ---

void print_qr(const std::string& url, const std::string& png) {
    const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(url.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int n = qr.getSize(), border = 2;
    auto dark = [&](int x, int y) { return x >= 0 && y >= 0 && x < n && y < n && qr.getModule(x, y); };
    // Two rows a line, light on dark as a terminal shows them: dark modules as spaces, light as full blocks.
    for (int y = -border; y < n + border; y += 2) {
        std::string line;
        for (int x = -border; x < n + border; ++x) {
            const bool top = !dark(x, y), bottom = !dark(x, y + 1);
            line += top && bottom ? "█" : top ? "▀" : bottom ? "▄" : " ";
        }
        std::printf("%s\n", line.c_str());
    }
    std::printf("%s\n", url.c_str());
    if (png.empty()) return;
    const int scale = 8, side = (n + 2 * 4) * scale;
    std::vector<u32> pixels(size_t(side) * side);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            pixels[size_t(y) * side + x] = dark(x / scale - 4, y / scale - 4) ? 0xff000000u : 0xffffffffu;
    if (write_file(png, gt3r::encode_png(u32(side), u32(side), pixels))) std::printf("(also in %s)\n", png.c_str());
    std::fflush(stdout);
}

// --- the kept login ---

bool save_login(const std::string& account, const std::string& token) {
    json::Value v;
    v.set("account", account);
    v.set("refresh_token", token);
    const std::string text = v.write(2);
    std::error_code ec;
    fs::create_directories(steam_folder(), ec);
    fs::remove(login_path(), ec);
    { std::ofstream(login_path()).close(); }
    fs::permissions(login_path(), fs::perms::owner_read | fs::perms::owner_write, ec); // the token is the account
    std::ofstream f(login_path(), std::ios::trunc);
    f << text;
    return bool(f);
}

bool load_login(std::string& account, std::string& token) {
    Bytes b;
    if (!read_file(login_path(), b)) return false;
    const std::optional<json::Value> v = json::parse(text_of(b));
    if (!v) return false;
    account = (*v)["account"].as_string();
    token = (*v)["refresh_token"].as_string();
    return !token.empty();
}

int login(const std::string& png) {
    // Steam closes a connection that has not logged on after about a minute; the login lives on at Steam's end, so
    // it is polled on a new connection. A code that ends is followed by a new one, for up to ten minutes.
    const auto give_up = std::chrono::steady_clock::now() + std::chrono::minutes(10);
    auto c = std::make_unique<Client>();
    std::string error;
    while (std::chrono::steady_clock::now() < give_up) {
        if (!c->connected()) {
            c = std::make_unique<Client>();
            if (!c->connect(error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        }
        Client::QrLogin qr;
        if (!c->begin_qr_login("open-ac", qr, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        std::printf("Scan this with the Steam app (Steam Guard, the QR code button):\n");
        print_qr(qr.challenge_url, png);
        std::string shown = qr.challenge_url;
        while (std::chrono::steady_clock::now() < give_up) {
            std::this_thread::sleep_for(std::chrono::milliseconds(int(qr.interval * 1000)));
            if (!c->connected()) {
                c = std::make_unique<Client>();
                if (!c->connect(error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
            }
            Client::QrResult r;
            if (!c->poll_qr_login(qr, r, error)) {
                if (!c->connected()) continue; // closed while asking: again on a new connection
                std::printf("That code ended (%s).\n", error.c_str());
                break;
            }
            if (r.approved) {
                if (!save_login(r.account_name, r.refresh_token))
                    return std::fprintf(stderr, "the login could not be kept in %s\n", login_path().c_str()), 1;
                const s64 expiry = token_expiry(r.refresh_token);
                std::printf("Logged in as %s; kept in %s (good for %lld days).\n", r.account_name.c_str(),
                            login_path().c_str(), (long long)((expiry - std::time(nullptr)) / 86400));
                return 0;
            }
            if (qr.challenge_url != shown) {
                std::printf("A new code:\n");
                print_qr(qr.challenge_url, png);
                shown = qr.challenge_url;
            }
        }
    }
    std::fprintf(stderr, "No one approved the login.\n");
    return 1;
}

// --- the account's depots ---

struct Depot {
    u32 id = 0;
    std::string name;
    u64 manifest = 0;
    u64 size = 0;
    u32 dlc_app = 0;
    bool owned = false;
    Bytes key;
};

struct Session {
    Client client;
    u32 app = kAssettoCorsa;
    std::vector<Depot> depots;
    std::vector<Client::ContentServer> servers;
};

bool open_session(Session& s, std::string& error) {
    std::string account, token;
    if (!load_login(account, token)) {
        error = "not logged in: open-ac --steam login";
        return false;
    }
    if (!s.client.connect(error) || !s.client.log_on(token, error)) return false;
    std::printf("Logged on as %s.\n", account.c_str());
    const std::vector<Client::License> licenses = s.client.licenses(error);
    if (licenses.empty()) return false;
    const std::map<u32, KeyValue> packages = s.client.package_info(licenses, error);
    // A depot is the account's when a package of its licenses lists it, or lists the DLC app it belongs to.
    std::set<u32> owned, owned_apps;
    for (const auto& [id, kv] : packages)
        for (const KeyValue& p : kv.children) {
            if (const KeyValue* d = p.find("depotids"))
                for (const KeyValue& one : d->children) owned.insert(u32(std::strtoul(one.value.c_str(), nullptr, 10)));
            if (const KeyValue* a = p.find("appids"))
                for (const KeyValue& one : a->children) owned_apps.insert(u32(std::strtoul(one.value.c_str(), nullptr, 10)));
        }
    std::printf("%zu licenses, %zu packages read: %zu depots, %zu apps.\n", licenses.size(), packages.size(),
                owned.size(), owned_apps.size());
    const std::map<u32, KeyValue> apps = s.client.app_info({s.app}, error);
    const auto app = apps.find(s.app);
    if (app == apps.end()) {
        if (error.empty()) error = "Steam sent no information for app " + std::to_string(s.app);
        return false;
    }
    const KeyValue* depots = app->second.at("appinfo/depots");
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
        s.depots.push_back(depot);
    }
    s.servers = s.client.content_servers(error);
    std::stable_sort(s.servers.begin(), s.servers.end(), [](const auto& a, const auto& b) { return a.load < b.load; });
    if (s.servers.empty()) {
        if (error.empty()) error = "Steam listed no content servers";
        return false;
    }
    return true;
}

// From the content servers, in turn until one answers 200.
HttpResponse cdn_get(Session& s, const std::string& path) {
    HttpResponse r;
    for (const Client::ContentServer& server : s.servers) {
        r = http_get((server.https ? "https://" : "http://") + server.host + path);
        if (r.status == 200) return r;
    }
    return r;
}

std::optional<Manifest> depot_manifest(Session& s, Depot& d, std::string& error) {
    if (d.key.empty()) {
        s32 result;
        const std::optional<Bytes> key = s.client.depot_key(s.app, d.id, result);
        if (!key) {
            error = "no key: " + Client::eresult_name(result);
            return std::nullopt;
        }
        d.key = *key;
    }
    const std::string cached = manifest_cache() + "/" + std::to_string(d.id) + "_" + std::to_string(d.manifest) + ".manifest";
    Bytes raw;
    if (!read_file(cached, raw)) {
        const u64 code = s.client.manifest_request_code(s.app, d.id, d.manifest, "public", error);
        if (!code) return std::nullopt;
        const HttpResponse r = cdn_get(s, "/depot/" + std::to_string(d.id) + "/manifest/" + std::to_string(d.manifest) +
                                              "/5/" + std::to_string(code));
        if (r.status != 200) {
            error = "manifest: " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error);
            return std::nullopt;
        }
        raw = r.body;
        write_file(cached, raw);
    }
    try {
        return read_manifest(raw, d.key);
    } catch (const std::exception& e) {
        error = e.what();
        return std::nullopt;
    }
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The second folder under content/<kind>/ of each file: the cars or tracks a manifest has.
std::set<std::string> items(const Manifest& m, const std::string& kind) {
    std::set<std::string> out;
    const std::string prefix = "content/" + kind + "/";
    for (const ManifestFile& f : m.files) {
        const std::string p = lower(f.path);
        if (p.compare(0, prefix.size(), prefix) != 0) continue;
        const size_t end = p.find('/', prefix.size());
        if (end != std::string::npos) out.insert(f.path.substr(prefix.size(), end - prefix.size()));
    }
    return out;
}

int list() {
    Session s;
    std::string error;
    if (!open_session(s, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    std::printf("%zu content servers (cell %u):\n", s.servers.size(), s.client.cell_id());
    for (const Client::ContentServer& c : s.servers)
        std::printf("  %s %s load %d%s\n", c.host.c_str(), c.type.c_str(), c.load, c.https ? " https" : "");
    // Steam's own answer for each depot with files: its key given, or refused.
    std::printf("\n%-8s %-8s %-6s %-14s %10s  %s\n", "depot", "dlc", "owned", "key", "size", "name");
    for (Depot& d : s.depots) {
        std::string key = "-";
        if (d.manifest) {
            s32 result;
            const std::optional<Bytes> k = s.client.depot_key(s.app, d.id, result);
            key = k ? "given" : Client::eresult_name(result);
            if (k) d.key = *k;
        }
        std::printf("%-8u %-8s %-6s %-14s %10s  %s\n", d.id, d.dlc_app ? std::to_string(d.dlc_app).c_str() : "-",
                    d.owned ? "yes" : "no", key.c_str(), megabytes(d.size).c_str(), d.name.c_str());
    }
    std::printf("\n");
    size_t cars = 0, tracks = 0;
    for (Depot& d : s.depots) {
        if (!d.owned || !d.manifest || d.key.empty()) continue;
        const auto t0 = std::chrono::steady_clock::now();
        const std::optional<Manifest> m = depot_manifest(s, d, error);
        if (!m) {
            std::printf("depot %u: %s\n", d.id, error.c_str());
            continue;
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const std::set<std::string> c = items(*m, "cars"), t = items(*m, "tracks");
        cars += c.size();
        tracks += t.size();
        std::printf("depot %u (%s): manifest %llu, %zu files, %s; %zu cars, %zu tracks (%.0f ms)\n", d.id, d.name.c_str(),
                    (unsigned long long)d.manifest, m->files.size(), megabytes(m->original_size).c_str(), c.size(),
                    t.size(), ms);
        std::string names;
        for (const std::string& n : c) names += (names.empty() ? "" : " ") + n;
        if (!names.empty()) std::printf("  cars: %s\n", names.c_str());
        names.clear();
        for (const std::string& n : t) names += (names.empty() ? "" : " ") + n;
        if (!names.empty()) std::printf("  tracks: %s\n", names.c_str());
    }
    std::printf("\nIn all: %zu cars, %zu tracks in the owned depots.\n", cars, tracks);
    return 0;
}

// Every owned depot's files under a path, with the depot each is in.
int files(const std::string& prefix_in) {
    Session s;
    std::string error;
    if (!open_session(s, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    std::string prefix = lower(prefix_in);
    while (!prefix.empty() && prefix.back() == '/') prefix.pop_back();
    prefix += '/';
    for (Depot& d : s.depots) {
        if (!d.owned || !d.manifest) continue;
        const std::optional<Manifest> m = depot_manifest(s, d, error);
        if (!m) continue;
        for (const ManifestFile& f : m->files)
            if (!f.is_folder() && lower(f.path).compare(0, prefix.size(), prefix) == 0)
                std::printf("%-8u %12llu  %s\n", d.id, (unsigned long long)f.size, f.path.c_str());
    }
    return 0;
}

// --- one item's files ---

struct Job {
    const ManifestFile* file;
    const Depot* depot;
};

int fetch(const std::string& prefix_in, const std::string& out_folder, const std::string& compare, int threads_wanted) {
    if (out_folder.empty()) return std::fprintf(stderr, "--out <folder> is needed\n"), 1;
    Session s;
    std::string error;
    if (!open_session(s, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    std::string prefix = lower(prefix_in);
    while (!prefix.empty() && prefix.back() == '/') prefix.pop_back();
    prefix += '/';

    // Each owned depot's files under the path; a path in more than one depot taken from the last (the DLC's).
    std::vector<Manifest> manifests;
    std::map<std::string, Job> files;
    for (Depot& d : s.depots) {
        if (!d.owned || !d.manifest) continue;
        std::optional<Manifest> m = depot_manifest(s, d, error);
        if (!m) {
            std::printf("depot %u: %s\n", d.id, error.c_str());
            continue;
        }
        manifests.push_back(std::move(*m));
    }
    size_t at = 0;
    for (Depot& d : s.depots) {
        if (!d.owned || !d.manifest) continue;
        if (at >= manifests.size() || manifests[at].depot != d.id) continue;
        for (const ManifestFile& f : manifests[at].files)
            if (!f.is_folder() && lower(f.path).compare(0, prefix.size(), prefix) == 0) {
                if (files.count(lower(f.path)))
                    std::printf("%s: in depot %u and %u; %u's taken\n", f.path.c_str(), files[lower(f.path)].depot->id,
                                d.id, d.id);
                files[lower(f.path)] = {&f, &d};
            }
        ++at;
    }
    if (files.empty()) return std::fprintf(stderr, "no owned depot has files under %s\n", prefix_in.c_str()), 1;
    u64 total = 0;
    size_t chunk_count = 0;
    std::set<u32> from;
    for (const auto& [_, j] : files) {
        total += j.file->size;
        chunk_count += j.file->chunks.size();
        from.insert(j.depot->id);
    }
    std::printf("%zu files, %s in %zu chunks, from depot", files.size(), megabytes(total).c_str(), chunk_count);
    for (u32 d : from) std::printf(" %u", d);
    std::printf("\n");

    // Every chunk on `threads_wanted` threads, each with its own kept-alive connection; files written as they complete.
    struct Task {
        const Job* job;
        const ChunkRef* chunk;
    };
    std::vector<Task> tasks;
    std::map<const ManifestFile*, Bytes> buffers;
    std::map<const ManifestFile*, size_t> left;
    for (const auto& [_, j] : files) {
        buffers[j.file].resize(size_t(j.file->size));
        left[j.file] = j.file->chunks.size();
        for (const ChunkRef& c : j.file->chunks) tasks.push_back({&j, &c});
    }
    if (std::getenv("OPENAC_STEAM_TRACE") && !tasks.empty()) // one chunk's URL, to compare with other HTTP clients
        std::printf("a chunk: https://%s/depot/%u/chunk/%s\n", s.servers[0].host.c_str(), tasks[0].job->depot->id,
                    hex(tasks[0].chunk->sha).c_str());
    std::atomic<size_t> next{0};
    std::atomic<u64> fetched{0}, downloaded{0}, get_us{0}, decode_us{0};
    std::mutex done_mutex;
    std::vector<std::string> failures;
    size_t written = 0, bad = 0;
    auto finish = [&](const ManifestFile* f) { // with done_mutex held
        Bytes& b = buffers[f];
        if (sha1(b) != f->sha) {
            failures.push_back(f->path + ": its SHA-1 differs from the manifest's");
            ++bad;
        } else if (!write_file(out_folder + "/" + f->path, b)) {
            failures.push_back(f->path + ": could not be written");
            ++bad;
        } else {
            ++written;
        }
        Bytes().swap(b);
    };
    for (const auto& [_, j] : files) // empty files: no chunks
        if (j.file->chunks.empty()) finish(j.file);
    const auto t0 = std::chrono::steady_clock::now();
    auto worker = [&](size_t) {
        std::map<std::string, std::unique_ptr<HttpClient>> conns;
        for (size_t i; (i = next.fetch_add(1)) < tasks.size();) {
            const Task& t = tasks[i];
            Bytes plain;
            std::string why;
            for (size_t attempt = 0; attempt < s.servers.size() * 2 && plain.empty(); ++attempt) {
                // All on the first server (the least loaded), the others in turn when it fails.
                const Client::ContentServer& server = s.servers[(attempt / 2) % s.servers.size()];
                auto& conn = conns[server.host];
                if (!conn) conn = std::make_unique<HttpClient>(server.host, server.https ? 443 : 80, server.https);
                const auto g0 = std::chrono::steady_clock::now();
                const HttpResponse r =
                    conn->get("/depot/" + std::to_string(t.job->depot->id) + "/chunk/" + hex(t.chunk->sha));
                get_us += u64(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - g0).count());
                if (r.status != 200) {
                    why = server.host + ": " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error);
                    continue;
                }
                downloaded += r.body.size();
                const auto d0 = std::chrono::steady_clock::now();
                try {
                    plain = read_chunk(r.body, t.job->depot->key, *t.chunk);
                } catch (const std::exception& e) {
                    why = e.what();
                }
                decode_us += u64(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - d0).count());
            }
            std::lock_guard lock(done_mutex);
            if (plain.empty()) {
                failures.push_back(t.job->file->path + ": a chunk: " + why);
                continue;
            }
            Bytes& b = buffers[t.job->file];
            if (t.chunk->offset + plain.size() <= b.size())
                std::memcpy(b.data() + t.chunk->offset, plain.data(), plain.size());
            fetched += plain.size();
            if (--left[t.job->file] == 0) finish(t.job->file);
        }
    };
    std::vector<std::thread> threads;
    for (int i = 0; i < threads_wanted; ++i) threads.emplace_back(worker, i);
    for (std::thread& t : threads) t.join();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("Fetched %s (%s over the wire) in %.1f s, %.1f MB/s; %zu files written to %s, %zu failed.\n",
                megabytes(fetched).c_str(), megabytes(downloaded).c_str(), seconds, double(downloaded) / 1e6 / seconds,
                written, out_folder.c_str(), bad + (failures.size() - bad));
    std::printf("Summed over threads: %.1f s waiting on the servers, %.1f s decrypting and decompressing.\n",
                double(get_us) / 1e6, double(decode_us) / 1e6);
    for (const std::string& f : failures) std::printf("  %s\n", f.c_str());

    if (!compare.empty()) {
        // Byte for byte against the install: the same files, and any the install has that the depots do not.
        size_t same = 0, differ = 0, missing = 0;
        std::set<std::string> from_steam;
        for (const auto& [key, j] : files) {
            from_steam.insert(key);
            Bytes mine, theirs;
            if (!read_file(compare + "/" + j.file->path, theirs)) {
                std::printf("  not in the install: %s\n", j.file->path.c_str());
                ++missing;
                continue;
            }
            read_file(out_folder + "/" + j.file->path, mine);
            if (mine == theirs) ++same;
            else {
                std::printf("  differs: %s\n", j.file->path.c_str());
                ++differ;
            }
        }
        size_t extra = 0;
        const fs::path root = fs::path(compare) / prefix_in;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); ++it) {
            if (!it->is_regular_file()) continue;
            const std::string rel = lower(fs::relative(it->path(), compare).generic_string());
            if (!from_steam.count(rel)) {
                if (extra < 20) std::printf("  only in the install: %s\n", rel.c_str());
                ++extra;
            }
        }
        std::printf("Against %s: %zu identical, %zu differ, %zu not there; %zu files only in the install.\n",
                    compare.c_str(), same, differ, missing, extra);
        if (differ || missing) return 1;
    }
    return failures.empty() ? 0 : 1;
}

} // namespace

int steam_cli(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "open-ac --steam login | list | fetch <path> --out <folder> [--compare <install>] | logout\n");
        return 1;
    }
    const std::string what = argv[2];
    std::string png, out, compare, path;
    u32 app = kAssettoCorsa;
    int threads = 8;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--qr-png" && i + 1 < argc) png = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--compare" && i + 1 < argc) compare = argv[++i];
        else if (a == "--app" && i + 1 < argc) app = u32(std::strtoul(argv[++i], nullptr, 10));
        else if (a == "--threads" && i + 1 < argc) threads = std::max(1, std::atoi(argv[++i]));
        else if (path.empty()) path = a;
    }
    if (user_data_folder().empty()) return std::fprintf(stderr, "no folder for the app's own files\n"), 1;
    if (app != kAssettoCorsa) std::printf("(app %u)\n", app);
    if (what == "login") return login(png);
    if (what == "logout") {
        std::error_code ec;
        fs::remove(login_path(), ec);
        std::printf("Forgotten.\n");
        return 0;
    }
    if (what == "list") return list();
    if (what == "files") {
        if (path.empty()) return std::fprintf(stderr, "files: which path (content/cars/<car>)?\n"), 1;
        return files(path);
    }
    if (what == "fetch") {
        if (path.empty()) return std::fprintf(stderr, "fetch: which path (content/cars/<car>)?\n"), 1;
        return fetch(path, out, compare, threads);
    }
    std::fprintf(stderr, "--steam %s: not a command\n", what.c_str());
    return 1;
}

} // namespace openac::app
