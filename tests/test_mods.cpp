// Mods' archives: read and installed (openac/mods). The tests write their own small archives (zip and 7z; RAR cannot be
// written, only read).
#include "test_framework.h"
#include "traffic_files.h"

#include "base/file.h"
#include "formats/png_writer.h"
#include "openac/mods/install.h"
#include "openac/mods/mod_archive.h"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace openac;

namespace {

using Files = std::vector<std::pair<std::string, std::string>>; // path, contents

// An archive of `files` at `path`: "zip" or "7zip".
void write_archive(const std::string& path, const char* format, const Files& files) {
    struct archive* a = archive_write_new();
    archive_write_set_format_by_name(a, format);
    archive_write_open_filename(a, path.c_str());
    for (const auto& [name, data] : files) {
        struct archive_entry* e = archive_entry_new();
        archive_entry_set_pathname(e, name.c_str());
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        archive_entry_set_size(e, la_int64_t(data.size()));
        archive_write_header(a, e);
        archive_write_data(a, data.data(), data.size());
        archive_entry_free(e);
    }
    archive_write_close(a);
    archive_write_free(a);
}

std::vector<mods::ArchiveFile> listed(const std::vector<std::string>& paths) {
    std::vector<mods::ArchiveFile> out;
    for (const std::string& p : paths) out.push_back({p, 10});
    return out;
}

const mods::Found* find(const mods::Contents& c, const std::string& id) {
    for (const mods::Found& f : c.found)
        if (f.id == id) return &f;
    return nullptr;
}

std::string read_text(const std::filesystem::path& p) {
    const auto b = gt3r::read_host_file(p.string());
    return b ? std::string(b->begin(), b->end()) : std::string("(none)");
}

} // namespace

TEST(mods_contents_however_packed) {
    // A release folder with a content/ tree: a car, a track with two layouts, a skin for a car not in it, CSP's
    // extension and a readme left; an archive within it.
    const mods::Contents c = mods::find_contents(listed({
        "My Pack v1.2/content/cars/my_car/data.acd",
        "My Pack v1.2/content/cars/my_car/my_car.kn5",
        "My Pack v1.2/content/cars/my_car/skins/red/livery.png",
        "My Pack v1.2/content/cars/my_car/ui/ui_car.json",
        "My Pack v1.2/content/cars/ks_mazda_miata/skins/my_blue/ui_skin.json",
        "My Pack v1.2/content/tracks/my_track/my_track.kn5",
        "My Pack v1.2/content/tracks/my_track/models_gp.ini",
        "My Pack v1.2/content/tracks/my_track/ui/gp/ui_track.json",
        "My Pack v1.2/content/tracks/my_track/gp/data/surfaces.ini",
        "My Pack v1.2/extension/config/tracks/my_track.ini",
        "My Pack v1.2/README.txt",
        "My Pack v1.2/more cars.7z",
    }));
    CHECK(c.found.size() == 3);
    const mods::Found* car = find(c, "my_car");
    CHECK(car && car->kind == mods::Found::Kind::Car && car->root == "My Pack v1.2/content/cars/my_car" && car->bytes == 40);
    const mods::Found* track = find(c, "my_track");
    CHECK(track && track->kind == mods::Found::Kind::Track);
    const mods::Found* skin = find(c, "my_blue");
    CHECK(skin && skin->kind == mods::Found::Kind::Skin && skin->car == "ks_mazda_miata");
    CHECK(c.archives == std::vector<std::string>{"My Pack v1.2/more cars.7z"});
    CHECK(c.left.size() == 2 && std::count(c.left.begin(), c.left.end(), "My Pack v1.2/extension") == 1 &&
          std::count(c.left.begin(), c.left.end(), "My Pack v1.2/README.txt") == 1);
    // The car's folder at the archive's top, its data unpacked (data/*.ini), its name in another case.
    const mods::Contents alone = mods::find_contents(listed({"bmw_e30/DATA/car.ini", "bmw_e30/bmw_e30.KN5", "bmw_e30/ui/ui_car.json"}));
    CHECK(alone.found.size() == 1 && alone.found[0].id == "bmw_e30" && alone.found[0].kind == mods::Found::Kind::Car);
    // A track with no layouts, under tracks/ alone; a model without data is neither.
    const mods::Contents t = mods::find_contents(listed({"tracks/hill/hill.kn5", "tracks/hill/ui/ui_track.json", "props/thing.kn5"}));
    CHECK(t.found.size() == 1 && t.found[0].id == "hill" && t.found[0].kind == mods::Found::Kind::Track);
    CHECK(t.left == std::vector<std::string>{"props"});
    // A track with its own data/ of .ini files beside its models is a track, not a car.
    const mods::Contents d = mods::find_contents(listed({"content/tracks/street/street.kn5", "content/tracks/street/models.ini",
                                                         "content/tracks/street/data/surfaces.ini", "content/tracks/street/data/cameras.ini",
                                                         "content/tracks/street/ui/ui_track.json"}));
    CHECK(d.found.size() == 1 && d.found[0].id == "street" && d.found[0].kind == mods::Found::Kind::Track);
    // A track sent with its pack alone (open-ac.pack, no models) is a track; a pack without a track's data is not.
    const mods::Contents p = mods::find_contents(listed({"Release/tracks/city/open-ac.pack", "Release/tracks/city/ui/ui_track.json",
                                                         "Release/tracks/city/data/surfaces.ini", "stray/open-ac.pack"}));
    CHECK(p.found.size() == 1 && p.found[0].id == "city" && p.found[0].kind == mods::Found::Kind::Track &&
          p.found[0].root == "Release/tracks/city");
    CHECK(p.left == std::vector<std::string>{"stray"});
}

