#include "openac/stream/pack_jobs.h"

#include "base/file.h"

#include <SDL3/SDL_iostream.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace openac::stream {

namespace {

// Whether `path` is a folder the system's documents provider serves (a headset's picked folder), not a plain file's.
bool provided(const std::string& path) { return path.rfind("content://", 0) == 0; }

u64 size_of(const std::string& path) {
    try {
        if (const auto f = gt3r::File::open(path)) return f->size();
    } catch (const std::exception&) {
    }
    return 0;
}

void remove_quietly(const std::string& path) {
    if (gt3r::host_path_exists(path)) gt3r::host_remove(path);
}

std::string name_of(const std::string& root) {
    std::string r = root;
    while (r.size() > 1 && r.back() == '/') r.pop_back();
    return r.substr(r.find_last_of('/') + 1);
}

// `from` (a plain file) copied to `to` (anywhere the engine's files write, a headset's picked folder too), in pieces,
// never held whole; stopped between pieces. Throws.
void copy_file(const std::string& from, const std::string& to, const PackProgress& progress, const std::atomic<bool>* stop) {
    SDL_IOStream* in = SDL_IOFromFile(from.c_str(), "rb");
    if (!in) throw std::runtime_error("cannot read " + from);
    SDL_IOStream* out = gt3r::host_open_write(to);
    if (!out) {
        SDL_CloseIO(in);
        throw std::runtime_error("cannot write " + to);
    }
    const Sint64 all = SDL_GetIOSize(in);
    std::vector<u8> piece(8 << 20);
    u64 done = 0;
    std::string error;
    for (;;) {
        if (stop && stop->load()) {
            error = "stopped";
            break;
        }
        const size_t n = SDL_ReadIO(in, piece.data(), piece.size());
        if (n == 0) break;
        if (SDL_WriteIO(out, piece.data(), n) != n) {
            error = "cannot write " + to;
            break;
        }
        done += n;
        if (progress) progress(PackStep::Placing, done, all > 0 ? u64(all) : done);
    }
    SDL_CloseIO(in);
    if (!SDL_CloseIO(out) && error.empty()) error = "cannot write " + to;
    if (error.empty() && all >= 0 && done != u64(all)) error = "cannot read " + from;
    if (!error.empty()) {
        remove_quietly(to);
        if (error == "stopped") throw PackStopped();
        throw std::runtime_error(error);
    }
}

// The pack at `path` opens and was built from the track's models as they are; throws why not.
void check_pack(const std::string& root, const std::string& path) {
    std::string why;
    const std::unique_ptr<TrackPack> pack = TrackPack::open(path, &why);
    if (!pack) throw std::runtime_error("the pack does not open: " + why);
    if (!pack->fresh(root, &why)) throw std::runtime_error("the pack is not of the track's models: " + why);
}

} // namespace

PackNeed pack_need(const std::vector<LayoutCost>& layouts) {
    PackNeed n;
    std::map<std::string, u64> models; // by file, each once
    u64 pack = 0;
    for (const LayoutCost& l : layouts) {
        n.packable &= l.readable;
        n.bytes = std::max(n.bytes, l.rgba_bytes() + l.mesh_bytes());
        n.triangles = std::max(n.triangles, l.triangles), n.far_triangles = std::max(n.far_triangles, l.far_triangles);
        n.ground = std::max({n.ground, l.ground_width, l.ground_depth});
        pack = std::max(pack, l.astc_bytes() + l.mesh_bytes() * 33 / 10);
        // On a Quest 3 (format 6, 2026-12-15): its pictures turned to ASTC at about 0.6 s a MB, its meshes cut, made
        // simpler and joined into blocks at about 0.45 (madrid_2026 69 s, so counted 113; SRP about 20 minutes, 21):
        // over rather than under.
        n.quest_seconds = std::max(n.quest_seconds, float(double(l.astc_bytes()) / (1 << 20) * 0.6 + double(l.mesh_bytes()) / (1 << 20) * 0.45));
        for (const ModelCost& m : l.models) models[m.file] = m.bytes;
    }
    n.over_bytes = n.bytes > kHeadsetMostBytes;
    n.over_triangles = n.triangles > kHeadsetMostTriangles;
    n.over_ground = n.ground > kHeadsetMostGround;
    n.over_far = n.far_triangles > kHeadsetMostFarTriangles;
    n.wants = n.packable && !layouts.empty() && (n.over_bytes || n.over_triangles || n.over_ground || n.over_far);
    n.models = int(models.size());
    for (const auto& [file, bytes] : models) n.model_bytes += bytes;
    // A headset's pack: its pictures as ASTC with their mips, and its meshes 3.3 times over: cut into cells, the cells'
    // made levels and the far blocks of format 6 (built: madrid_2026 502 MB, so counted 502; Los Angeles Canyons 2,073,
    // counted 2,515; SRP 4,730, counted 5,196: over rather than under, the room asked for being from it). Built, the
    // first pass holds the models' pictures as they are beside the meshes (about the models' size) while the pack is
    // written from it.
    n.pack_bytes = pack;
    n.work_bytes = std::max(n.model_bytes + n.model_bytes / 20 + n.pack_bytes, 2 * n.pack_bytes);
    return n;
}

