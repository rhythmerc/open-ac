#include "openac/update/updater.h"

#include "openac/base/json.h"
#include "openac/base/user_data.h"

#include <mbedtls/sha256.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace openac::update {

namespace fs = std::filesystem;

namespace {

std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

u64 size_of(const fs::path& p) {
    std::error_code ec;
    const auto n = fs::file_size(p, ec);
    return ec ? 0 : u64(n);
}

// The file's SHA-256 in lower-case hex; "" when it cannot be read.
std::string sha256_of(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    std::vector<char> buf(1 << 16);
    while (f) {
        f.read(buf.data(), std::streamsize(buf.size()));
        if (f.gcount() > 0) mbedtls_sha256_update(&c, reinterpret_cast<const unsigned char*>(buf.data()), size_t(f.gcount()));
    }
    unsigned char sum[32];
    mbedtls_sha256_finish(&c, sum);
    mbedtls_sha256_free(&c);
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (unsigned char b : sum) out += hex[b >> 4], out += hex[b & 15];
    return out;
}

json::Value release_json(const Release& r) {
    json::Value v;
    v.set("tag", r.tag), v.set("name", r.name), v.set("notes", r.notes), v.set("page", r.page);
    return v;
}

Release release_of(const json::Value& v) {
    Release r;
    r.tag = v["tag"].as_string();
    r.version = Version::parse(r.tag);
    r.name = v["name"].as_string(), r.notes = v["notes"].as_string(), r.page = v["page"].as_string();
    r.preview = !r.version.pre.empty();
    return r;
}

} // namespace

std::string file_sha256(const std::string& path) { return sha256_of(path); }

const char* name_of(Updater::Channel c) {
    switch (c) {
    case Updater::Channel::Previews: return "previews";
    case Updater::Channel::Off: return "off";
    default: return "releases";
    }
}

bool from_name(const std::string& name, Updater::Channel& to) {
    for (auto c : {Updater::Channel::Releases, Updater::Channel::Previews, Updater::Channel::Off})
        if (name == name_of(c)) {
            to = c;
            return true;
        }
    return false;
}

std::string default_folder() {
    const std::string d = user_data_folder();
    return d.empty() ? std::string() : d + "/update";
}

u64 Updater::room_for(u64 size, Build build) { return build == Build::Quest ? size * 2 : size + size / 10 + (16u << 20); }

Updater::Updater(Options options) : o_(std::move(options)) {
    std::error_code ec;
    fs::create_directories(o_.folder, ec);
    // update.json: {"channel": "releases", "downloaded": {"tag", "name", "notes", "page"}}
    if (const auto doc = json::parse(read_text(fs::path(o_.folder) / "update.json")); doc && doc->is_object()) {
        from_name((*doc)["channel"].as_string(), s_.channel);
        if ((*doc)["downloaded"].is_object()) downloaded_ = release_of((*doc)["downloaded"]);
    }
    // Started on the version last downloaded: the update went in. Its notes are shown once; its files are not needed.
    if (downloaded_ && downloaded_->version.valid && !(o_.have < downloaded_->version)) {
        if (downloaded_->version == o_.have) s_.updated = downloaded_;
        downloaded_.reset();
        for (const auto& e : fs::directory_iterator(o_.folder, ec))
            if (e.path().filename() != "update.json") fs::remove(e.path(), ec);
        save_locked();
    }
    want_look_ = o_.check_at_start && s_.channel != Channel::Off && o_.build != Build::None;
    thread_ = std::thread([this] { run(); });
}

