#include "openac/steam/service.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>

#include "base/file.h"
#include "openac/base/json.h"
#include "openac/steam/client.h"
#include "openac/steam/fetch.h"
#include "openac/steam/game.h"

namespace openac::steam {

namespace {

using Clock = std::chrono::steady_clock;

// Steam closes a connection that has not logged on after about a minute; a sign-in is given up after this.
constexpr auto kSignInFor = std::chrono::minutes(10);
// Steam not answering: asked again after this.
constexpr auto kOfflineRetry = std::chrono::seconds(60);
constexpr int kFetchThreads = 8;

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string text_of(const std::optional<Bytes>& b) { return b ? std::string(b->begin(), b->end()) : std::string(); }

bool write_text(const std::string& path, const std::string& text) {
    return gt3r::write_host_file(path, gt3r::ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size()));
}

std::string parent_of(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}
std::string name_of(const std::string& path) { return path.substr(path.rfind('/') + 1); }

// A folder and everything in it.
void remove_tree(const std::string& path) {
    if (!gt3r::host_path_exists(path)) return;
    if (gt3r::host_remove(path) && !gt3r::host_path_exists(path)) return; // (a picked folder's provider removes it whole)
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(path)) {
        if (e.dir) remove_tree(path + "/" + e.name);
        else gt3r::host_remove(path + "/" + e.name);
    }
    gt3r::host_remove(path);
}

// `part` renamed to `final`; one already there renamed out of the way first and removed after (a rename never
// overwrites a folder).
bool put_in_place(const std::string& part, const std::string& final_folder, std::string& error) {
    const std::string old = parent_of(final_folder) + "/." + name_of(final_folder) + ".old";
    const bool there = gt3r::host_path_exists(final_folder);
    if (there) {
        remove_tree(old);
        if (!gt3r::host_rename(final_folder, old)) {
            error = final_folder + " cannot be replaced";
            return false;
        }
    }
    if (!gt3r::host_rename(part, final_folder)) {
        error = "cannot be put in place";
        if (there) gt3r::host_rename(old, final_folder);
        return false;
    }
    if (there) remove_tree(old);
    return true;
}

const char* kind_name(Service::Kind k) { return k == Service::Kind::Car ? "car" : k == Service::Kind::Track ? "track" : "base"; }
Service::Kind kind_of(const std::string& s) {
    return s == "car" ? Service::Kind::Car : s == "track" ? Service::Kind::Track : Service::Kind::BaseFiles;
}

} // namespace

namespace {

struct Login {
    std::string account, token;
};

Login read_login(const std::string& folder) {
    const auto v = json::parse(text_of(gt3r::read_host_file(folder + "/login.json")));
    if (!v) return {};
    return {(*v)["account"].as_string(), (*v)["refresh_token"].as_string()};
}

bool write_login(const std::string& folder, const Login& l) {
    json::Value v;
    v.set("account", l.account);
    v.set("refresh_token", l.token);
    const std::string path = folder + "/login.json";
    gt3r::host_make_dir(folder);
    gt3r::host_remove(path);
    if (!write_text(path, {})) return false;
    std::error_code e; // the token is the account: the owner's alone
    std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, e);
    return write_text(path, v.write(2));
}

} // namespace

struct Service::Steam {
    std::unique_ptr<Client> client;
    Game game;
    Catalog catalog;
    // Lower-case key -> the catalog's key.
    std::map<std::string, std::string> keys;
    const CatalogItem* item(Kind kind, const std::string& id) const {
        const auto k = keys.find(lower(std::string(kind == Kind::Car ? "cars/" : "tracks/") + id));
        return k == keys.end() ? nullptr : &catalog.items.at(k->second);
    }
    const Depot* depot(u32 id) const {
        for (const Depot& d : game.depots)
            if (d.id == id) return &d;
        return nullptr;
    }
};

struct Service::Progress {
    FetchProgress fetch;
    Clock::time_point since = Clock::now();
};

