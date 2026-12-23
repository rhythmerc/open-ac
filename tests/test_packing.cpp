// Packing a track where it is driven (stream/pack_jobs.h, docs/STREAMING.md "Packing on the headset"): whether a track
// wants its pack, the pack built and put in place, the models removed only once it is checked, and the queue that packs
// one track at a time. The tracks are the tests' own small files.

#include "test_framework.h"

#include "base/file.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/launcher/job_queue.h"
#include "openac/stream/pack_jobs.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

namespace ac = openac::ac;
namespace stream = openac::stream;
namespace fs = std::filesystem;
using gt3r::Bytes;

namespace {

// A 4x4 DXT1 picture of one 5:6:5 color.
Bytes dxt1(gt3r::u16 color) {
    Bytes b(128 + 8, 0);
    auto put32 = [&](size_t at, gt3r::u32 v) {
        for (int k = 0; k < 4; ++k) b[at + size_t(k)] = gt3r::u8(v >> (8 * k));
    };
    std::memcpy(b.data(), "DDS ", 4);
    put32(4, 124), put32(8, 0x1007), put32(12, 4), put32(16, 4), put32(76, 32), put32(80, 4);
    std::memcpy(b.data() + 84, "DXT1", 4);
    b[128] = gt3r::u8(color), b[129] = gt3r::u8(color >> 8);
    return b;
}

// A model of a strip of road `length` m long along x, a quad every 5 m, with a picture of `color`.
Bytes road_model(float length, gt3r::u16 color) {
    ac::Kn5 m;
    m.textures.push_back({"asphalt.dds", dxt1(color)});
    ac::Kn5::Material mt;
    mt.name = "asphalt", mt.shader = "ksPerPixel", mt.textures["txDiffuse"] = "asphalt.dds";
    m.materials = {mt};
    ac::Kn5::Node root;
    root.name = "root", root.parent = -1, root.matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    m.nodes.push_back(root);
    ac::Kn5::Node n;
    n.kind = ac::Kn5::Node::Mesh, n.name = "1ROAD", n.parent = 0, n.material = 0, n.lod_out = 500;
    for (float x = 0; x < length - 1e-3f; x += 5) {
        const gt3r::u16 v = gt3r::u16(n.vertices.size());
        for (const auto& [px, pz] : {std::pair{x, 1.0f}, {x, 5.0f}, {x + 5, 1.0f}, {x + 5, 5.0f}}) {
            ac::Kn5::Vertex vx{};
            vx.pos[0] = px, vx.pos[2] = pz, vx.normal[1] = 1;
            n.vertices.push_back(vx);
        }
        for (gt3r::u16 i : {0, 1, 2, 2, 1, 3}) n.indices.push_back(gt3r::u16(v + i));
    }
    m.nodes.push_back(n);
    return ac::write_kn5(m);
}

void write(const fs::path& p, const Bytes& b) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

// A track of two models a layout names (road.kn5, pits.kn5) and one it does not (spare.kn5), with its layout's
// files beside them: what packing must leave as it is.
fs::path small_track(const fs::path& dir) {
    const fs::path root = dir / "tracks" / "coast";
    fs::remove_all(root);
    write(root / "road.kn5", road_model(60, 0x1234));
    write(root / "pits.kn5", road_model(20, 0x4321));
    write(root / "spare.kn5", road_model(10, 0x00ff));
    write(root / "models.ini", std::string("[MODEL_0]\nFILE=road.kn5\nPOSITION=0,0,0\n[MODEL_1]\nFILE=pits.kn5\nPOSITION=0,0,0\n"));
    write(root / "data" / "surfaces.ini", std::string("[SURFACE_0]\nKEY=ROAD\nFRICTION=0.98\n"));
    write(root / "ai" / "fast_lane.ai", std::string("a line"));
    write(root / "ui" / "ui_track.json", std::string("{\"name\": \"Coast\"}"));
    return root;
}

stream::PackPlan plan_for(const fs::path& root, const std::string& work, bool in_folder) {
    stream::PackPlan p;
    p.root = root.string(), p.work = work;
    p.out = in_folder ? stream::track_folder_pack(root.string()) : (fs::path(work) / "coast.pack").string();
    p.remove_models = in_folder;
    p.options.cell = 10, p.options.astc = true, p.options.originals = false, p.options.threads = 1;
    return p;
}

bool there(const fs::path& p) { return fs::exists(p); }

// Every file under `dir`, as paths in it.
std::vector<std::string> files_in(const fs::path& dir) {
    std::vector<std::string> out;
    if (!fs::exists(dir)) return out;
    for (const auto& e : fs::recursive_directory_iterator(dir))
        if (e.is_regular_file()) out.push_back(fs::relative(e.path(), dir).generic_string());
    std::sort(out.begin(), out.end());
    return out;
}

stream::LayoutCost layout(gt3r::u64 texels, gt3r::u64 triangles, float ground_km, gt3r::u64 model_mb = 300) {
    stream::LayoutCost l;
    l.texels = texels, l.triangles = triangles, l.vertices = triangles; // (a vertex a triangle: 50 bytes each)
    l.ground_width = ground_km * 1000, l.ground_depth = ground_km * 500;
    stream::ModelCost m;
    m.file = "a.kn5", m.bytes = model_mb << 20;
    l.models.push_back(m);
    return l;
}

} // namespace