Updater::~Updater() {
    {
        std::lock_guard lock(m_);
        quit_ = true;
        stop_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Updater::look() {
    std::lock_guard lock(m_);
    if (s_.channel == Channel::Off || o_.build == Build::None || s_.get == Get::Going) return;
    want_look_ = true;
    s_.look = Look::Looking, changed_locked();
    wake_.notify_all();
}

void Updater::download() {
    std::lock_guard lock(m_);
    if (!s_.release || s_.get == Get::Going || s_.get == Get::Done) return;
    want_download_ = true;
    stop_ = false;
    s_.get = Get::Going, s_.why.clear(), changed_locked();
    wake_.notify_all();
}

void Updater::cancel() {
    std::lock_guard lock(m_);
    want_download_ = false;
    stop_ = true;
    if (s_.get == Get::Going || s_.get == Get::Failed || s_.get == Get::NoRoom) s_.get = Get::None, changed_locked();
}

void Updater::set_channel(Channel c) {
    std::lock_guard lock(m_);
    if (c == s_.channel) return;
    const Channel was = s_.channel;
    s_.channel = c;
    if (c == Channel::Off) {
        if (s_.get != Get::Going && s_.get != Get::Done) s_.release.reset(), s_.get = Get::None;
        s_.look = Look::Unknown;
    } else if (o_.build != Build::None && s_.get != Get::Going) {
        // Wider (Previews, or on again): there may be more. Narrower: an offered preview may no longer be.
        (void)was;
        want_look_ = true, s_.look = Look::Looking;
        wake_.notify_all();
    }
    save_locked();
    changed_locked();
}

void Updater::seen_new() {
    std::lock_guard lock(m_);
    if (s_.updated) s_.updated.reset(), changed_locked();
}

Updater::Snapshot Updater::snapshot() const {
    std::lock_guard lock(m_);
    return s_;
}

void Updater::save_locked() {
    json::Value v;
    v.set("channel", name_of(s_.channel));
    if (downloaded_) v.set("downloaded", release_json(*downloaded_));
    const fs::path file = fs::path(o_.folder) / "update.json", part = fs::path(o_.folder) / "update.json.new";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << v.write(2);
        if (!out) return;
    }
    std::error_code ec;
    fs::rename(part, file, ec);
}

void Updater::run() {
    const auto every = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(o_.every_hours * 3600.0));
    auto next = std::chrono::steady_clock::now() + every;
    for (;;) {
        bool look = false, get = false;
        {
            std::unique_lock lock(m_);
            wake_.wait_until(lock, next, [&] { return quit_ || want_look_ || want_download_; });
            if (quit_) return;
            if (std::chrono::steady_clock::now() >= next) {
                next = std::chrono::steady_clock::now() + every;
                if (s_.channel != Channel::Off && o_.build != Build::None && s_.get != Get::Going && s_.get != Get::Done) want_look_ = true;
            }
            look = want_look_, get = want_download_;
            want_look_ = want_download_ = false;
            if (look) s_.look = Look::Looking, changed_locked();
        }
        if (look) do_look();
        if (get) do_download();
    }
}

void Updater::do_look() {
    const steam::HttpResponse r = o_.get ? o_.get(o_.releases) : steam::http_get(o_.releases);
    std::vector<Release> releases;
    if (r.status == 200) releases = parse_releases(std::string_view(reinterpret_cast<const char*>(r.body.data()), r.body.size()));
    std::lock_guard lock(m_);
    if (r.status != 200) {
        s_.look = Look::Offline;
        s_.problem = r.status == 0 ? r.error : "GitHub said " + std::to_string(r.status);
        std::fprintf(stderr, "update: no look at the releases: %s\n", s_.problem.c_str());
        changed_locked();
        return;
    }
    const Release* best = newest(releases, o_.have, o_.build, s_.channel == Channel::Previews);
    if (!best) {
        s_.look = Look::Current;
        if (s_.get != Get::Going) s_.release.reset(), s_.get = Get::None, s_.done = s_.total = 0;
        changed_locked();
        return;
    }
    const bool same = s_.release && s_.release->tag == best->tag;
    s_.look = Look::Found;
    s_.release = *best;
    s_.asset = *asset_for(*best, o_.build);
    s_.total = s_.asset.size;
    if (!same && s_.get != Get::Going) {
        // A file kept from before: whole (and right) it is ready; part of it, the download goes on from there.
        const fs::path whole = fs::path(o_.folder) / s_.asset.name, part = fs::path(o_.folder) / (s_.asset.name + ".part");
        const u64 have = size_of(whole);
        if (have > 0 && have == s_.asset.size && (s_.asset.sha256.empty() || sha256_of(whole) == s_.asset.sha256)) {
            s_.get = Get::Done, s_.file = whole.string(), s_.done = have;
        } else {
            s_.get = Get::None, s_.file.clear(), s_.done = std::min(size_of(part), s_.asset.size);
        }
    }
    std::fprintf(stderr, "update: %s offered (%s, %llu bytes)\n", best->tag.c_str(), s_.asset.name.c_str(), (unsigned long long)s_.asset.size);
    changed_locked();
}