Service::Service(Options options) : o_(std::move(options)), progress_(std::make_shared<Progress>()) {
    // The queue as it was left.
    if (const auto v = json::parse(text_of(gt3r::read_host_file(o_.folder + "/downloads.json"))))
        for (const json::Value& q : v->as_array()) {
            Queued one{kind_of(q["kind"].as_string()), q["id"].as_string(), q["folder"].as_string()};
            if (one.folder.empty()) continue;
            queue_.push_back(one);
            Download d;
            d.kind = one.kind, d.id = one.id;
            s_.queue.push_back(d);
        }
    // Connecting from the start when a login is kept (its thread logs on), the catalog kept from the last start shown
    // meanwhile.
    if (const Login kept = read_login(o_.folder); !kept.token.empty()) {
        s_.account = Account::Connecting, s_.name = kept.account;
        if (const auto c = json::parse(text_of(gt3r::read_host_file(o_.folder + "/catalog.json"))); c && (*c)["account"].as_string() == kept.account) {
            for (const auto& [key, bytes] : (*c)["owned"].as_object()) s_.owned[key] = u64(bytes.as_number());
            s_.base_bytes = u64((*c)["base_bytes"].as_number()), s_.dlc_owned = int((*c)["dlc_owned"].as_number());
            s_.dlc_total = int((*c)["dlc_total"].as_number());
            s_.catalog = !s_.owned.empty(), s_.catalog_folder = o_.folder + "/catalog", s_.reading = 1;
            for (Download& d : s_.queue) d.bytes = d.kind == Kind::BaseFiles ? s_.base_bytes : s_.owned[(d.kind == Kind::Car ? "cars/" : "tracks/") + d.id];
        }
    }
    thread_ = std::thread([this] { run(); });
}

Service::~Service() {
    {
        std::lock_guard lock(m_);
        quit_ = true;
    }
    stop_fetch_ = true;
    wake_.notify_all();
    thread_.join();
}

void Service::sign_in() {
    std::lock_guard lock(m_);
    asks_.push_back(Ask::SignIn);
    wake_.notify_all();
}

void Service::stop_signing_in() {
    std::lock_guard lock(m_);
    asks_.push_back(Ask::StopSigningIn);
    wake_.notify_all();
}

void Service::sign_out() {
    std::lock_guard lock(m_);
    asks_.push_back(Ask::SignOut);
    stop_fetch_ = true;
    wake_.notify_all();
}

void Service::check_again() {
    std::lock_guard lock(m_);
    asks_.push_back(Ask::CheckAgain);
    wake_.notify_all();
}

void Service::download(Kind kind, const std::string& id, const std::string& folder) {
    std::lock_guard lock(m_);
    for (const Queued& q : queue_)
        if (q.kind == kind && lower(q.id) == lower(id)) return;
    queue_.push_back({kind, id, folder});
    Download d;
    d.kind = kind, d.id = id;
    const auto size = s_.owned.find(std::string(kind == Kind::Car ? "cars/" : "tracks/") + id);
    d.bytes = kind == Kind::BaseFiles ? s_.base_bytes : size != s_.owned.end() ? size->second : 0;
    s_.queue.push_back(d);
    keep_queue(), changed();
    wake_.notify_all();
}

void Service::cancel(Kind kind, const std::string& id) {
    std::lock_guard lock(m_);
    for (size_t i = 0; i < queue_.size(); ++i) {
        if (queue_[i].kind != kind || lower(queue_[i].id) != lower(id)) continue;
        if (s_.queue[i].state == Download::State::Going) {
            stop_fetch_ = true; // (taken off the queue when it stops)
            s_.queue[i].why = "cancelled";
        } else {
            queue_.erase(queue_.begin() + long(i)), s_.queue.erase(s_.queue.begin() + long(i));
            keep_queue(), changed();
        }
        return;
    }
}

void Service::try_again(Kind kind, const std::string& id) {
    std::lock_guard lock(m_);
    for (Download& d : s_.queue)
        if (d.kind == kind && d.id == id && d.state == Download::State::Failed) d.state = Download::State::Waiting, d.why.clear();
    changed();
    wake_.notify_all();
}

Service::Snapshot Service::snapshot() const {
    std::lock_guard lock(m_);
    Snapshot s = s_;
    for (Download& d : s.queue)
        if (d.state == Download::State::Going) {
            d.done = progress_->fetch.done;
            const double seconds = std::chrono::duration<double>(Clock::now() - progress_->since).count();
            s.bytes_per_second = seconds > 1 ? double(progress_->fetch.wire) / seconds : 0;
        }
    if (catalog_fetch_ && catalog_bytes_ > 0) s.reading = 0.3 + 0.7 * std::min(1.0, double(catalog_fetch_->done) / double(catalog_bytes_));
    return s;
}

void Service::keep_catalog() {
    json::Value c, owned;
    c.set("account", s_.name);
    for (const auto& [key, bytes] : s_.owned) owned.set(key, double(bytes));
    c.set("owned", std::move(owned));
    c.set("base_bytes", double(s_.base_bytes)), c.set("dlc_owned", s_.dlc_owned), c.set("dlc_total", s_.dlc_total);
    write_text(o_.folder + "/catalog.json", c.write(1));
}

