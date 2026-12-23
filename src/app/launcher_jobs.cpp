#include "launcher_jobs.h"

#include "app/car_files.h"
#include "app/car_lod_files.h"
#include "app/shader_builder.h"
#include "openac/base/json.h"
#include "openac/base/user_data.h"
#include "openac/configs/service.h"
#include "openac/formats/ac/ac_text.h"

#include "base/file.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>

namespace openac::app {

namespace {

std::string packs_file() { return user_data_folder() + "/packs.json"; }
std::string work_folder() { return user_data_folder() + "/cache/tracks"; }

// What a track's models are now: each top-level model's name, size and time (a model changed or added: scanned again).
std::string models_key(const std::string& root) {
    std::string key = "rule 2;"; // (the rule's: a track scanned by an older one is scanned again)
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(root)) {
        if (e.dir || e.name.size() < 4) continue;
        std::string end = e.name.substr(e.name.size() - 4);
        std::transform(end.begin(), end.end(), end.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (end == ".kn5") key += e.name + ":" + std::to_string(e.size) + ":" + std::to_string(e.mtime) + ";";
    }
    return key;
}

u64 size_of(const std::string& path) {
    try {
        if (const auto f = gt3r::File::open(path)) return f->size();
    } catch (const std::exception&) {
    }
    return 0;
}

std::string gb(u64 bytes) {
    char out[32];
    std::snprintf(out, sizeof out, "%.1f GB", double(bytes) / 1e9);
    return out;
}

// A car's name as its ui_car.json gives it, else its folder's.
std::string car_name(const std::string& folder) {
    std::string name;
    if (const auto bytes = gt3r::read_host_file(folder + "/ui/ui_car.json"))
        name = ac::ui_json_name(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    return name.empty() ? base_name(folder) : name;
}

u64 room_free() {
    std::error_code e;
    const auto s = std::filesystem::space(user_data_folder(), e);
    return e ? 0 : s.available;
}

} // namespace

LauncherJobs::LauncherJobs(bool packs, bool lods, bool in_folder) : packs_(packs), lods_(lods), in_folder_(in_folder) {
    load();
    // What a build left when the launcher ended under it (a drive started on the headset ends the launcher).
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(work_folder()))
        if (!e.dir && e.name.find(".packing") != std::string::npos) gt3r::host_remove(work_folder() + "/" + e.name);
    queue_ = std::make_unique<launcher::JobQueue>(
        [this](launcher::Job& job, const launcher::JobQueue::Progress& progress, const std::atomic<bool>& stop) {
            if (job.kind == launcher::Job::Kind::Install) {
                std::string error;
                const bool ok = mods::install_archive(job.id, job.root, user_data_folder() + "/mod-scratch", job.installed, error,
                                                      [&](uint64_t w, uint64_t t) { progress(0, w, t); }, &stop);
                std::printf("installed %s: %zu added, %zu updated, %zu skipped%s%s\n", job.name.c_str(), job.installed.added.size(),
                            job.installed.updated.size(), job.installed.skipped.size(), error.empty() ? "" : ": ", error.c_str());
                if (stop) throw stream::PackStopped();
                if (!ok) throw std::runtime_error(error);
                for (const auto* list : {&job.installed.added, &job.installed.updated}) // (cars/<id>; not a skin's)
                    for (const std::string& p : *list)
                        if (p.rfind("cars/", 0) == 0 && p.find('/', 5) == std::string::npos) {
                            const std::string folder = job.root + "/" + p;
                            {
                                std::lock_guard lock(m_);
                                cars_looked_.erase(folder); // (another model now, maybe)
                            }
                            want_lods(folder, "", false);
                        }
                return;
            }
            if (job.kind == launcher::Job::Kind::Lods) {
                const auto t0 = std::chrono::steady_clock::now();
                const LodsBuilt b = build_lods(job.id, OtherCarsOptions{}, [&](float share) { progress(0, u64(share * 1000), 1000); }, stop);
                job.before = b.before, job.after = b.after, job.levels = b.levels;
                std::printf("LODs of %s: %zu triangles to %zu, %d lower levels, in %.1f s\n", job.id.c_str(), b.before, b.after, b.levels,
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
                return;
            }
            if (job.kind == launcher::Job::Kind::Shaders) {
                ShaderBuilder shaders;
                shaders.start(shader_file_, shader_msaa_, shader_filmic_);
                for (int shown = -1; shaders.busy();) {
                    if (stop) throw stream::PackStopped(); // (its device closed first, by the builder's end)
                    if (const int at = int(shaders.share() * 100); at != shown) progress(0, u64(shown = at), 100);
                    SDL_Delay(20);
                }
                if (!shaders.built()) throw std::runtime_error("the drive builds them itself");
                return;
            }
            stream::PackNeed need;
            {
                std::lock_guard lock(m_);
                if (const auto e = entries_.find(job.root); e != entries_.end()) need = e->second.packing.need;
            }
            if (need.work_bytes == 0) need = stream::pack_need(job.root);
            if (const u64 free = room_free(); free > 0 && free < need.work_bytes)
                throw std::runtime_error("needs " + gb(need.work_bytes) + " free while it works, " + gb(free) + " free");
            stream::PackPlan plan;
            plan.root = job.root, plan.work = work_folder();
            plan.out = in_folder_ ? stream::track_folder_pack(job.root) : stream::track_pack_path(job.root);
            plan.remove_models = in_folder_;
            plan.options.astc = true, plan.options.originals = false, plan.options.max_picture = u32(stream::kHeadsetMostPicture);
            plan.options.csp_configs = configs::default_folder();
            const auto t0 = std::chrono::steady_clock::now();
            job.packed = stream::pack_track(plan, [&](stream::PackStep s, u64 done, u64 of) { progress(int(s), done, of); }, &stop);
            std::printf("packed %s: %.0f MB in %.0f s, %zu models removed (%.0f MB)\n", job.id.c_str(), double(job.packed.pack_bytes) / 1e6,
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), job.packed.removed.size(),
                        double(job.packed.removed_bytes) / 1e6);
            {
                std::lock_guard lock(m_);
                if (in_folder_) freed_[job.root] = (long long)job.packed.removed_bytes - (long long)job.packed.pack_bytes;
            }
            rescan(job.id, job.root);
        },
        packs);
    thread_ = std::thread([this] { scanning(); });
}

LauncherJobs::~LauncherJobs() {
    {
        std::lock_guard lock(m_);
        quit_ = true;
    }
    cv_.notify_all();
    thread_.join();
    queue_.reset();
}

void LauncherJobs::install(const std::string& archive, const std::string& name, const std::string& content) {
    launcher::Job j;
    j.kind = launcher::Job::Kind::Install, j.id = archive, j.root = content, j.name = name;
    queue_->add(j);
}

void LauncherJobs::pack(const std::string& id, const std::string& root) {
    if (!packs_) return;
    launcher::Job j;
    j.kind = launcher::Job::Kind::Pack, j.id = id, j.root = root;
    queue_->add(j);
    cv_.notify_all(); // (the queue kept)
}

void LauncherJobs::shaders(const std::string& file, int msaa, bool filmic) {
    if (!ShaderBuilder::wanted(file, msaa, filmic)) return;
    shader_file_ = file, shader_msaa_ = msaa, shader_filmic_ = filmic; // (before its job is there to read them)
    launcher::Job j;
    j.kind = launcher::Job::Kind::Shaders;
    queue_->add(j);
}

void LauncherJobs::want_lods(const std::string& car, const std::string& name, bool now) {
    if (!lods_ || car.empty()) return;
    {
        std::lock_guard lock(m_);
        if (!cars_looked_.insert(car).second) {
            if (now) queue_->first("lods/" + car);
            return;
        }
        cars_to_look_.insert(now ? cars_to_look_.begin() : cars_to_look_.end(), {car, name, now});
    }
    cv_.notify_all();
}

std::optional<LauncherJobs::Hold> LauncherJobs::hold(const std::string& own, const std::vector<std::string>& others) const {
    std::lock_guard lock(m_);
    const auto has = [&](const std::string& car) { return car == own || std::find(others.begin(), others.end(), car) != others.end(); };
    std::optional<Hold> out;
    bool going = false;
    for (const launcher::Job& j : queue_->jobs()) {
        const bool lods = j.kind == launcher::Job::Kind::Lods && has(j.id);
        if (!j.open() || (!lods && j.kind != launcher::Job::Kind::Shaders)) continue;
        if (out && (going || j.state != launcher::Job::State::Going)) continue; // (the one going, else the first)
        out = Hold{lods ? "Building LODs for " + j.name : "Building shaders", j.share};
        going = j.state == launcher::Job::State::Going;
    }
    // (whether its own car lacks any is not known yet: a moment)
    if (!out && std::any_of(cars_to_look_.begin(), cars_to_look_.end(), [&](const Car& c) { return c.folder == own; })) out = Hold{"Looking at the car", 0};
    return out;
}

void LauncherJobs::drop_other_lods(const std::string& own, const std::vector<std::string>& others) {
    std::lock_guard lock(m_);
    const auto has = [&](const std::string& car) { return car == own || std::find(others.begin(), others.end(), car) != others.end(); };
    for (const launcher::Job& j : queue_->jobs())
        if (j.kind == launcher::Job::Kind::Lods && j.open() && !has(j.id)) queue_->cancel(j.key()), cars_looked_.erase(j.id);
}

void LauncherJobs::scan(const launcher::Library& library) {
    if (!packs_) return;
    {
        std::lock_guard lock(m_);
        std::vector<std::string> fresh, seen;
        for (const launcher::Track& t : library.tracks) {
            if (!t.here) continue;
            const std::string folder = library.track_folder(t.id);
            ids_[folder] = t.id;
            if (!entries_.count(folder)) {
                fresh.push_back(folder);
            } else {
                seen.push_back(folder);
            }
            // Packing when the launcher last ended: again.
            if (const auto r = std::find(resume_.begin(), resume_.end(), folder); r != resume_.end()) {
                resume_.erase(r);
                launcher::Job j;
                j.kind = launcher::Job::Kind::Pack, j.id = t.id, j.root = folder;
                queue_->add(j);
            }
        }
        to_scan_ = fresh;
        to_scan_.insert(to_scan_.end(), seen.begin(), seen.end());
    }
    cv_.notify_all();
}

void LauncherJobs::rescan(const std::string& id, const std::string& root) {
    {
        std::lock_guard lock(m_);
        ids_[root] = id;
        entries_.erase(root);
        to_scan_.insert(to_scan_.begin(), root);
    }
    cv_.notify_all();
}

std::map<std::string, TrackPacking> LauncherJobs::tracks() const {
    std::lock_guard lock(m_);
    std::map<std::string, TrackPacking> out;
    for (const auto& [folder, e] : entries_)
        if (const auto id = ids_.find(folder); id != ids_.end()) out[id->second] = e.packing;
    return out;
}

void LauncherJobs::scanning() {
    std::unique_lock lock(m_);
    for (;;) {
        cv_.wait_for(lock, std::chrono::seconds(1), [&] { return quit_ || !to_scan_.empty() || !cars_to_look_.empty() || queue_->changes() != queue_seen_; });
        if (quit_) return;
        if (queue_->changes() != queue_seen_) { // (the packs queued kept, as they change)
            queue_seen_ = queue_->changes();
            std::string queued;
            for (const launcher::Job& j : queue_->jobs())
                if (j.kind == launcher::Job::Kind::Pack && (j.state == launcher::Job::State::Waiting || j.state == launcher::Job::State::Going)) queued += j.root + "\n";
            if (queued != queued_) queued_ = queued, save();
        }
        if (!cars_to_look_.empty()) { // (before the tracks: Drive may wait for it)
            Car car = cars_to_look_.front();
            lock.unlock();
            LodsWanted wanted;
            try {
                wanted = lods_wanted(car.folder, OtherCarsOptions{});
            } catch (const std::exception& e) {
                std::fprintf(stderr, "%s: %s\n", car.folder.c_str(), e.what());
            }
            if (wanted.any() && car.name.empty()) car.name = car_name(car.folder);
            lock.lock();
            if (wanted.any()) {
                launcher::Job j;
                j.kind = launcher::Job::Kind::Lods, j.id = j.root = car.folder, j.name = car.name;
                queue_->add(j);
                if (car.now) queue_->first(j.key());
            }
            std::erase_if(cars_to_look_, [&](const Car& c) { return c.folder == car.folder; });
            continue;
        }
        if (to_scan_.empty()) continue;
        const std::string folder = to_scan_.front();
        to_scan_.erase(to_scan_.begin());
        const auto had = entries_.find(folder);
        const std::string kept_key = had == entries_.end() ? "\n" : had->second.key;
        const TrackPacking kept = had == entries_.end() ? TrackPacking{} : had->second.packing;
        lock.unlock();
        // (on the headset each of these is a call to its documents provider: outside the lock)
        Entry e;
        const std::string pack = stream::find_track_pack(folder);
        if (!pack.empty()) {
            e.packing.state = TrackPacking::State::Packed, e.packing.pack_bytes = size_of(pack), e.key = "packed";
        } else {
            e.key = models_key(folder);
            if (e.key == kept_key && kept.state != TrackPacking::State::Packed) e.packing = kept;
            else {
                const Uint64 t0 = SDL_GetTicksNS();
                e.packing.need = stream::pack_need(folder);
                e.packing.state = e.packing.need.wants ? TrackPacking::State::Wants : TrackPacking::State::Fits;
                std::printf("%s: %s (%.0f ms)\n", folder.c_str(), e.packing.need.wants ? "wants its pack" : "fits", double(SDL_GetTicksNS() - t0) / 1e6);
            }
        }
        lock.lock();
        if (const auto f = freed_.find(folder); f != freed_.end()) e.packing.freed = f->second, e.packing.freed_known = true;
        const bool changed = had == entries_.end() || kept_key != e.key || kept.state != e.packing.state;
        entries_[folder] = e;
        if (changed) save();
        ++scan_changes_;
    }
}

void LauncherJobs::load() {
    const auto bytes = gt3r::read_host_file(packs_file());
    if (!bytes) return;
    const auto v = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!v) return;
    for (const auto& [folder, t] : (*v)["tracks"].as_object()) {
        Entry e;
        e.key = t["key"].as_string();
        stream::PackNeed& n = e.packing.need;
        e.packing.state = t["state"].as_string() == "wants" ? TrackPacking::State::Wants : TrackPacking::State::Fits;
        n.wants = e.packing.state == TrackPacking::State::Wants;
        n.bytes = u64(t["bytes"].as_number()), n.triangles = u64(t["triangles"].as_number()), n.ground = float(t["ground"].as_number());
        const std::string over = t["over"].as_string();
        n.over_bytes = over.find('b') != std::string::npos, n.over_triangles = over.find('t') != std::string::npos, n.over_ground = over.find('g') != std::string::npos;
        n.over_far = over.find('f') != std::string::npos;
        n.models = int(t["models"].as_number()), n.model_bytes = u64(t["model_bytes"].as_number());
        n.pack_bytes = u64(t["pack_bytes"].as_number()), n.work_bytes = u64(t["work_bytes"].as_number());
        if (e.key != "packed") entries_[folder] = e; // (a pack's state is looked at again)
        else entries_[folder] = Entry{"packed", {TrackPacking::State::Packed}};
    }
    for (const auto& [folder, n] : (*v)["freed"].as_object()) freed_[folder] = (long long)n.as_number();
    for (const json::Value& q : (*v)["queue"].as_array())
        if (q.is_string()) resume_.push_back(q.as_string());
}