PackNeed pack_need(const std::string& root) { return pack_need(track_cost(root, kHeadsetMostPicture)); }

Removed remove_packed_models(const std::string& root, const std::string& pack_path) {
    Removed r;
    if (pack_path.empty() || find_track_pack(root) != pack_path) {
        r.why = "the pack is not where a drive of the track finds it";
        return r;
    }
    const std::unique_ptr<TrackPack> pack = TrackPack::open(pack_path, &r.why);
    if (!pack) return r;
    if (!pack->fresh(root, &r.why)) return r;
    if (pack->sources().empty()) {
        r.why = "the pack holds no models";
        return r;
    }
    r.ok = true;
    for (const TrackPack::Source& s : pack->sources()) {
        const std::string file = root + "/" + s.file;
        if (!gt3r::host_path_exists(file)) continue;
        if (size_of(file) != s.size || file_print(file) != s.print) continue; // (fresh says it is; to be sure)
        if (gt3r::host_remove(file)) r.files.push_back(s.file), r.bytes += s.size;
    }
    return r;
}

PackResult pack_track(const PackPlan& plan, const PackProgress& progress, const std::atomic<bool>* stop) {
    if (plan.root.empty() || plan.work.empty() || plan.out.empty()) throw std::runtime_error("no folder to pack in");
    // Its models all there: a track whose pack stands for some of them is packed already (built again from what is
    // left, its pack would lose the rest).
    int there = 0;
    for (const std::string& f : track_model_files(plan.root)) there += gt3r::host_path_exists(plan.root + "/" + f);
    if (there == 0) throw std::runtime_error("its models are not in its folder");
    if (const std::string found = find_track_pack(plan.root); !found.empty())
        if (const std::unique_ptr<TrackPack> old = TrackPack::open(found))
            for (const TrackPack::Source& s : old->sources())
                if (!gt3r::host_path_exists(plan.root + "/" + s.file)) throw std::runtime_error("it is packed already: " + s.file + " is in its pack alone");
    gt3r::host_make_dir(plan.work);
    const std::string built = plan.work + "/" + name_of(plan.root) + ".packing";
    const auto clear = [&] {
        for (const char* end : {"", ".part", ".first", ".first.part"}) remove_quietly(built + end);
    };
    clear();
    PackOptions opt = plan.options;
    opt.stop = stop;
    PackResult result;
    try {
        const PackBuilt b = build_track_pack(plan.root, built, opt, [&](PackStage s, u64 done, u64 of) {
            if (progress) progress(s == PackStage::Models ? PackStep::Models : PackStep::Pictures, done, of);
        });
        result.notes = b.notes;
        check_pack(plan.root, built);
        if (stop && stop->load()) throw PackStopped();
        // In place: where it is a plain file too, renamed; into a provided folder, copied (beside it, then renamed).
        if (!provided(plan.out) && !provided(built)) {
            const size_t slash = plan.out.find_last_of('/');
            if (slash != std::string::npos) gt3r::host_make_dir(plan.out.substr(0, slash));
            if (!gt3r::host_rename(built, plan.out)) throw std::runtime_error("cannot put the pack at " + plan.out);
        } else {
            copy_file(built, plan.out + ".part", progress, stop);
            if (!gt3r::host_rename(plan.out + ".part", plan.out)) {
                remove_quietly(plan.out + ".part");
                throw std::runtime_error("cannot put the pack at " + plan.out);
            }
        }
    } catch (...) {
        clear();
        throw;
    }
    clear();
    try {
        check_pack(plan.root, plan.out);
    } catch (...) {
        remove_quietly(plan.out); // (not one a drive should find)
        throw;
    }
    result.pack_bytes = size_of(plan.out);
    if (plan.remove_models) {
        if (progress) progress(PackStep::Removing, 0, 1);
        const Removed r = remove_packed_models(plan.root, plan.out);
        if (!r.ok) result.notes.push_back("its models kept: " + r.why);
        result.removed = r.files, result.removed_bytes = r.bytes;
        if (progress) progress(PackStep::Removing, 1, 1);
    }
    return result;
}

float pack_share(PackStep step, u64 done, u64 of, bool pictures) {
    const float f = of > 0 ? std::clamp(float(double(done) / double(of)), 0.0f, 1.0f) : 0.0f;
    // (LA Canyons on the Quest: about a quarter of its time cutting the models and making their levels, most of the
    // rest its pictures)
    const float models = pictures ? 0.3f : 0.9f, prepared = pictures ? 0.62f : 0;
    switch (step) {
    case PackStep::Models: return models * f;
    case PackStep::Pictures: return models + prepared * f;
    case PackStep::Placing: return models + prepared + 0.06f * f;
    case PackStep::Removing: return 0.96f + 0.04f * f;
    }
    return 0;
}

} // namespace openac::stream