void Service::keep_queue() {
    json::Value list;
    for (const Queued& q : queue_) {
        json::Value one;
        one.set("kind", kind_name(q.kind));
        one.set("id", q.id);
        one.set("folder", q.folder);
        list.push(std::move(one));
    }
    if (list.is_null()) list = json::parse("[]").value_or(json::Value());
    gt3r::host_make_dir(o_.folder);
    write_text(o_.folder + "/downloads.json", list.write(2));
}


void Service::run() {
    if (const Login kept = read_login(o_.folder); !kept.token.empty()) connect_and_read(kept.token);
    Clock::time_point offline_since = Clock::now();
    for (;;) {
        Ask ask = Ask::None;
        {
            std::unique_lock lock(m_);
            const auto work = [&] {
                if (quit_ || !asks_.empty()) return true;
                if (s_.account == Account::SignedIn && s_.catalog)
                    return std::any_of(s_.queue.begin(), s_.queue.end(), [](const Download& d) { return d.state == Download::State::Waiting; });
                return false;
            };
            if (s_.account == Account::Offline) wake_.wait_until(lock, offline_since + kOfflineRetry, work);
            else wake_.wait(lock, work);
            if (quit_) return;
            if (!asks_.empty()) ask = asks_.front(), asks_.pop_front();
        }
        if (ask == Ask::SignIn) {
            signing_in();
            continue;
        }
        if (ask == Ask::SignOut) { // (the account's catalog and manifests go too; what was downloaded stays)
            gt3r::host_remove(o_.folder + "/login.json");
            gt3r::host_remove(o_.folder + "/catalog.json");
            remove_tree(o_.folder + "/catalog"), remove_tree(o_.folder + "/manifests");
            steam_.reset();
            std::lock_guard lock(m_);
            s_ = Snapshot{};
            queue_.clear(), keep_queue();
            stop_fetch_ = false;
            changed();
            continue;
        }
        if (ask == Ask::StopSigningIn) continue;
        if (ask == Ask::CheckAgain) {
            const Login l = read_login(o_.folder);
            {
                std::lock_guard lock(m_);
                if (s_.account != Account::NotOwned || l.token.empty()) continue;
                s_.account = Account::Connecting;
            }
            changed();
            connect_and_read(l.token);
            continue;
        }
        Account account;
        {
            std::lock_guard lock(m_);
            account = s_.account;
        }
        if (account == Account::Offline) {
            offline_since = Clock::now();
            const Login l = read_login(o_.folder);
            if (!l.token.empty()) connect_and_read(l.token);
            continue;
        }
        if (account == Account::SignedIn) download_next();
    }
}

