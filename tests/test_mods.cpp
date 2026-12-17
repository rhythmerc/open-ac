// Mods' archives: read and installed (openac/mods). The tests write their own small archives (zip and 7z; RAR cannot be
// written, only read).
#include "test_framework.h"

#include "base/file.h"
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
