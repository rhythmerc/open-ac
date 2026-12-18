// The car's steering torque levels (openac/feel/torque_levels.h): measured on flat ground, read between speeds, kept
// under a key that changes with the car's files, its setup and the physics.
#include "test_framework.h"

#include "small_car.h"

#include "openac/feel/torque_levels.h"
#include "openac/physics_hash.h"

#include <cmath>
#include <filesystem>
#include <fstream>

using namespace openac;

TEST(torque_levels_between_speeds) {
    feel::TorqueLevels l;
    CHECK(l.at(20) == 0);
    l.kmh = {40, 100}, l.level = {10, 16};
    CHECK(l.at(10 / 3.6) == 10);
    CHECK(std::fabs(l.at(70 / 3.6) - 13) < 1e-4f);
    CHECK(l.at(200 / 3.6) == 16);
}

TEST(torque_levels_kept_as_text) {
    feel::TorqueLevels l;
    l.kmh = {40, 70}, l.level = {12.25f, 11.5f};
    const std::string text = feel::torque_levels_text("k1", l);
    const auto back = feel::parse_torque_levels(text, "k1");
    CHECK(back && *back == l);
    CHECK(!feel::parse_torque_levels(text, "k2"));
    CHECK(!feel::parse_torque_levels("open-ac torque levels k1\n70 1\n40 2\n", "k1")); // speeds must rise
    CHECK(!feel::parse_torque_levels("open-ac torque levels k1\n40 x\n", "k1"));
}

// Another file, a file's contents changed, another setup: another key. The physics' own hash leads it.
TEST(torque_levels_key) {
    const auto files = small_car_files();
    const std::string key = feel::torque_levels_key(files, "");
    CHECK(key == feel::torque_levels_key(files, ""));
    CHECK(key.rfind(OPENAC_PHYSICS_HASH, 0) == 0);
    auto changed = files;
    changed.begin()->second += " ";
    CHECK(feel::torque_levels_key(changed, "") != key);
    auto more = files;
    more["extra.ini"] = "";
    CHECK(feel::torque_levels_key(more, "") != key);
    CHECK(feel::torque_levels_key(files, "[ARB]\nFRONT=1") != key);
}

// The small car (no downforce): a level at each speed it holds, about the same at each; measured once, then kept.
TEST(torque_levels_measured_then_kept) {
    const auto files = small_car_files();
    const sim::CarSpec spec = sim::read_car_spec(files, "small");
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "openac-test-torque-levels";
    std::filesystem::remove_all(dir);
    const std::string file = (dir / "cache" / "small.txt").string();
    bool cached = true;
    const feel::TorqueLevels l = feel::car_torque_levels(spec, files, "", file, &cached);
    CHECK(!cached && l.kmh.size() >= 2 && l.kmh.front() >= 38 && l.kmh.front() <= 45); // (the speed it was at)
    for (size_t i = 0; i < l.level.size(); ++i) std::printf("  %3.0f km/h: %.2f N m\n", double(l.kmh[i]), double(l.level[i]));
    for (const float v : l.level) CHECK(v > 1 && std::fabs(v - l.level.front()) < 0.25f * l.level.front());
    const feel::TorqueLevels again = feel::car_torque_levels(spec, files, "", file, &cached);
    CHECK(cached && again == l);
    feel::car_torque_levels(spec, files, "another setup", file, &cached);
    CHECK(!cached);
    std::filesystem::remove_all(dir);
}
