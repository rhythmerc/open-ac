#include "openac/configs/service.h"

#include "base/file.h"
#include "openac/base/user_data.h"

#include <algorithm>
#include <map>

namespace openac::configs {

namespace {

bool write_whole(const std::string& path, ByteSpan data) {
    const size_t slash = path.rfind('/');
    if (slash != std::string::npos && !gt3r::host_make_dir(path.substr(0, slash))) return false;
    const std::string part = path + ".part";
    return gt3r::write_host_file(part, data) && gt3r::host_rename(part, path);
}

bool write_text(const std::string& path, const std::string& text) {
    return write_whole(path, ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size()));
}

std::string read_text(const std::string& path) {
    const auto b = gt3r::read_host_file(path);
    return b ? std::string(b->begin(), b->end()) : "";
}

} // namespace

std::string default_folder() {
    const std::string f = user_data_folder();
    return f.empty() ? "" : f + "/csp-configs";
}

Service::Service(Options options) : o_(std::move(options)) {
    held_ = read_held(read_text(o_.folder + "/held.json"));
    tree_ = read_tree(read_text(o_.folder + "/tree.json"));
    if (!tree_ || tree_->commit != held_.commit || held_.commit.empty()) tree_.reset(), held_.commit.clear();
    {
        std::lock_guard lock(m_);
        publish();
        if (o_.check_at_start) asks_.push_back({Ask::Check, ""});
    }
    thread_ = std::thread([this] { run(); });
}

Service::~Service() {
    {
        std::lock_guard lock(m_);
        quit_ = true;
    }
    stop_job_ = true;
    wake_.notify_all();
    thread_.join();
}

void Service::check() {
    std::lock_guard lock(m_);
    asks_.push_back({Ask::Check, ""});
    wake_.notify_all();
}

void Service::update() {
    std::lock_guard lock(m_);
    if (std::any_of(s_.queue.begin(), s_.queue.end(), [](const Job& j) { return j.key == "configs" && j.state != Job::State::Failed; })) return;
    std::erase_if(s_.queue, [](const Job& j) { return j.key == "configs"; });
    Job j;
    j.key = "configs", j.bytes = s_.update_bytes, j.files = s_.update_files;
    s_.queue.push_back(j);
    asks_.push_back({Ask::Update, ""});
    changed();
    wake_.notify_all();
}

void Service::want_track(const std::string& id) {
    std::lock_guard lock(m_);
    if (std::any_of(s_.queue.begin(), s_.queue.end(), [&](const Job& j) { return j.key == "tracks/" + id; })) return;
    if (std::any_of(asks_.begin(), asks_.end(), [&](const Request& r) { return r.ask == Ask::Track && r.id == id; })) return;
    asks_.push_back({Ask::Track, id});
    wake_.notify_all();
}

void Service::want_all_extras() {
    std::lock_guard lock(m_);
    if (std::any_of(s_.queue.begin(), s_.queue.end(), [](const Job& j) { return j.key == "extras" && j.state != Job::State::Failed; })) return;
    std::erase_if(s_.queue, [](const Job& j) { return j.key == "extras"; });
    Job j;
    j.key = "extras", j.bytes = s_.extras_left_bytes;
    s_.queue.push_back(j);
    asks_.push_back({Ask::All, ""});
    changed();
    wake_.notify_all();
}

void Service::cancel(const std::string& key) {
    std::lock_guard lock(m_);
    for (const Job& j : s_.queue)
        if (j.key == key && j.state == Job::State::Going) stop_key_ = key, stop_job_ = true;
    std::erase_if(s_.queue, [&](const Job& j) { return j.key == key && j.state != Job::State::Going; });
    std::erase_if(asks_, [&](const Request& r) {
        return (key == "configs" && r.ask == Ask::Update) || (key == "extras" && r.ask == Ask::All) || (r.ask == Ask::Track && "tracks/" + r.id == key);
    });
    changed();
}

