// Sending to the headset (openac/transfer), on a headset kept in memory and small folders made here.

#include "test_framework.h"

#include "openac/base/game_folder.h"
#include "openac/transfer/base_folder.h"
#include "openac/transfer/headset_files.h"
#include "openac/transfer/memory_device.h"

#include <filesystem>
#include <fstream>

using namespace openac;
using namespace openac::transfer;

namespace {

void put(const std::filesystem::path& file, size_t size) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << std::string(size, 'x');
}

// A car of four files (3.5 MB), the last one in a folder of its own.
std::string car_folder(const std::string& name, size_t extra = 0) {
    const std::filesystem::path c = gt3r::test::temp_dir(name) / "zeta";
    put(c / "zeta.kn5", 2'000'000 + extra);
    put(c / "data.acd", 500'000);
    put(c / "ui/ui_car.json", 100);
    put(c / "skins/00_white/livery.dds", 1'000'000);
    return c.generic_string();
}

const auto any = [](std::uint64_t, std::uint64_t) { return true; };

} // namespace

TEST(transfer_library_in_session) {
    CHECK(library_in_session(R"({"folder": "content://com.android.externalstorage.documents/tree/primary%3ADocuments%2Fopen-ac"})") ==
          "/Documents/open-ac");
    CHECK(library_in_session(R"({"folder": "content://com.android.externalstorage.documents/tree/primary%3AMy%20cars/document/primary%3AMy%20cars"})") ==
          "/My cars");
    CHECK(library_in_session(R"({"folder": "content://com.android.externalstorage.documents/tree/1A2B-3C4D%3Aopen-ac"})").empty()); // a card
    CHECK(library_in_session(R"({"car": "zeta"})").empty());
    CHECK(library_in_session("not json").empty());
}

TEST(transfer_send_car) {
    MemoryDevice d;
    d.put_folder("/Documents");
    const Item car = folder_item(Kind::Car, "zeta", car_folder("transfer-send"));
    CHECK(car.files.size() == 4 && car.bytes() == 3'500'100);
    std::uint64_t last = 0, total = 0;
    CHECK(send_item(d, car, kLibrary, [&](std::uint64_t done, std::uint64_t all) {
              last = done, total = all;
              return true;
          }) == Sent::Done);
    CHECK(last == car.bytes() && total == car.bytes());
    CHECK(d.size_of("/Documents/open-ac/cars/zeta/skins/00_white/livery.dds") == 1'000'000);
    CHECK(!d.has("/Documents/open-ac/cars/.zeta.part") && d.has("/Documents/open-ac/tracks") == false);
    const Contents c = read_contents(d);
    CHECK(c.cars == std::vector<std::string>{"zeta"} && c.tracks.empty() && c.unfinished.empty());
    CHECK(!c.app && !c.base_files && c.library == kLibrary);
}

// The cable out partway through a file: the car does not show, and the rest goes when it is back.
TEST(transfer_cable_out) {
    MemoryDevice d;
    const Item car = folder_item(Kind::Car, "zeta", car_folder("transfer-cable"));
    d.cut_after(2'600'000); // (by name data.acd, skins/..., ui/... go whole, zeta.kn5 in part)
    CHECK(send_item(d, car, kLibrary, any) == Sent::Gone);
    CHECK(!d.connected() && !d.has("/Documents/open-ac/cars/zeta"));
    d.reconnect();
    Contents c = read_contents(d);
    CHECK(c.cars.empty() && c.unfinished == std::vector<std::string>{"cars/zeta"});
    const std::uint64_t before = d.bytes_sent();
    const int files = d.files_sent();
    CHECK(send_item(d, car, kLibrary, any) == Sent::Done);
    CHECK(d.files_sent() - files == 1); // only the one cut short
    CHECK(d.bytes_sent() - before == 2'000'000);
    c = read_contents(d);
    CHECK(c.cars == std::vector<std::string>{"zeta"} && c.unfinished.empty());
    CHECK(d.size_of("/Documents/open-ac/cars/zeta/zeta.kn5") == 2'000'000);
}

// A car the headset has already is replaced whole: nothing of the old one stays.
TEST(transfer_replace) {
    MemoryDevice d;
    d.put_file("/Documents/open-ac/cars/zeta/zeta.kn5", 7);
    d.put_file("/Documents/open-ac/cars/zeta/old.ini", 7);
    d.put_folder("/Documents/open-ac/cars/.zeta.old"); // (left by a replacing cut short)
    const Item car = folder_item(Kind::Car, "zeta", car_folder("transfer-replace", 5));
    CHECK(send_item(d, car, kLibrary, any) == Sent::Done);
    CHECK(d.size_of("/Documents/open-ac/cars/zeta/zeta.kn5") == 2'000'005 && !d.has("/Documents/open-ac/cars/zeta/old.ini"));
    CHECK(!d.has("/Documents/open-ac/cars/.zeta.old") && !d.has("/Documents/open-ac/cars/.zeta.part"));
}

TEST(transfer_stopped_and_no_room) {
    const Item car = folder_item(Kind::Car, "zeta", car_folder("transfer-stop"));
    MemoryDevice d;
    CHECK(send_item(d, car, kLibrary, [](std::uint64_t done, std::uint64_t) { return done < 1'200'000; }) == Sent::Stopped);
    CHECK(d.connected() && read_contents(d).cars.empty());
    MemoryDevice full(10'000'000, 8'000'000); // 2 MB free
    CHECK(send_item(full, car, kLibrary, any) == Sent::NoRoom && full.bytes_sent() == 0);
}

TEST(transfer_base_files) {
    const std::filesystem::path g = gt3r::test::temp_dir("transfer-base") / "assettocorsa";
    put(g / "system/data/surfaces.ini", 300);
    put(g / "cfg/audio.ini", 200);
    put(g / "content/sfx/common.bank", 4'000'000);
    put(g / "content/sfx/GUIDs.txt", 900);
    put(g / "content/fonts/system/a.txt", 50);
    put(g / "content/weather/3_clear/weather.ini", 70);
    put(g / "content/texture/clouds/cloud1C.dds", 9000);
    put(g / "content/texture/clouds/1024/cloud1b.dds", 9000); // (not read by a drive: stays)
    const std::string game = g.generic_string();
    const Item base = base_files_item(game);
    CHECK(base.files.size() == 7 && base.bytes() == 4'010'520);
    CHECK(base_files_item(game + "/nowhere").files.empty());

    MemoryDevice d;
    d.put_folder("/Android/data");
    CHECK(send_item(d, base, kLibrary, any) == Sent::NoApp); // open-ac never opened there
    d.put_folder("/Android/data/org.openac.app");
    CHECK(!read_contents(d).base_files && read_contents(d).app);
    CHECK(send_item(d, base, kLibrary, any) == Sent::Done);
    const std::string there = std::string(kAppFiles) + "/" + kBaseFolder;
    CHECK(d.size_of(there + "/content/sfx/common.bank") == 4'000'000 && d.has(there + "/content/weather/3_clear/weather.ini"));
    CHECK(!d.has(there + "/content/texture/clouds/1024"));
    CHECK(read_contents(d).base_files);
}

// The base files put in the open-ac folder's base/ by hand: found when whole, copied whole, what was there replaced.
TEST(transfer_base_folder) {
    const std::filesystem::path root = gt3r::test::temp_dir("transfer-by-hand"), lib = root / "open-ac", base = lib / "base";
    const std::string content = lib.generic_string(), game = (root / "app" / "assettocorsa").generic_string();
    std::filesystem::create_directories(lib / "cars"), std::filesystem::create_directories(root / "app");
    CHECK(base_folder_of("").empty() && base_folder_of(content).empty());
    put(base / "system/data/surfaces.ini", 300);
    put(base / "cfg/audio.ini", 200);
    put(base / "content/sfx/common.bank", 40'000);
    put(base / "content/sfx/GUIDs.txt", 900);
    put(base / "content/fonts/system/a.txt", 50);
    put(base / "content/weather/3_clear/weather.ini", 70);
    std::string error;
    CHECK(base_folder_of(content).empty()); // (the clouds missing)
    CHECK(!copy_base_files(base.generic_string(), game, error) && !error.empty() && !std::filesystem::exists(game));
    std::filesystem::create_directories(base / "content/texture/clouds"); // (there, with nothing in it)
    CHECK(!copy_base_files(base.generic_string(), game, error) && !std::filesystem::exists(game));
    put(base / "content/texture/clouds/cloud1C.dds", 9000);
    CHECK(base_folder_of(content) == base.generic_string());
    CHECK(base_folder_of(content + "/content") == base.generic_string()); // (cars and tracks in a content folder)
    put(std::filesystem::path(game) / "cfg/audio.ini", 5); // part of a set
    CHECK(copy_base_files(base.generic_string(), game, error));
    CHECK(openac::has_base_files(game));
    CHECK(std::filesystem::file_size(std::filesystem::path(game) / "cfg/audio.ini") == 200);
    CHECK(std::filesystem::file_size(std::filesystem::path(game) / "content/weather/3_clear/weather.ini") == 70);
    CHECK(openac::has_base_files(base.generic_string())); // (the player's own stay)
    int left = 0;
    for ([[maybe_unused]] const auto& e : std::filesystem::directory_iterator(root / "app")) ++left;
    CHECK(left == 1);
}

// The folder the headset's launcher was given, read from its session.
TEST(transfer_chosen_folder) {
    const std::filesystem::path s = gt3r::test::temp_dir("transfer-session") / "session.json";
    std::filesystem::create_directories(s.parent_path());
    std::ofstream(s, std::ios::binary)
        << R"({"folder": "content://com.android.externalstorage.documents/tree/primary%3AGames%2Fac"})";
    MemoryDevice d;
    d.put_folder(kAppFiles);
    CHECK(d.send(s.generic_string(), std::string(kAppFiles) + "/session.json", [](std::uint64_t) { return true; }));
    d.put_folder("/Games/ac/tracks/magione");
    const Contents c = read_contents(d);
    CHECK(c.library == "/Games/ac" && c.tracks == std::vector<std::string>{"magione"});
}

TEST(transfer_figures) {
    const Figures f = room_figures({110'000, 22'800}, 18'400, 29'700, 2'000);
    CHECK(f.cars == 18'400 && f.tracks == 29'700 && f.other == 39'100 && f.arriving == 2'000 && f.free == 20'800);
    CHECK(room_figures({100, 10}, 50, 80, 20).tracks == 40 && room_figures({100, 10}, 50, 80, 20).free == 0);
    CHECK(time_left(1.2) == "2s left" && time_left(0.1) == "1s left" && time_left(59) == "59s left");
    CHECK(time_left(61) == "2m left" && time_left(3720) == "1h 2m left");
}

// A track goes with its traffic (the PC's traffic/<id>, docs/MODS.md "Traffic"): into the headset's traffic/<id>, counted
// in the track's bytes; a track without any, as before.
TEST(transfer_track_with_traffic) {
    const std::filesystem::path content = gt3r::test::temp_dir("transfer-traffic") / "content";
    put(content / "tracks/hill/hill.kn5", 300'000);
    put(content / "tracks/hill/gp/data/surfaces.ini", 100);
    put(content / "traffic/hill/fast_lane.aip", 40'000);
    put(content / "traffic/hill/gp/traffic.json", 2'000);
    put(content / "tracks/flat/flat.kn5", 1'000);
    MemoryDevice d;
    d.put_folder("/Documents");
    const Item hill = folder_item(Kind::Track, "hill", (content / "tracks/hill").generic_string());
    CHECK(hill.files.size() == 2 && hill.traffic.size() == 2 && hill.bytes() == 342'100);
    std::uint64_t last = 0, total = 0;
    bool forward = true;
    CHECK(send_item(d, hill, kLibrary, [&](std::uint64_t done, std::uint64_t all) {
              forward = forward && done >= last && (total == 0 || all == total);
              last = done, total = all;
              return true;
          }) == Sent::Done);
    CHECK(forward && last == hill.bytes() && total == hill.bytes());
    CHECK(d.size_of("/Documents/open-ac/traffic/hill/gp/traffic.json") == 2'000 && d.size_of("/Documents/open-ac/tracks/hill/hill.kn5") == 300'000);
    CHECK(!d.has("/Documents/open-ac/traffic/.hill.part") && !d.has("/Documents/open-ac/tracks/hill/fast_lane.aip"));
    const Item flat = folder_item(Kind::Track, "flat", (content / "tracks/flat").generic_string());
    CHECK(flat.traffic.empty() && send_item(d, flat, kLibrary, any) == Sent::Done && !d.has("/Documents/open-ac/traffic/flat"));
    CHECK(read_contents(d).tracks == (std::vector<std::string>{"flat", "hill"}));
}