TEST(mods_installed_from_zip_and_7z) {
    const std::filesystem::path dir = gt3r::test::temp_dir("mods_install");
    const std::filesystem::path content = dir / "open-ac";
    std::filesystem::create_directories(content / "cars" / "ks_mazda_miata");
    std::filesystem::create_directories(content / "tracks");
    // A 7z of a car, inside a zip with a track and a skin for a car the folder has, and one for a car it lacks.
    const std::string inner = (dir / "inner.7z").string();
    write_archive(inner, "7zip", {{"cars/fast_car/data.acd", "data"}, {"cars/fast_car/fast_car.kn5", "model"}});
    const auto inner_bytes = gt3r::read_host_file(inner);
    CHECK(inner_bytes.has_value());
    const std::string outer = (dir / "pack.zip").string();
    write_archive(outer, "zip",
                  {{"Pack/content/tracks/hill/hill.kn5", "track"},
                   {"Pack/content/tracks/hill/ui/ui_track.json", "{}"},
                   {"Pack/content/cars/ks_mazda_miata/skins/blue/livery.png", "png"},
                   {"Pack/content/cars/no_such/skins/green/livery.png", "png"},
                   {"Pack/readme.txt", "read me"},
                   {"Pack/cars.7z", std::string(inner_bytes->begin(), inner_bytes->end())}});
    // Listed as written.
    std::string error;
    const auto files = mods::list_archive(outer, error);
    CHECK(files && files->size() == 6 && (*files)[0].path == "Pack/content/tracks/hill/hill.kn5" && (*files)[0].size == 5);
    mods::Installed done;
    uint64_t last = 0;
    CHECK(mods::install_archive(outer, content.string(), (dir / "scratch").string(), done, error, [&](uint64_t w, uint64_t) { last = w; }));
    CHECK(error.empty());
    CHECK(read_text(content / "tracks/hill/hill.kn5") == "track" && read_text(content / "tracks/hill/ui/ui_track.json") == "{}");
    CHECK(read_text(content / "cars/ks_mazda_miata/skins/blue/livery.png") == "png");
    CHECK(read_text(content / "cars/fast_car/fast_car.kn5") == "model" && read_text(content / "cars/fast_car/data.acd") == "data");
    CHECK(!std::filesystem::exists(content / "cars/no_such") && !std::filesystem::exists(content / "readme.txt"));
    CHECK(std::count(done.added.begin(), done.added.end(), "tracks/hill") == 1 && std::count(done.added.begin(), done.added.end(), "cars/fast_car") == 1 &&
          std::count(done.added.begin(), done.added.end(), "cars/ks_mazda_miata/skins/blue") == 1);
    CHECK(done.skipped == std::vector<std::string>{"cars/no_such/skins/green: no such car"});
    CHECK(done.left == std::vector<std::string>{"Pack/readme.txt"});
    CHECK(last > 0 && !std::filesystem::exists(dir / "scratch" / "0-cars.7z"));
    // Again: updated, files replaced.
    mods::Installed again;
    CHECK(mods::install_archive(outer, content.string(), (dir / "scratch").string(), again, error));
    CHECK(again.added.empty() && std::count(again.updated.begin(), again.updated.end(), "tracks/hill") == 1);
    // Not an archive; not a content folder.
    const std::string junk = (dir / "junk.zip").string();
    gt3r::write_host_file(junk, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>("nope"), 4));
    mods::Installed none;
    CHECK(!mods::install_archive(junk, content.string(), (dir / "scratch").string(), none, error) && !error.empty());
    CHECK(!mods::install_archive(outer, (dir / "nowhere").string(), (dir / "scratch").string(), none, error));
}