void Service::try_again(const std::string& key) {
    {
        std::lock_guard lock(m_);
        std::erase_if(s_.queue, [&](const Job& j) { return j.key == key && j.state == Job::State::Failed; });
    }
    if (key == "configs") update();
    else if (key == "extras") want_all_extras();
    else if (key.rfind("tracks/", 0) == 0) want_track(key.substr(7));
}

Service::Snapshot Service::snapshot() const {
    std::lock_guard lock(m_);
    return s_;
}

const Service::Job* Service::job(const Snapshot& s, const std::string& key) const {
    for (const Job& j : s.queue)
        if (j.key == key) return &j;
    return nullptr;
}

void Service::publish() {
    s_.commit = held_.commit;
    s_.tracks = tree_ ? count_tracks(*tree_) : 0;
    s_.cars = tree_ ? count_cars(*tree_) : 0;
    s_.extras_bytes = 0, s_.extras_left_bytes = 0;
    if (tree_)
        for (const Entry& e : tree_->files)
            if (!in_set(e.path) && e.path.rfind("config/tracks/", 0) == 0 && !held_.files.count(e.path)) s_.extras_left_bytes += e.size;
    if (tree_)
        for (const auto& [path, sha] : held_.files)
            if (!in_set(path))
                if (const auto l = held_.lfs.find(path); l != held_.lfs.end()) s_.extras_bytes += l->second;
                else if (const Entry* e = tree_->find(path)) s_.extras_bytes += e->size;
    changed();
}

steam::HttpResponse Service::get(const std::string& url) {
    if (o_.get) return o_.get(url);
    // A connection kept for each host on each thread (GitHub's API, its raw files, its LFS files).
    thread_local std::map<std::string, std::unique_ptr<steam::HttpClient>> clients;
    const size_t host_at = url.find("://");
    if (host_at == std::string::npos) return steam::http_get(url);
    const size_t path_at = url.find('/', host_at + 3);
    const std::string host = url.substr(host_at + 3, path_at - host_at - 3);
    auto& c = clients[host];
    if (!c) c = std::make_unique<steam::HttpClient>(host, 443, true);
    return c->get(path_at == std::string::npos ? "/" : url.substr(path_at));
}

void Service::run() {
    for (;;) {
        Request r;
        {
            std::unique_lock lock(m_);
            wake_.wait(lock, [&] { return quit_ || !asks_.empty(); });
            if (quit_) return;
            r = asks_.front();
            asks_.pop_front();
        }
        if (r.ask == Ask::Check) {
            do_check();
        } else if (r.ask == Ask::Update) {
            std::optional<Tree> to;
            {
                std::lock_guard lock(m_);
                to = newest_;
            }
            if (!to) { // (nothing newer known: checked first)
                do_check();
                std::lock_guard lock(m_);
                to = newest_;
            }
            Job job;
            job.key = "configs";
            const Plan plan = to ? plan_update(*to, held_) : Plan{};
            if (!to) {
                std::lock_guard lock(m_);
                for (Job& j : s_.queue)
                    if (j.key == "configs") j.state = Job::State::Failed, j.why = s_.problem.empty() ? "nothing to update to" : s_.problem;
                changed();
                continue;
            }
            if (fetch(job, plan.fetch)) finish_set(*to, plan);
        } else if (r.ask == Ask::All) {
            std::vector<Entry> extras;
            {
                std::lock_guard lock(m_);
                if (tree_)
                    for (const Entry& e : tree_->files)
                        if (!in_set(e.path) && e.path.rfind("config/tracks/", 0) == 0 && held_.files[e.path] != e.sha) extras.push_back(e);
                std::erase_if(held_.files, [](const auto& f) { return f.second.empty(); });
                if (extras.empty()) {
                    std::erase_if(s_.queue, [](const Job& j) { return j.key == "extras"; });
                    changed();
                    continue;
                }
            }
            Job job;
            job.key = "extras";
            if (fetch(job, extras)) {
                std::lock_guard lock(m_);
                write_text(o_.folder + "/held.json", write_held(held_));
                publish();
            }
        } else if (r.ask == Ask::Track) {
            std::vector<Entry> extras;
            {
                std::lock_guard lock(m_);
                if (!tree_) { // no set yet: once there is one
                    if (std::find(later_.begin(), later_.end(), r.id) == later_.end()) later_.push_back(r.id);
                    continue;
                }
                if (const Entry* e = track_config(*tree_, r.id)) extras = track_extras(*tree_, read_text(o_.folder + "/" + e->path), held_);
                if (extras.empty()) continue;
                Job j;
                j.key = "tracks/" + r.id, j.files = int(extras.size());
                for (const Entry& e : extras) j.bytes += e.size;
                s_.queue.push_back(j);
                changed();
            }
            Job job;
            job.key = "tracks/" + r.id;
            if (fetch(job, extras)) {
                std::lock_guard lock(m_);
                write_text(o_.folder + "/held.json", write_held(held_));
                publish();
            }
        }
    }
}

