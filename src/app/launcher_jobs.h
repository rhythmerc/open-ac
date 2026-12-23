#pragma once
// The launcher's heavy jobs and the tracks that want packing (docs/LAUNCHER.md "Jobs", docs/STREAMING.md "Packing on
// the headset"): mods installed, tracks packed, cars' LODs and the headset's shaders built in one queue (launcher::JobQueue), and the library's tracks scanned
// for whether they want their pack (stream::pack_need, from their models' headers, on a thread of its own; kept in
// packs.json in the player's folder with the room each pack freed and the packs queued).

#include "openac/launcher/job_queue.h"
#include "openac/launcher/library.h"
#include "openac/stream/pack_jobs.h"

#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace openac::app {

using stream::TrackPacking;

class LauncherJobs {
public:
    // `packs`: tracks are packed, as a headset's (their pictures for its GPU); `in_folder`: into the track's own folder,
    // its models removed once the pack is checked (the headset's own folder; elsewhere the app's cache, the models kept).
    // `lods`: cars' LODs built (the headset's; a PC's whose drives have --light-car on).
    LauncherJobs(bool packs, bool lods, bool in_folder);
    ~LauncherJobs();

    bool packs() const { return packs_; }
    bool models_go() const { return in_folder_; }

    // Jobs (JobQueue's): a mod's archive installed into `content`; a track packed.
    void install(const std::string& archive, const std::string& name, const std::string& content);
    void pack(const std::string& id, const std::string& root);
    // The headset's shaders built into `file` (app/shader_builder.h), where they are to be.
    void shaders(const std::string& file, int msaa, bool filmic);
    // A car chosen, installed or on the grid (its folder, its name): looked at once a session, and its LODs built when it
    // lacks some (app/car_lod_files.h). `now`: before the others that wait.
    void want_lods(const std::string& car, const std::string& name, bool now);
    // What a drive in the car `own` beside `others` (folders) waits for: that car's or theirs LODs, the shaders. None:
    // nothing. The LODs of cars it does not have are given up (built when they are wanted again).
    struct Hold {
        std::string line; // "Building LODs for Honda CR-V"
        float share = 0;
    };
    std::optional<Hold> hold(const std::string& own, const std::vector<std::string>& others) const;
    void drop_other_lods(const std::string& own, const std::vector<std::string>& others);
    void cancel(const std::string& key) { queue_->cancel(key); }
    void retry(const std::string& key) { queue_->retry(key); }
    void dismiss(const std::string& key) { queue_->dismiss(key); }
    void clear_finished() { queue_->clear_finished(); }
    std::vector<launcher::Job> jobs() const { return queue_->jobs(); }
    unsigned changes() const { return queue_->changes() + scan_changes_.load(); }

    // The library's tracks scanned (those not scanned yet first).
    void scan(const launcher::Library& library);
    // A track scanned again (packed, or changed).
    void rescan(const std::string& id, const std::string& root);
    std::map<std::string, TrackPacking> tracks() const; // by id

private:
    struct Entry {
        std::string key; // its models' names, sizes and times
        TrackPacking packing;
    };
    void scanning();
    void save() const; // (under m_)
    void load();
    bool packs_ = false, lods_ = false, in_folder_ = false;
    std::unique_ptr<launcher::JobQueue> queue_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::map<std::string, Entry> entries_;          // by the track's folder
    std::map<std::string, long long> freed_;        // by the track's folder
    std::map<std::string, std::string> ids_;        // the folder's track id
    std::vector<std::string> to_scan_;              // folders
    std::vector<std::string> resume_;               // folders packing when the launcher last ended
    std::atomic<unsigned> scan_changes_{0};
    bool quit_ = false;
    unsigned queue_seen_ = ~0u;
    struct Car {
        std::string folder, name;
        bool now = false;
    };
    std::vector<Car> cars_to_look_;      // (the one being looked at among them until its job, if any, is queued)
    std::set<std::string> cars_looked_;  // folders
    std::string shader_file_;
    int shader_msaa_ = 2;
    bool shader_filmic_ = true;
    std::string queued_; // the packs queued when last kept
    std::thread thread_;
};

} // namespace openac::app
