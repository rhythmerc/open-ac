#pragma once
// The launcher's heavy work, one job at a time on a thread of its own (docs/LAUNCHER.md "Jobs"): tracks packed
// (stream/pack_jobs.h), mods installed from their archives (mods/install.h), a car's LODs built (app/car_lod_files.h) and
// the headset's shaders (app/shader_builder.h). They take the machine's memory, storage and cores, so they go in turn;
// downloads go beside them. Drive is grayed while a pack or an install waits or goes (holds_drive()); pressed while the
// shaders or its car's LODs are, the starting screen waits for them. Jobs wait
// their turn, go, and end done or failed: a done one stays until cleared, a failed one until tried again or given up.

#include "openac/mods/install.h"
#include "openac/stream/pack_jobs.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace openac::launcher {

struct Job {
    enum class Kind { Pack, Install, Lods, Shaders };
    enum class State { Waiting, Going, Done, Failed };
    Kind kind = Kind::Pack;
    std::string id;   // a pack's: the track's folder's name; an install's: its archive (a path, or a picked document's); LODs': the car's folder
    std::string root; // a pack's: the track's folder; an install's: the folder it installs into
    std::string name; // an install's: the archive's file name; LODs': the car's name
    State state = State::Waiting;
    int step = 0;         // a pack's: stream::PackStep
    u64 done = 0, of = 0; // in its step (an install's: bytes written of the archive's)
    float share = 0;      // of the whole job, 0..1
    std::string why;      // failed: why
    stream::PackResult packed; // a pack's, done
    mods::Installed installed; // an install's, done (and as far as it went, failed)
    u64 before = 0, after = 0; // LODs', done: the car's own model's triangles (0: it was not over the budget)
    int levels = 0;            // and the lower levels made
    std::string key() const { return (kind == Kind::Pack ? "pack/" : kind == Kind::Install ? "mod/" : kind == Kind::Lods ? "lods/" : "shaders/") + id; }
    bool open() const { return state == State::Waiting || state == State::Going; }
    bool holds_drive() const { return open() && (kind == Kind::Pack || kind == Kind::Install); }
};

class JobQueue {
public:
    using Progress = std::function<void(int step, u64 done, u64 of)>;
    // What a job does: fills in its result (`job.packed`, `job.installed`), telling how far it is; throws when it
    // fails (`job` kept as far as it got), stream::PackStopped once `stop` is set.
    using Run = std::function<void(Job& job, const Progress& progress, const std::atomic<bool>& stop)>;

    // `pictures`: its packs prepare their pictures (a headset's), which takes most of a pack's time.
    explicit JobQueue(Run run, bool pictures = true);
    ~JobQueue(); // the job going stopped, the thread ended

    // Queued at the end (false: it is waiting or going already). A done or failed one of the same key is queued again.
    bool add(Job job);
    void first(const std::string& key);  // a waiting one put before the others that wait
    void cancel(const std::string& key); // waiting or failed: taken off; going: stopped and taken off
    void retry(const std::string& key);  // a failed one queued again, at the end
    void dismiss(const std::string& key); // a done or failed one taken off
    void clear_finished();               // the done and failed ones taken off

    std::vector<Job> jobs() const; // in the order queued
    unsigned changes() const { return changes_.load(); }
    bool idle() const;      // nothing waiting or going
    void wait_idle() const; // (tests)

private:
    void work();
    Run run_;
    bool pictures_ = true;
    mutable std::mutex m_;
    mutable std::condition_variable cv_;
    std::vector<Job> jobs_;
    std::atomic<unsigned> changes_{0};
    std::atomic<bool> stop_{false}; // the job going
    bool quit_ = false;
    std::string going_; // its key
    std::thread thread_;
};

} // namespace openac::launcher