bool Service::connect_and_read(const std::string& token) {
    const auto offline = [&](const std::string& why, Account a = Account::Offline) {
        std::fprintf(stderr, "steam: %s\n", why.c_str());
        std::lock_guard lock(m_);
        s_.account = a, s_.problem = why;
        changed();
        return false;
    };
    steam_ = std::make_unique<Steam>();
    steam_->client = std::make_unique<Client>();
    Client& c = *steam_->client;
    std::string error;
    if (!c.connect(error)) return offline(error);
    if (!c.log_on(token, error)) return offline(error, c.connected() ? Account::Expired : Account::Offline);
    Game& game = steam_->game;
    if (!read_game(c, o_.app, game, error)) return offline(error);
    // Each owned depot's manifest (its key asked for first); the DLC counted by the keys Steam gives.
    std::vector<Manifest> manifests;
    std::map<u32, bool> dlc; // DLC app -> its key given
    const auto reached = [&](double share) {
        {
            std::lock_guard lock(m_);
            s_.reading = share;
        }
        changed();
    };
    int owned = 0, read = 0;
    for (const Depot& d : game.depots) owned += d.manifest && d.owned;
    {
        // Whether the account owns the game is known now, before its library is read: without it, nothing to read
        // (and a catalog kept from before goes).
        std::lock_guard lock(m_);
        s_.problem.clear();
        if (owned == 0) {
            std::fprintf(stderr, "steam: the account owns no depot of app %u\n", o_.app);
            s_.account = Account::NotOwned, s_.catalog = false, s_.owned.clear(), s_.reading = 0;
            s_.base_bytes = 0, s_.dlc_owned = s_.dlc_total = 0;
            gt3r::host_remove(o_.folder + "/catalog.json");
            changed();
            return false;
        }
        s_.account = Account::SignedIn;
    }
    reached(0.05);
    for (Depot& d : game.depots) {
        if (!d.manifest) continue;
        if (d.dlc_app && (d.dlc_listed || d.owned)) dlc.try_emplace(d.dlc_app, false); // (one not the game's counts only owned)
        if (!d.owned) continue;
        reached(0.05 + 0.25 * double(read++) / std::max(owned, 1));
        std::optional<Manifest> m = depot_manifest(c, game, d, o_.folder + "/manifests", error);
        if (!m) {
            std::fprintf(stderr, "steam: depot %u: %s\n", d.id, error.c_str());
            continue;
        }
        if (d.dlc_app) dlc[d.dlc_app] = true;
        manifests.push_back(std::move(*m));
    }
    if (manifests.empty()) return offline("no depot of Assetto Corsa could be read");
    int dlc_owned = 0;
    for (const auto& [_, given] : dlc) dlc_owned += given;
    steam_->catalog = make_catalog(std::move(manifests), dlc_owned, int(dlc.size()));
    const Catalog& catalog = steam_->catalog;
    for (const auto& [key, _] : catalog.items) steam_->keys[lower(key)] = key;
    const std::string folder = o_.folder + "/catalog";
    {
        std::lock_guard lock(m_);
        // (a catalog kept from the last start stays shown while it is read again)
        s_.account = Account::SignedIn, s_.problem.clear(), s_.catalog_folder = folder, s_.reading = 0.3;
        s_.owned.clear();
        for (const auto& [key, item] : catalog.items) s_.owned[key] = item.bytes;
        s_.base_bytes = catalog.base_bytes, s_.dlc_owned = catalog.dlc_owned, s_.dlc_total = catalog.dlc_total;
        for (Download& d : s_.queue) // (sizes for a queue kept from before)
            if (const CatalogItem* item = d.kind == Kind::BaseFiles ? nullptr : steam_->item(d.kind, d.id)) d.bytes = item->bytes;
            else if (d.kind == Kind::BaseFiles) d.bytes = catalog.base_bytes;
    }
    changed();

    // The catalog's files not there yet (or not whole), and each track's layouts' folders.
    std::vector<FetchFile> files;
    for (const auto& [key, item] : catalog.items) {
        const std::string root = folder + "/" + key;
        if (!item.car)
            for (const std::string& l : layout_folders(item)) gt3r::host_make_dir(root + "/" + l + "/data");
        for (const FileRef* r : show_files(item)) {
            const std::string to = root + "/" + path_in_item(r->file->path);
            const auto there = gt3r::read_host_file(to);
            if (there && there->size() == r->file->size) continue;
            const Depot* d = steam_->depot(r->depot);
            if (d) files.push_back({r->file, &d->key, r->depot, to});
        }
    }
    if (!files.empty()) {
        auto p = std::make_shared<FetchProgress>();
        u64 bytes = 0;
        for (const FetchFile& f : files) bytes += f.file->size;
        {
            std::lock_guard lock(m_);
            catalog_fetch_ = p, catalog_bytes_ = bytes;
        }
        const auto t0 = Clock::now();
        stop_fetch_ = false;
        if (!fetch_files(game.servers, files, *p, stop_fetch_, error, kFetchThreads)) std::fprintf(stderr, "steam: the catalog: %s\n", error.c_str());
        std::printf("steam: the catalog's %zu files, %.1f MB, in %.1f s\n", files.size(), double(p->done) / 1e6,
                    std::chrono::duration<double>(Clock::now() - t0).count());
    }
    std::lock_guard lock(m_);
    catalog_fetch_.reset(), catalog_bytes_ = 0;
    s_.catalog = true, s_.reading = 1, ++s_.catalog_read;
    keep_catalog();
    changed();
    return true;
}

