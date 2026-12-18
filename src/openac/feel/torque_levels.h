#pragma once
// The car's steering torque level at each speed (docs/FEEL.md "The car's own level"): the steering push is full at it
// (feel::steering_push), so the push is a share of what the car makes at that speed, in every car and on every track.
//
// Measured before the drive on flat ground: from each of kTorqueLevelSpeeds the car is held at the speed and the wheel
// turned in until the front tires pass their grip; its level is the most torque it made within their grip
// (CarTorqueLevel), kept at the speed it made it at (a car past its top speed slows: its level then at a speed it can
// reach). A car without downforce makes about the same at every speed; one with downforce more as it goes faster.
//
// Kept between drives, a file for each car (car_torque_levels), under a key that changes with the physics' sources
// (OPENAC_PHYSICS_HASH: cmake/physics_hash.cmake), with the car's data files, and with its setup: measured again when
// any of them changes.

#include "openac/sim/car_spec.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace openac::feel {

struct TorqueLevels {
    std::vector<float> kmh, level; // the speeds measured (km/h, rising, 5 apart at least) and the level at each (N m)
    bool empty() const { return kmh.empty(); }
    // At a speed (m/s): straight between the speeds measured, the first's below them, the last's past them; 0 when none.
    float at(double speed) const;
    bool operator==(const TorqueLevels&) const = default;
};

// The speeds tried (km/h).
inline constexpr float kTorqueLevelSpeeds[] = {40, 70, 100, 140, 180, 230, 280, 330};

TorqueLevels estimate_torque_levels(const sim::CarSpec& spec);

// The key: the physics' sources' hash, the car's data files (each name and its contents), and its setup: the values a
// setup sets over the data files, as text ("" while there are none: the game has no setups yet). Whatever changes the
// car's physics must be in one of them.
std::string torque_levels_key(const std::map<std::string, std::string>& files, const std::string& setup);

// As kept: the key's line, then a line for each speed.
std::string torque_levels_text(const std::string& key, const TorqueLevels& levels);
// Read back; none when the key is another or the text is not one.
std::optional<TorqueLevels> parse_torque_levels(const std::string& text, const std::string& key);

// The car's levels from `cache_file` when it was kept under the same key, else measured and kept there (its folder made).
// `cached`: whether they were read.
TorqueLevels car_torque_levels(const sim::CarSpec& spec, const std::map<std::string, std::string>& files,
                               const std::string& setup, const std::string& cache_file, bool* cached = nullptr);

} // namespace openac::feel
