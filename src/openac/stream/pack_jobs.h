#pragma once
// Packing a track where it is driven (docs/STREAMING.md "Packing on the headset"): whether a track wants its pack, the
// pack built and put in place, the models it stands for removed once it is checked, and the queue that runs them is launcher/job_queue.h.

#include "openac/stream/track_cost.h"
#include "openac/stream/track_pack.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace openac::stream {

// What a headset holds of a track drawn from its models (the Quest 3, measured: docs/STREAMING.md "Which tracks want a
// pack"). A track past any of them wants its pack.
constexpr u64 kHeadsetMostBytes = 2560ull << 20; // its pictures (RGBA) and meshes together: 2.5 GB
constexpr u64 kHeadsetMostTriangles = 10'000'000;
constexpr float kHeadsetMostGround = 10'000; // m: its ground across, the longer way
// Its triangles drawn from anywhere (LayoutCost::far_triangles): Kunos' most 1.4 M (Nordschleife), a mod with no draw
// distances 3.05 M of its 3.05 M, three times Spa's triangles in view from its pit lane. A pack cuts them by square,
// with levels.
constexpr u64 kHeadsetMostFarTriangles = 2'000'000;
constexpr int kHeadsetMostPicture = 2048;    // the pictures counted as a headset's drive holds them (--max-picture)

// Whether a track wants its pack, and what packing it would take.
struct PackNeed {
    bool wants = false;
    bool packable = true; // every model read (an encrypted one cannot be packed)
    bool over_bytes = false, over_triangles = false, over_ground = false, over_far = false;
    // The most of any layout's: its pictures and meshes, its triangles, its ground across.
    u64 bytes = 0, triangles = 0, far_triangles = 0;
    float ground = 0;
    int models = 0;      // the model files a pack stands for (every layout's, each once)
    u64 model_bytes = 0; // their size
    u64 pack_bytes = 0;  // a headset's pack of them, about
    u64 work_bytes = 0;  // the room a build takes while it works, about
    float quest_seconds = 0; // a build on a Quest 3, about
};
// From the layouts' costs (track_cost with kHeadsetMostPicture).
PackNeed pack_need(const std::vector<LayoutCost>& layouts);
// From the track's models' headers.
PackNeed pack_need(const std::string& root);

// A track as a scan of the library has it (app/launcher_jobs.h): it fits as it is, wants its pack, or is packed.
struct TrackPacking {
    enum class State { Fits, Wants, Packed };
    State state = State::Fits;
    PackNeed need;           // Wants: its figures
    u64 pack_bytes = 0;      // Packed: its pack's size
    long long freed = 0;     // Packed here: the models' bytes removed less the pack's
    bool freed_known = false;
};

// A track's pack, built where it is driven.
struct PackPlan {
    std::string root; // the track's folder (a headset's content:// folder too)
    std::string work; // a folder of this machine's own files to build in (the app's cache)
    // Where the pack goes: the track's own open-ac.pack (track_folder_pack: a headset's), or the app's cache's
    // (track_pack_path). Either is where find_track_pack looks.
    std::string out;
    bool remove_models = false; // the models it stands for removed once it is in place and checked (remove_packed_models)
    PackOptions options;        // (its `stop` is pack_track's)
};

// The steps of packing a track, in order.
enum class PackStep { Models, Pictures, Placing, Removing };

struct PackResult {
    u64 pack_bytes = 0;
    u64 removed_bytes = 0;            // the models removed
    std::vector<std::string> removed; // their files, in the track's folder
    std::vector<std::string> notes;   // the build's
};

using PackProgress = std::function<void(PackStep, u64 done, u64 of)>;

// Builds the track's pack in `plan.work`, checks it was built from the models as they are, puts it at `plan.out`
// (copied, where that is another kind of folder), checks it there, then removes the models when asked. Throws
// (PackStopped once `stop` is set) before anything of the track is changed: what it made is removed, and the models
// stay. Each step's figures: Models, the models' bytes cut; Pictures, the pictures prepared; Placing, the bytes copied.
PackResult pack_track(const PackPlan& plan, const PackProgress& progress = {}, const std::atomic<bool>* stop = nullptr);

// The models a track's pack stands for removed from its folder: only when the pack at `pack` is the one a drive of
// the track finds (find_track_pack), opens, and was built from the models as they are (TrackPack::fresh); then each of
// its sources that is there, the same size and print as the pack has it. Nothing else of the folder is touched.
struct Removed {
    bool ok = false;  // the pack checked (then each file below went)
    std::string why;  // when not
    std::vector<std::string> files;
    u64 bytes = 0;
};
Removed remove_packed_models(const std::string& root, const std::string& pack);

// A packing job's share done, 0..1, by its step and how far that is: the models cut, the pictures prepared (`pictures`:
// a headset's pack, which takes most of the time), the pack copied in place, the models removed.
float pack_share(PackStep step, u64 done, u64 of, bool pictures);

} // namespace openac::stream