// Traffic lanes in an archive (docs/MODS.md "Traffic"): found by their files' names outside any car or track, what the
// folders round them say kept.
TEST(mods_traffic_found) {
    const mods::Contents c = mods::find_contents(listed({
        "SRP traffic/daishi_pa/data/traffic.json",
        "SRP traffic/daishi_pa/data/surfaces.ini",
        "SRP traffic/overload_layout/data/surfaces.ini",
        "Tourist/fast_lane.aip",
        "Tourist/extra_cfg.yml",
        "Tourist/fast_lane_old.ai",
        "content/tracks/pch/cruise/data/traffic.json",
        "lanes/fast_lane1.ai",
        "lanes/FAST_LANE2.ai",
        "lanes/config.yml",
        "fast_lane3.ai",
        "Track/content/tracks/hill/hill.kn5",
        "Track/content/tracks/hill/data/surfaces.ini",
        "Track/content/tracks/hill/ai/fast_lane.aip",
    }));
    const auto traffic = [&](const std::string& root) -> const mods::Found* {
        for (const mods::Found& f : c.found)
            if (f.kind == mods::Found::Kind::Traffic && f.root == root) return &f;
        return nullptr;
    };
    const mods::Found* srp = traffic("SRP traffic/daishi_pa/data");
    CHECK(srp && srp->lanes == TrafficLanes::Kind::planner && srp->layout_hint == "daishi_pa" && srp->track_hint.empty());
    CHECK(srp->files == std::vector<std::string>{"SRP traffic/daishi_pa/data/traffic.json"});
    const mods::Found* tourist = traffic("Tourist");
    CHECK(tourist && tourist->lanes == TrafficLanes::Kind::package && tourist->layout_hint == "Tourist");
    CHECK(tourist->files == std::vector<std::string>{"Tourist/fast_lane.aip"}); // (lane files beside a package: the package)
    const mods::Found* pch = traffic("content/tracks/pch/cruise/data");
    CHECK(pch && pch->track_hint == "pch" && pch->layout_hint == "cruise");
    const mods::Found* loose = traffic("lanes");
    CHECK(loose && loose->lanes == TrafficLanes::Kind::files && loose->files.size() == 3);
    const mods::Found* top = traffic("");
    CHECK(top && top->files == std::vector<std::string>{"fast_lane3.ai"} && top->layout_hint.empty());
    CHECK(find(c, "hill") && find(c, "hill")->kind == mods::Found::Kind::Track && !traffic("Track/content/tracks/hill/ai"));
    // The rest named as left, one by one beside what is installed.
    for (const char* l : {"SRP traffic/daishi_pa/data/surfaces.ini", "SRP traffic/overload_layout", "Tourist/extra_cfg.yml", "Tourist/fast_lane_old.ai"})
        CHECK(std::count(c.left.begin(), c.left.end(), l) == 1);
}

