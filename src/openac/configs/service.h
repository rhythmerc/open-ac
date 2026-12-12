#pragma once
// Custom Shaders Patch's configs kept up to date in a folder of the player's (docs/CSP_CONFIGS.md), on a thread of its
// own: the set fetched whole when the folder has none; a check for a newer commit (one request to GitHub), whose
// changes wait for update(); a track's extras when it is chosen. One job at a time, its files several at once, each
// checked against git's id for it and put in place whole.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "openac/base/types.h"
#include "openac/configs/repo.h"
#include "openac/steam/net.h"

namespace openac::configs {

// The player's copy: <user_data_folder>/csp-configs (openac/base/user_data.h).
std::string default_folder();

class Service {
public:
    struct Options {
        std::string folder; // its own: held.json, tree.json, and the files at their paths in the project
        std::string repo = "ac-custom-shaders-patch/acc-extension-config";
        std::string branch = "master";
        // A GET of a whole URL (from any thread); steam::http_get on a connection kept for each host and thread when
        // not given.
        std::function<steam::HttpResponse(const std::string& url)> get;
        int threads = 6;
        bool check_at_start = true; // a check (and the set fetched when there is none) as it starts
    };
    enum class Set {
        Missing,  // none held: fetched by itself at the first check
        Checking, // asking GitHub
        Current,  // held, and the newest
        Updates,  // held, with a newer commit (Snapshot::update_*) waiting for update()
        Offline,  // GitHub did not answer (Snapshot::problem); the held set is used
    };
    struct Job {
        std::string key; // "configs" for the set (or its update), "tracks/<id>" for a track's extras, "extras" for all
        u64 bytes = 0, done = 0;
        int files = 0, files_done = 0;
        enum class State { Waiting, Going, Failed } state = State::Waiting;
        std::string why; // failed
    };
    struct Snapshot {
        Set set = Set::Missing;
        std::string problem;
        std::string commit; // the held set's
        int tracks = 0, cars = 0; // with a config in the held set
        // Set::Updates (or Missing, once checked): what update() fetches.
        int update_files = 0;
        u64 update_bytes = 0;
        std::vector<std::string> update_tracks, update_cars;
        u64 extras_bytes = 0;      // the extras held
        u64 extras_left_bytes = 0; // every track's extras not held (want_all_extras)
        std::vector<Job> queue; // the one going first
        unsigned arrived = 0;   // counts the jobs done
    };

    explicit Service(Options options);
    ~Service();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    void check();
    void update(); // the set brought to the newest commit checked
    // A track's extras, when its config names any the folder lacks. Nothing when queued already.
    void want_track(const std::string& id);
    void want_all_extras(); // every track's extras
    void cancel(const std::string& key);
    void try_again(const std::string& key);

    unsigned changes() const { return changes_; }
    Snapshot snapshot() const;
    // A track's extras still coming (queued, going or failed), for the launcher's Drive.
    const Job* job(const Snapshot& s, const std::string& key) const;

private:
    enum class Ask { Check, Update, Track, All };
    struct Request {
        Ask ask;
        std::string id;
    };
    void run();
    void do_check();
    bool fetch(Job& job, const std::vector<Entry>& files); // (thread) false: failed or stopped
    void finish_set(const Tree& tree, const Plan& plan); // held.json and tree.json for `tree`
    void publish(); // (m_ held) s_ from the held files and the queue
    void changed() { ++changes_; }
    steam::HttpResponse get(const std::string& url);

    Options o_;
    mutable std::mutex m_;
    std::condition_variable wake_;
    std::deque<Request> asks_;
    bool quit_ = false;
    Snapshot s_;
    Held held_;
    std::optional<Tree> tree_;   // the held set's
    std::optional<Tree> newest_; // the last check's, when newer than held
    std::vector<std::string> later_; // tracks chosen before there was a set
    std::atomic<unsigned> changes_{0};
    std::atomic<bool> stop_job_{false};
    std::string stop_key_;
    std::thread thread_;
};

} // namespace openac::configs