void Updater::do_download() {
    Asset asset;
    Release release;
    {
        std::lock_guard lock(m_);
        if (!s_.release || stop_) {
            if (s_.get == Get::Going) s_.get = Get::None, changed_locked();
            return;
        }
        asset = s_.asset, release = *s_.release;
    }
    const fs::path whole = fs::path(o_.folder) / asset.name, part = fs::path(o_.folder) / (asset.name + ".part");
    std::error_code ec;
    // Earlier releases' files are not wanted any more.
    for (const auto& e : fs::directory_iterator(o_.folder, ec)) {
        const std::string n = e.path().filename().string();
        if (n != "update.json" && n != asset.name + ".part") fs::remove(e.path(), ec);
    }
    u64 from = size_of(part);
    if (asset.size > 0 && from > asset.size) fs::remove(part, ec), from = 0;
    const u64 needed = room_for(asset.size > from ? asset.size - from : 0, o_.build);
    const u64 free = o_.free ? o_.free(o_.folder) : u64(fs::space(o_.folder, ec).available);
    auto fail = [&](Get get, const std::string& why) {
        std::lock_guard lock(m_);
        s_.get = get, s_.why = why, s_.needed = needed, s_.free = free, s_.done = size_of(part);
        if (stop_ && get == Get::Failed) s_.get = Get::None, s_.why.clear(); // (cancelled)
        std::fprintf(stderr, "update: %s not downloaded: %s\n", asset.name.c_str(), why.c_str());
        changed_locked();
    };
    if (!ec && free < needed) return fail(Get::NoRoom, "no room");

    std::ofstream out;
    u64 done = from;
    bool restart = false;
    auto head = [&](int status, u64) {
        if (status == 206 && from > 0) {
            out.open(part, std::ios::binary | std::ios::app);
        } else if (status == 200) {
            out.open(part, std::ios::binary | std::ios::trunc), done = 0;
        } else {
            if (status == 416) restart = true; // (asked past its end: the part kept is no good)
            return false;
        }
        return bool(out);
    };
    u64 told = done;
    bool unwritten = false;
    auto body = [&](ByteSpan piece) {
        if (stop_) return false;
        out.write(reinterpret_cast<const char*>(piece.data()), std::streamsize(piece.size()));
        if (!out) return !(unwritten = true);
        done += piece.size();
        if (done - told >= (256u << 10) || done == asset.size) {
            told = done;
            std::lock_guard lock(m_);
            s_.done = done, changed_locked();
        }
        return true;
    };
    std::vector<std::string> headers{"Accept: application/octet-stream"};
    if (from > 0) headers.push_back("Range: bytes=" + std::to_string(from) + "-");
    {
        std::lock_guard lock(m_);
        s_.done = from, s_.total = asset.size, changed_locked();
    }
    const steam::HttpResponse r = o_.get_streamed ? o_.get_streamed(asset.url, headers, head, body)
                                                  : steam::http_get_streamed(asset.url, headers, head, body);
    out.close();
    if (restart) {
        fs::remove(part, ec);
        return fail(Get::Failed, "the download stopped");
    }
    if (r.status == 0 || (r.status != 200 && r.status != 206)) {
        if (stop_) return fail(Get::Failed, "cancelled");
        return fail(Get::Failed, unwritten ? "it could not be written"
                                 : r.status == 0 ? "the connection dropped" : "the server said " + std::to_string(r.status));
    }
    const u64 got = size_of(part);
    if (asset.size > 0 && got != asset.size) return fail(Get::Failed, "the connection dropped");
    if (!asset.sha256.empty() && sha256_of(part) != asset.sha256) {
        fs::remove(part, ec);
        return fail(Get::Failed, "the file came damaged");
    }
    fs::rename(part, whole, ec);
    if (ec) return fail(Get::Failed, "it could not be written");
    std::lock_guard lock(m_);
    s_.get = Get::Done, s_.file = whole.string(), s_.done = got, s_.why.clear();
    downloaded_ = release;
    save_locked();
    std::fprintf(stderr, "update: %s downloaded (%llu bytes)\n", asset.name.c_str(), (unsigned long long)got);
    changed_locked();
}

} // namespace openac::update