void Service::do_check() {
    {
        std::lock_guard lock(m_);
        s_.set = Set::Checking, s_.problem.clear();
        changed();
    }
    const std::string api = "https://api.github.com/repos/" + o_.repo;
    auto offline = [&](const std::string& why) {
        std::lock_guard lock(m_);
        s_.set = Set::Offline, s_.problem = why;
        changed();
    };
    const steam::HttpResponse branch = get(api + "/branches/" + o_.branch);
    if (branch.status != 200) return offline(branch.status == 0 ? "Can't reach GitHub" : "GitHub answered " + std::to_string(branch.status));
    const std::string commit = branch_commit(std::string_view(reinterpret_cast<const char*>(branch.body.data()), branch.body.size()));
    if (commit.empty()) return offline("GitHub's answer had no commit");
    {
        std::lock_guard lock(m_);
        if (commit == held_.commit) {
            newest_.reset();
            s_.set = Set::Current, s_.update_files = 0, s_.update_bytes = 0, s_.update_tracks.clear(), s_.update_cars.clear();
            changed();
            return;
        }
    }
    const steam::HttpResponse t = get(api + "/git/trees/" + commit + "?recursive=1");
    if (t.status != 200) return offline(t.status == 0 ? "Can't reach GitHub" : "GitHub answered " + std::to_string(t.status));
    auto tree = parse_tree(std::string_view(reinterpret_cast<const char*>(t.body.data()), t.body.size()), commit);
    if (!tree) return offline("GitHub's list of files could not be read");
    std::lock_guard lock(m_);
    const Plan plan = plan_update(*tree, held_);
    newest_ = std::move(tree);
    s_.update_files = int(plan.fetch.size()), s_.update_bytes = plan.bytes;
    s_.update_tracks = plan.tracks, s_.update_cars = plan.cars;
    const bool none = held_.commit.empty();
    s_.set = none ? Set::Missing : Set::Updates;
    // The first set comes by itself; an update waits for the player.
    if (none && !std::any_of(s_.queue.begin(), s_.queue.end(), [](const Job& j) { return j.key == "configs"; })) {
        Job j;
        j.key = "configs", j.bytes = plan.bytes, j.files = int(plan.fetch.size());
        s_.queue.push_back(j);
        asks_.push_front({Ask::Update, ""});
    }
    for (Job& j : s_.queue) // (an update asked before the check knew its size)
        if (j.key == "configs" && j.state == Job::State::Waiting) j.bytes = plan.bytes, j.files = int(plan.fetch.size());
    changed();
}