void LauncherJobs::save() const {
    if (user_data_folder().empty()) return;
    json::Value v, tracks{json::Value::Object{}}, freed{json::Value::Object{}}, queue{json::Value::Array{}};
    for (const auto& [folder, e] : entries_) {
        json::Value t;
        const stream::PackNeed& n = e.packing.need;
        t.set("key", e.key);
        t.set("state", e.packing.state == TrackPacking::State::Wants ? "wants" : e.packing.state == TrackPacking::State::Packed ? "packed" : "fits");
        t.set("bytes", double(n.bytes)), t.set("triangles", double(n.triangles)), t.set("ground", double(n.ground));
        t.set("over", std::string(n.over_bytes ? "b" : "") + (n.over_triangles ? "t" : "") + (n.over_ground ? "g" : "") + (n.over_far ? "f" : ""));
        t.set("models", n.models), t.set("model_bytes", double(n.model_bytes)), t.set("pack_bytes", double(n.pack_bytes)), t.set("work_bytes", double(n.work_bytes));
        tracks.set(folder, t);
    }
    for (const auto& [folder, n] : freed_) freed.set(folder, double(n));
    if (queue_)
        for (const launcher::Job& j : queue_->jobs())
            if (j.kind == launcher::Job::Kind::Pack && (j.state == launcher::Job::State::Waiting || j.state == launcher::Job::State::Going)) queue.push(j.root);
    for (const std::string& r : resume_) queue.push(r); // (not in this library yet)
    v.set("tracks", tracks), v.set("freed", freed), v.set("queue", queue);
    gt3r::host_make_dir(user_data_folder());
    replace_user_file(packs_file(), v.write(1) + "\n");
}

} // namespace openac::app
