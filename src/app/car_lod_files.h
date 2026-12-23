#pragma once
// The LODs open-ac makes for cars that come without what a headset needs (docs/RACE.md "Made levels", docs/LAUNCHER.md
// "Building LODs"), kept in the car's folder beside its model: the player's own model brought to a budget where it is
// over it, and the lower levels of a car with a single model, for the other cars. The launcher makes them in a job; a
// drive makes the lower levels it lacks itself, and goes with the whole model where the lighter one is not there.

#include "app/other_cars.h"
#include "openac/formats/ac/kn5.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>

namespace openac::app {

// The most triangles the player's own model has: the heaviest of Assetto Corsa's cars has 337K, so all of them stay as
// they are. A heavier one is simplified as seen from the driver's eyes until it fits, moving nothing by more than
// kMostMoved radians (a pixel and a half at a headset's 25 a degree): one that would need more stays over it.
constexpr size_t kMostTriangles = 350'000;
constexpr float kMostMoved = 0.001f;

// What `car` (its folder) lacks. Reads its models' headers alone.
struct LodsWanted {
    bool main = false, levels = false;
    bool any() const { return main || levels; }
};
LodsWanted lods_wanted(const std::string& car, const OtherCarsOptions& options);

struct LodsBuilt {
    size_t before = 0, after = 0; // the player's model's triangles (0: it needed nothing)
    int levels = 0;               // the lower levels made
};
// Makes what it lacks. `progress`: 0..1. Throws when it cannot be read or written, stream::PackStopped once `stop` is set.
LodsBuilt build_lods(const std::string& car, const OtherCarsOptions& options, const std::function<void(float)>& progress, const std::atomic<bool>& stop);

// The lighter model made from the car's model `file`, its pictures' names alone; none when there is none made from it as it
// is now.
std::optional<ac::Kn5> light_model(const std::string& file);

// `main` (read from `file`) simplified to be seen from `distance` metres at `angle` (ac::simplify_for_distance), read
// where it is kept or made and kept. `kept`: counts those read.
ac::Kn5 made_level(const std::string& file, const ac::Kn5& main, float distance, float angle, int& kept);
// Where the lower levels made for a single model start, metres (as Kunos' usually do).
constexpr float kMadeFrom[] = {15, 45, 200};

} // namespace openac::app