// Traffic installed into the player's traffic folder, traffic/<track>[/<layout>]: the track the package names, else
// the one whose map takes in its roads; never into the track's own folders.
TEST(mods_traffic_installed) {
    const std::filesystem::path dir = gt3r::test::temp_dir("mods_traffic");
    const std::filesystem::path content = dir / "content";
    const auto put = [](const std::filesystem::path& file, const std::string& text) {
        std::filesystem::create_directories(file.parent_path());
        gt3r::write_host_file(file.string(), gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size()));
    };
    const auto map = [](float offset, float size, float scale = 1) {
        return "[PARAMETERS]\nWIDTH=" + std::to_string(size) + "\nHEIGHT=" + std::to_string(size) + "\nX_OFFSET=" + std::to_string(offset) +
               "\nZ_OFFSET=" + std::to_string(offset) + "\nMARGIN=0\nSCALE_FACTOR=" + std::to_string(scale) + "\n";
    };
    // A map's picture, 400 pixels square: the rows from z0 to z1 drawn (the road), the rest clear.
    const auto picture = [&](const std::filesystem::path& file, int z0, int z1) {
        std::vector<uint32_t> rgba(400 * 400, 0);
        for (int z = z0; z < z1; ++z)
            for (int x = 0; x < 400; ++x) rgba[size_t(z) * 400 + size_t(x)] = 0xFFFFFFFFu;
        const gt3r::Bytes png = gt3r::encode_png(400, 400, rgba);
        put(file, std::string(png.begin(), png.end()));
    };
    // my_track: a layout gp about the middle, a road along z = 0 to 10; far_track: a track of one layout, 5 km off;
    // big_track: a map 40 km across about the middle (SRP's is 18 by 27), no road drawn near it.
    put(content / "tracks/my_track/gp/data/map.ini", map(200, 400));
    picture(content / "tracks/my_track/gp/map.png", 190, 220);
    put(content / "tracks/big_track/data/map.ini", map(20000, 400, 100));
    picture(content / "tracks/big_track/map.png", 0, 10);
    put(content / "tracks/my_track/gp/data/surfaces.ini", "[SURFACE_0]\nKEY=ROAD\n");
    put(content / "tracks/far_track/data/map.ini", map(-5000, 400));
    picture(content / "tracks/far_track/map.png", 0, 400);
    put(content / "cars/.keep", "");
    const std::string near_grid = R"({"lanes":[{"id":1,"name":"L","points":[[-150,0,0],[0,0,10],[150,0,0]]}]})";
    const std::string far_grid = R"({"lanes":[{"id":1,"name":"L","points":[[90000,0,0],[90100,0,0]]}]})";
    const std::string scratch = (dir / "scratch").string();
    std::string error;

    // The planner's, with a surfaces.ini for CSP's scripts and a readme: by the map, into the only layout whose road it
    // is on (big_track's map takes it in too, but draws no road there).
    const std::string planner = (dir / "planner.zip").string();
    write_archive(planner, "zip", {{"Some Traffic/traffic.json", near_grid}, {"Some Traffic/surfaces.ini", "[_SCRIPTING_PHYSICS]\n"},
                                   {"Some Traffic/readme.txt", "paste me"}});
    mods::Installed a;
    CHECK(mods::install_archive(planner, content.string(), scratch, a, error));
    CHECK(a.added == std::vector<std::string>{"traffic/my_track/gp"} && a.skipped.empty());
    CHECK(read_text(content / "traffic/my_track/gp/traffic.json") == near_grid);
    CHECK(read_text(content / "tracks/my_track/gp/data/surfaces.ini") == "[SURFACE_0]\nKEY=ROAD\n" && !std::filesystem::exists(content / "tracks/my_track/gp/data/traffic.json"));
    CHECK(std::count(a.left.begin(), a.left.end(), "Some Traffic/surfaces.ini") == 1);
    CHECK(!std::filesystem::exists(dir / "scratch" / "0-traffic-0"));

    // A package in a folder: the track its config.yml names, every layout of it; one for a track not here yet.
    const auto aip = [](const std::string& track) {
        const gt3r::Bytes zip = traffic_files::zip_of({{"config.yml", gt3r::Bytes(track.begin(), track.end())}, {"fast_lane1.ai", traffic_files::lane_file(3)}}, false);
        return std::string(zip.begin(), zip.end());
    };
    const std::string server = (dir / "server.7z").string();
    write_archive(server, "7zip", {{"Far/fast_lane.aip", aip("Track: FAR_TRACK\n")}, {"Far/extra_cfg.yml", "EnableAi: true\n"},
                                    {"Later/fast_lane.aip", aip("Track: someday\n")}});
    mods::Installed b;
    CHECK(mods::install_archive(server, content.string(), scratch, b, error));
    CHECK(std::count(b.added.begin(), b.added.end(), "traffic/far_track") == 1);
    CHECK(std::count(b.added.begin(), b.added.end(), "traffic/someday (its track not installed yet)") == 1);
    CHECK(read_text(content / "traffic/far_track/fast_lane.aip") == aip("Track: FAR_TRACK\n"));

    // A package picked as it is (fast_lane.aip: a zip of lane files): copied whole. Lane files there before go.
    put(content / "traffic/my_track/fast_lane9.ai", "old");
    const std::string bare = (dir / "fast_lane.aip").string();
    put(bare, aip("Track: my_track\n"));
    mods::Installed c;
    CHECK(mods::install_archive(bare, content.string(), scratch, c, error));
    CHECK(c.updated == std::vector<std::string>{"traffic/my_track"} && read_text(content / "traffic/my_track/fast_lane.aip") == aip("Track: my_track\n"));
    CHECK(!std::filesystem::exists(content / "traffic/my_track/fast_lane9.ai") && std::filesystem::exists(content / "traffic/my_track/gp/traffic.json"));

    // A traffic.json picked as it is (no archive): as the one above.
    const std::filesystem::path json = dir / "picked" / "traffic.json";
    put(json, near_grid);
    mods::Installed j;
    CHECK(mods::install_archive(json.string(), content.string(), scratch, j, error) && j.updated == std::vector<std::string>{"traffic/my_track/gp"});

    // Roads on no map; lanes that don't read: not installed, and why.
    const std::string lost = (dir / "lost.zip").string();
    write_archive(lost, "zip", {{"Lost/traffic.json", far_grid}, {"Broken/traffic.json", "{\"lanes\": 3"}});
    mods::Installed d;
    CHECK(mods::install_archive(lost, content.string(), scratch, d, error) && d.added.empty() && d.skipped.size() == 2);
    CHECK(std::count_if(d.skipped.begin(), d.skipped.end(), [](const std::string& s) { return s.find("on no installed track's map") != std::string::npos; }) == 1);
    CHECK(std::count_if(d.skipped.begin(), d.skipped.end(), [](const std::string& s) { return s.find("doesn't read") != std::string::npos; }) == 1);
    // The player's word for the track over the lanes'.
    mods::Installed e;
    CHECK(mods::install_archive(lost, content.string(), scratch, e, error, {}, nullptr, "far_track"));
    CHECK(std::count(e.added.begin(), e.added.end(), "traffic/far_track") + std::count(e.updated.begin(), e.updated.end(), "traffic/far_track") == 1);
}