TEST(pack_need_by_the_headset_thresholds) {
    // Laguna Seca's figures (the most of Kunos' pictures and meshes, 2.1 GB): fits.
    const gt3r::u64 laguna_texels = (1795ull << 20) * 3 / 16; // RGBA with its mips: 16/3 bytes a texel
    stream::PackNeed n = stream::pack_need({layout(laguna_texels, 5'400'000, 1.3f)});
    CHECK(!n.wants && n.packable && !n.over_bytes && !n.over_triangles && !n.over_ground);
    // Nordschleife's 8.5 M triangles and 6.7 km of ground: fits.
    CHECK(!stream::pack_need({layout(laguna_texels / 2, 8'500'000, 6.7f)}).wants);
    // Past each threshold alone.
    n = stream::pack_need({layout(laguna_texels / 2, 10'000'001, 1)});
    CHECK(n.wants && n.over_triangles && !n.over_bytes && !n.over_ground);
    CHECK(!stream::pack_need({layout(laguna_texels / 2, 10'000'000, 1)}).wants); // (at it: not past)
    n = stream::pack_need({layout(laguna_texels / 2, 1'000'000, 10.5f)});
    CHECK(n.wants && n.over_ground && !n.over_triangles);
    n = stream::pack_need({layout((2600ull << 20) * 3 / 16, 1'000'000, 1)});
    CHECK(n.wants && n.over_bytes);
    // Kunos-sized, every mesh drawn from anywhere (no draw distances): wants it; Nordschleife's 1.4 M does not.
    stream::LayoutCost undistanced = layout(laguna_texels / 2, 3'050'000, 2.2f);
    undistanced.far_triangles = 3'050'000;
    n = stream::pack_need({undistanced});
    CHECK(n.wants && n.over_far && !n.over_triangles && !n.over_bytes && !n.over_ground && n.far_triangles == 3'050'000);
    undistanced.far_triangles = 1'410'000;
    CHECK(!stream::pack_need({undistanced}).wants);
    // A model it cannot read (an encrypted one): it cannot be packed, so it is not asked for.
    stream::LayoutCost locked = layout(laguna_texels, 15'000'000, 25);
    locked.readable = false;
    n = stream::pack_need({locked});
    CHECK(!n.wants && !n.packable && n.over_triangles);
    // Layouts: the most of each; the models each once; what packing takes.
    stream::LayoutCost a = layout(1'000'000, 2'000'000, 12, 500), b = layout(2'000'000, 11'000'000, 2, 500);
    stream::ModelCost other;
    other.file = "b.kn5", other.bytes = 200ull << 20;
    b.models.push_back(other);
    n = stream::pack_need({a, b});
    CHECK(n.wants && n.over_triangles && n.over_ground && n.triangles == 11'000'000 && n.ground == 12'000);
    CHECK(n.models == 2 && n.model_bytes == (700ull << 20));
    CHECK(n.pack_bytes == b.astc_bytes() + b.mesh_bytes() * 33 / 10); // (the larger layout's: its meshes with their levels and blocks)
    CHECK(n.work_bytes >= n.model_bytes + n.pack_bytes);
    CHECK(!stream::pack_need(std::vector<stream::LayoutCost>{}).wants);
}

TEST(pack_need_reads_a_tracks_headers) {
    const fs::path root = small_track(gt3r::test::temp_dir("pack-need"));
    const stream::PackNeed n = stream::pack_need(root.string());
    CHECK(!n.wants && n.packable);
    CHECK(n.models == 2); // (the layout's: road and pits, not the spare)
    CHECK(n.model_bytes == fs::file_size(root / "road.kn5") + fs::file_size(root / "pits.kn5"));
}

TEST(packing_removes_only_the_models_once_the_pack_is_checked) {
    const fs::path dir = gt3r::test::temp_dir("pack-remove"), root = small_track(dir);
    const std::string work = (dir / "work").string();
    const auto before = files_in(root);
    const gt3r::u64 models = fs::file_size(root / "road.kn5") + fs::file_size(root / "pits.kn5");
    std::vector<stream::PackStep> steps;
    const stream::PackResult r = stream::pack_track(plan_for(root, work, true), [&](stream::PackStep s, gt3r::u64, gt3r::u64) {
        if (steps.empty() || steps.back() != s) steps.push_back(s);
    });
    CHECK((steps == std::vector{stream::PackStep::Models, stream::PackStep::Pictures, stream::PackStep::Removing}));
    // The pack where a drive finds it, standing for the two models; they are gone, and nothing else.
    const std::string pack = stream::track_folder_pack(root.string());
    CHECK(stream::find_track_pack(root.string()) == pack);
    CHECK(!there(root / "road.kn5") && !there(root / "pits.kn5"));
    CHECK((r.removed == std::vector<std::string>{"road.kn5", "pits.kn5"}) && r.removed_bytes == models);
    CHECK(r.pack_bytes == fs::file_size(pack));
    std::vector<std::string> left = before;
    std::erase(left, "road.kn5"), std::erase(left, "pits.kn5"), left.push_back("open-ac.pack");
    std::sort(left.begin(), left.end());
    CHECK(files_in(root) == left); // (models.ini, data/, ai/, ui/ and spare.kn5 as they were)
    CHECK(files_in(work).empty());
    const auto opened = stream::TrackPack::open(pack);
    CHECK(opened && opened->sources().size() == 2 && opened->fresh(root.string()));
    // Packed already: it is not packed again from what is left (that pack would lose the road), and the pack stays.
    bool refused = false;
    try {
        stream::pack_track(plan_for(root, work, true));
    } catch (const std::exception&) {
        refused = true;
    }
    CHECK(refused && fs::file_size(pack) == r.pack_bytes);
    // Asked again with the models gone: nothing to remove, nothing removed.
    const stream::Removed again = stream::remove_packed_models(root.string(), pack);
    CHECK(again.ok && again.files.empty());
}

TEST(packing_keeps_the_models_unless_the_pack_is_sound) {
    const fs::path dir = gt3r::test::temp_dir("pack-keep"), root = small_track(dir);
    const std::string work = (dir / "work").string();
    const std::string pack = stream::track_folder_pack(root.string());
    const auto models_there = [&] { return there(root / "road.kn5") && there(root / "pits.kn5"); };
    // No pack: nothing removed.
    stream::Removed r = stream::remove_packed_models(root.string(), pack);
    CHECK(!r.ok && r.files.empty() && models_there());
    // Not a pack.
    write(fs::path(pack), Bytes(256, 7));
    r = stream::remove_packed_models(root.string(), pack);
    CHECK(!r.ok && !r.why.empty() && models_there());
    fs::remove(pack);
    // A pack built elsewhere, not where a drive finds it: kept, so the models are too.
    stream::PackPlan cache = plan_for(root, work, false);
    stream::pack_track(cache);
    CHECK(there(cache.out) && models_there());
    r = stream::remove_packed_models(root.string(), cache.out);
    CHECK(!r.ok && models_there());
    // In the track's folder, but its road changed since it was built: not the models' pack.
    fs::copy_file(cache.out, pack);
    write(root / "road.kn5", road_model(65, 0x1234));
    r = stream::remove_packed_models(root.string(), pack);
    CHECK(!r.ok && models_there());
    fs::remove(pack), fs::remove(cache.out);
    // Stopped: the models as they were, nothing of the pack left.
    const auto before = files_in(root);
    std::atomic<bool> stop{true};
    bool stopped = false;
    try {
        stream::pack_track(plan_for(root, work, true), {}, &stop);
    } catch (const stream::PackStopped&) {
        stopped = true;
    }
    CHECK(stopped && files_in(root) == before && files_in(work).empty());
    // Stopped half way (in the pictures' step).
    stop = false;
    stopped = false;
    try {
        stream::pack_track(plan_for(root, work, true), [&](stream::PackStep s, gt3r::u64, gt3r::u64) {
            if (s == stream::PackStep::Pictures) stop = true;
        }, &stop);
    } catch (const stream::PackStopped&) {
        stopped = true;
    }
    CHECK(stopped && files_in(root) == before && files_in(work).empty());
    // Failed: a model it cannot read.
    write(root / "pits.kn5", std::string("not a model"));
    const auto broken = files_in(root);
    bool failed = false;
    try {
        stream::pack_track(plan_for(root, work, true));
    } catch (const std::exception&) {
        failed = true;
    }
    CHECK(failed && files_in(root) == broken && there(root / "road.kn5") && files_in(work).empty());
}

TEST(job_queue_runs_one_heavy_job_at_a_time) {
    using openac::launcher::Job;
    std::mutex m;
    std::condition_variable cv;
    int going = 0, most = 0;
    std::vector<std::string> ran;
    std::set<std::string> released;
    std::string fail = "mod/spa.7z"; // fails the first time
    openac::launcher::JobQueue q([&](Job& job, const openac::launcher::JobQueue::Progress& progress, const std::atomic<bool>& stop) {
        {
            std::lock_guard l(m);
            ++going, most = std::max(most, going), ran.push_back(job.key());
        }
        progress(int(stream::PackStep::Pictures), 61, 161);
        std::unique_lock l(m);
        while (!released.count(job.key()) && !stop.load()) cv.wait_for(l, std::chrono::milliseconds(2)); // (stop is not told)
        --going;
        if (stop) throw stream::PackStopped();
        if (job.key() == fail) {
            fail.clear();
            job.installed.added = {"tracks/half"};
            throw std::runtime_error("no room");
        }
        if (job.kind == Job::Kind::Pack) job.packed.removed_bytes = 300;
        else job.installed.added = {"tracks/spa"};
    });
    const auto release = [&](const std::string& key) {
        std::lock_guard l(m);
        released.insert(key);
        cv.notify_all();
    };
    const auto state = [&](const std::string& key) {
        for (const Job& j : q.jobs())
            if (j.key() == key) return int(j.state);
        return -1;
    };
    const auto wait_for = [&](const std::string& key, Job::State s) {
        for (int i = 0; i < 2000 && state(key) != int(s); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return state(key) == int(s);
    };
    const auto pack = [](const std::string& id) { return Job{Job::Kind::Pack, id, "/t/" + id}; };
    Job mod{Job::Kind::Install, "spa.7z", "/content", "spa.7z"};
    CHECK(q.add(pack("coast")) && q.add(pack("canyons")) && q.add(mod) && q.add(pack("monza")));
    CHECK(!q.add(pack("canyons"))); // (waiting already)
    CHECK(wait_for("pack/coast", Job::State::Going));
    CHECK(state("pack/canyons") == int(Job::State::Waiting));
    // Its step and share as it goes.
    for (int i = 0; i < 1000 && q.jobs()[0].done != 61; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(q.jobs()[0].step == int(stream::PackStep::Pictures) && q.jobs()[0].of == 161 && q.jobs()[0].share > 0.3f && q.jobs()[0].share < 0.92f);
    // A waiting one given up never runs; the one going, stopped, is taken off.
    q.cancel("pack/monza");
    CHECK(state("pack/monza") == -1);
    q.cancel("pack/coast");
    CHECK(wait_for("pack/canyons", Job::State::Going));
    CHECK(state("pack/coast") == -1);
    release("pack/canyons");
    CHECK(wait_for("pack/canyons", Job::State::Done));
    // An install in the same queue, after the pack; failed, it keeps what it got as far as it went; tried again, at the end.
    CHECK(wait_for("mod/spa.7z", Job::State::Going));
    CHECK(q.jobs()[1].share > 0.37f && q.jobs()[1].share < 0.39f); // (an install's share: its bytes)
    release("mod/spa.7z");
    CHECK(wait_for("mod/spa.7z", Job::State::Failed));
    for (const Job& j : q.jobs())
        if (j.kind == Job::Kind::Install) CHECK(j.why == "no room" && j.installed.added.size() == 1);
    // What ended stays until dismissed.
    CHECK(state("pack/canyons") == int(Job::State::Done));
    q.dismiss("pack/canyons");
    CHECK(state("pack/canyons") == -1);
    q.retry("mod/spa.7z");
    CHECK(wait_for("mod/spa.7z", Job::State::Done));
    q.wait_idle();
    CHECK(q.idle() && most == 1);
    CHECK((ran == std::vector<std::string>{"pack/coast", "pack/canyons", "mod/spa.7z", "mod/spa.7z"}));
    for (const Job& j : q.jobs()) CHECK(j.share == 1 && (j.kind == Job::Kind::Pack ? j.packed.removed_bytes == 300 : j.installed.added[0] == "tracks/spa"));
    q.clear_finished();
    CHECK(q.jobs().empty());
    // Queued again after it was done and cleared; destroyed while it goes: stopped.
    CHECK(q.add(pack("coast")));
    CHECK(wait_for("pack/coast", Job::State::Going) && !q.idle());
    q.dismiss("pack/coast"); // (only what ended)
    CHECK(state("pack/coast") == int(Job::State::Going));
    // A car's LODs and the shaders in the same queue, not holding Drive; one put before the others that wait.
    Job lods{Job::Kind::Lods, "/cars/crv", "/cars/crv", "CR-V"}, shaders;
    shaders.kind = Job::Kind::Shaders;
    CHECK(q.add(pack("monza")) && q.add(shaders) && q.add(lods));
    q.first("lods//cars/crv");
    std::vector<std::string> keys;
    int hold = 0;
    for (const Job& j : q.jobs()) keys.push_back(j.key()), hold += j.holds_drive();
    CHECK((keys == std::vector<std::string>{"pack/coast", "lods//cars/crv", "pack/monza", "shaders/"}) && hold == 2);
    q.first("pack/coast"); // (going: left where it is)
    CHECK(q.jobs()[0].key() == "pack/coast");
}