bool Service::fetch(Job& job, const std::vector<Entry>& files) {
    std::string commit;
    {
        std::lock_guard lock(m_);
        commit = job.key == "configs" && newest_ ? newest_->commit : held_.commit;
        stop_job_ = false, stop_key_.clear();
        for (Job& j : s_.queue)
            if (j.key == job.key) j.state = Job::State::Going, j.done = 0, j.files_done = 0, j.bytes = 0, j.files = int(files.size());
        for (Job& j : s_.queue)
            if (j.key == job.key)
                for (const Entry& e : files) j.bytes += e.size;
        // The one going first.
        std::stable_partition(s_.queue.begin(), s_.queue.end(), [](const Job& j) { return j.state == Job::State::Going; });
        changed();
    }
    std::atomic<size_t> next{0};
    std::mutex why_m;
    std::string why;
    auto fail = [&](const std::string& w) {
        std::lock_guard lock(why_m);
        if (why.empty()) why = w;
        stop_job_ = true;
    };
    auto work = [&] {
        for (size_t i; !stop_job_ && (i = next++) < files.size();) {
            const Entry& e = files[i];
            const std::string at = o_.repo + "/" + commit + "/" + url_path(e.path);
            steam::HttpResponse r = get("https://raw.githubusercontent.com/" + at);
            if (r.status != 200) return fail(e.path + ": " + (r.status == 0 ? r.error : "GitHub answered " + std::to_string(r.status)));
            if (blob_sha(r.body) != e.sha) return fail(e.path + ": not the file git lists");
            if (const auto lfs = lfs_size(r.body)) { // (kept in Git LFS: the file itself from GitHub's media host)
                {
                    std::lock_guard lock(m_); // (its size as it is, not its pointer's)
                    for (Job& j : s_.queue)
                        if (j.key == job.key) j.bytes += *lfs - std::min<u64>(*lfs, e.size);
                    changed();
                }
                r = get("https://media.githubusercontent.com/media/" + at);
                if (r.status != 200) return fail(e.path + ": " + (r.status == 0 ? r.error : "GitHub answered " + std::to_string(r.status)));
                if (r.body.size() != *lfs) return fail(e.path + ": not the size its pointer gives");
            }
            if (!write_whole(o_.folder + "/" + e.path, r.body)) return fail(e.path + ": could not be written");
            std::lock_guard lock(m_);
            held_.files[e.path] = e.sha;
            if (r.body.size() != e.size) held_.lfs[e.path] = r.body.size(); // (from Git LFS)
            else held_.lfs.erase(e.path);
            for (Job& j : s_.queue)
                if (j.key == job.key) j.done += r.body.size(), ++j.files_done;
            changed();
        }
    };
    std::vector<std::thread> workers;
    const int n = std::max(1, std::min(o_.threads, int(files.size())));
    for (int k = 1; k < n; ++k) workers.emplace_back(work);
    work();
    for (std::thread& w : workers) w.join();
    std::lock_guard lock(m_);
    const bool cancelled = stop_key_ == job.key;
    const bool ok = why.empty() && !cancelled && !quit_;
    if (!ok) write_text(o_.folder + "/held.json", write_held(held_)); // (what did arrive is kept)
    if (cancelled || quit_) std::erase_if(s_.queue, [&](const Job& j) { return j.key == job.key; });
    else if (!ok)
        for (Job& j : s_.queue)
            if (j.key == job.key) j.state = Job::State::Failed, j.why = why;
    if (ok) std::erase_if(s_.queue, [&](const Job& j) { return j.key == job.key; }), ++s_.arrived;
    stop_job_ = false, stop_key_.clear();
    changed();
    return ok;
}

void Service::finish_set(const Tree& tree, const Plan& plan) {
    std::lock_guard lock(m_);
    for (const std::string& path : plan.remove) gt3r::host_remove(o_.folder + "/" + path), held_.files.erase(path), held_.lfs.erase(path);
    held_.commit = tree.commit;
    tree_ = tree;
    newest_.reset();
    write_text(o_.folder + "/tree.json", write_tree(tree));
    write_text(o_.folder + "/held.json", write_held(held_));
    s_.set = Set::Current, s_.update_files = 0, s_.update_bytes = 0, s_.update_tracks.clear(), s_.update_cars.clear();
    for (const std::string& id : later_) asks_.push_back({Ask::Track, id});
    later_.clear();
    publish();
}

} // namespace openac::configs