void Service::signing_in() {
    Account before;
    {
        std::lock_guard lock(m_);
        before = s_.account == Account::SigningIn ? Account::SignedOut : s_.account;
        s_.account = Account::SigningIn, s_.code.clear(), s_.problem.clear();
    }
    changed();
    const auto end = [&](Account a, const std::string& problem) {
        std::lock_guard lock(m_);
        s_.account = a, s_.code.clear(), s_.problem = problem;
        changed();
    };
    // True when asked to stop (or to sign out, or to quit) while waiting `ms`.
    const auto wait_stop = [&](int ms) {
        std::unique_lock lock(m_);
        const auto stopping = [&] {
            return quit_ || std::any_of(asks_.begin(), asks_.end(), [](Ask a) { return a == Ask::StopSigningIn || a == Ask::SignOut; });
        };
        wake_.wait_for(lock, std::chrono::milliseconds(ms), stopping);
        if (!stopping()) return false;
        if (!quit_ && !asks_.empty() && asks_.front() == Ask::StopSigningIn) asks_.pop_front();
        return true;
    };
    const auto give_up = Clock::now() + kSignInFor;
    auto c = std::make_unique<Client>();
    std::string error;
    while (Clock::now() < give_up) {
        if (!c->connected()) {
            c = std::make_unique<Client>();
            if (!c->connect(error)) return end(before, error);
        }
        Client::QrLogin qr;
        if (!c->begin_qr_login("open-ac", qr, error)) return end(before, error);
        {
            std::lock_guard lock(m_);
            s_.code = qr.challenge_url;
        }
        changed();
        while (Clock::now() < give_up) {
            if (wait_stop(int(qr.interval * 1000))) return end(before, "");
            if (!c->connected()) {
                c = std::make_unique<Client>();
                if (!c->connect(error)) return end(before, error);
            }
            Client::QrResult r;
            if (!c->poll_qr_login(qr, r, error)) {
                if (!c->connected()) continue; // closed while asking: again on a new connection
                break;                         // that code ended: a new one
            }
            if (r.approved) {
                c.reset();
                if (!write_login(o_.folder, {r.account_name, r.refresh_token})) return end(before, "the sign-in cannot be kept");
                {
                    std::lock_guard lock(m_);
                    s_.account = Account::Connecting, s_.name = r.account_name, s_.code.clear();
                }
                changed();
                connect_and_read(r.refresh_token);
                return;
            }
            std::lock_guard lock(m_);
            if (s_.code != qr.challenge_url) s_.code = qr.challenge_url, changed();
        }
    }
    end(before, "No one approved the sign-in.");
}

void Service::download_next() {
    size_t at = 0;
    Queued q;
    {
        std::lock_guard lock(m_);
        while (at < s_.queue.size() && s_.queue[at].state != Download::State::Waiting) ++at;
        if (at == s_.queue.size() || !steam_) return;
        q = queue_[at];
        s_.queue[at].state = Download::State::Going, s_.queue[at].why.clear();
        stop_fetch_ = false;
        progress_ = std::make_shared<Progress>();
    }
    changed();
    const auto finish = [&](bool ok, const std::string& why) {
        std::lock_guard lock(m_);
        for (size_t i = 0; i < queue_.size(); ++i) {
            if (queue_[i].kind != q.kind || queue_[i].id != q.id) continue;
            if (ok || s_.queue[i].why == "cancelled") {
                queue_.erase(queue_.begin() + long(i)), s_.queue.erase(s_.queue.begin() + long(i));
                s_.arrived += ok ? 1 : 0;
            } else {
                s_.queue[i].state = Download::State::Failed, s_.queue[i].why = why;
                std::fprintf(stderr, "steam: %s %s: %s\n", kind_name(q.kind), q.id.c_str(), why.c_str());
            }
            break;
        }
        keep_queue(), changed();
    };

    // Where it goes, and its files.
    const Catalog& catalog = steam_->catalog;
    std::string final_folder, part;
    std::vector<FetchFile> files;
    const auto add = [&](const FileRef& r, const std::string& to) {
        if (const Depot* d = steam_->depot(r.depot)) files.push_back({r.file, &d->key, r.depot, to});
    };
    if (q.kind == Kind::BaseFiles) {
        final_folder = q.folder, part = parent_of(q.folder) + "/." + name_of(q.folder) + ".part";
        for (const FileRef& r : catalog.base_files) add(r, part + "/" + r.file->path);
    } else {
        const CatalogItem* item = steam_->item(q.kind, q.id);
        if (!item) return finish(false, "not in your Steam library");
        const std::string kind = q.kind == Kind::Car ? "cars" : "tracks";
        final_folder = q.folder + "/" + kind + "/" + item->id, part = q.folder + "/" + kind + "/." + item->id + ".part";
        for (const FileRef& r : item->files) add(r, part + "/" + path_in_item(r.file->path));
    }
    if (files.empty()) return finish(false, "Steam lists no files for it");
    remove_tree(part);
    std::string error;
    const auto t0 = Clock::now();
    std::shared_ptr<Progress> progress = progress_;
    if (!fetch_files(steam_->game.servers, files, progress->fetch, stop_fetch_, error, kFetchThreads)) {
        remove_tree(part);
        return finish(false, error);
    }
    if (!put_in_place(part, final_folder, error)) return finish(false, error);
    std::printf("steam: %s %s, %.1f MB in %.1f s\n", kind_name(q.kind), q.id.c_str(), double(progress->fetch.done) / 1e6,
                std::chrono::duration<double>(Clock::now() - t0).count());
    finish(true, "");
}

} // namespace openac::steam
