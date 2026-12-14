#pragma once
// The launcher's heavy jobs and the tracks that want packing (docs/LAUNCHER.md "Jobs", docs/STREAMING.md "Packing on
// the headset"): mods installed and tracks packed in one queue (launcher::JobQueue), and the library's tracks scanned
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
#include <string>
#include <thread>
#include <vector>

namespace openac::app {

using stream::TrackPacking;

class LauncherJobs {
public:
    // `packs`: tracks are packed, as a headset's (their pictures for its GPU); `in_folder`: into the track's own folder,
    // its models removed once the pack is checked (the headset's own folder; elsewhere the app's cache, the models kept).
    LauncherJobs(bool packs, bool in_folder);
    ~LauncherJobs();

    bool packs() const { return packs_; }
    bool models_go() const { return in_folder_; }

    // Jobs (JobQueue's): a mod's archive installed into `content`; a track packed.
    void install(const std::string& archive, const std::string& name, const std::string& content);
    void pack(const std::string& id, const std::string& root);
    void cancel(const std::string& key) { queue_->cancel(key); }
    void retry(const std::string& key) { queue_->retry(key); }
    void dismiss(const std::string& key) { queue_->dismiss(key); }
    void clear_finished() { queue_->clear_finished(); }
    std::vector<launcher::Job> jobs() const { return queue_->jobs(); }
    unsigned changes() const { return queue_->changes() + scan_changes_.load(); }

    // The library's tracks scanned (those not scanned yet first); a track that arrived since the last scan of its
    // content folder and wants its pack is packed when `on_arrival`.
    void scan(const launcher::Library& library, bool on_arrival);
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
    bool packs_ = false, in_folder_ = false;
    std::unique_ptr<launcher::JobQueue> queue_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::map<std::string, Entry> entries_;          // by the track's folder
    std::map<std::string, long long> freed_;        // by the track's folder
    std::map<std::string, std::string> ids_;        // the folder's track id
    std::vector<std::string> to_scan_;              // folders
    std::vector<std::string> arriving_;             // folders whose tracks are packed when they want it
    std::vector<std::string> resume_;               // folders packing when the launcher last ended
    std::atomic<unsigned> scan_changes_{0};
    bool quit_ = false;
    unsigned queue_seen_ = ~0u;
    std::string queued_; // the packs queued when last kept
    std::thread thread_;
};

} // namespace openac::app
