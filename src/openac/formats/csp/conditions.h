#pragma once
// Custom Shaders Patch's track conditions (`[CONDITION_...]`): a number from an input (the sun's angle, the time of
// day, one), through a table, eased over time, and maybe flashing; material adjustments and lights follow them
// (docs/formats/csp.md "Conditions").

#include "openac/formats/csp/csp_ini.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openac::csp {

struct Condition {
    std::string name; // as written; matched without case
    enum class Input { One, Zero, Sun, Time, TimeSmooth, Unknown } input = Input::One;
    std::vector<std::pair<float, float>> lut; // input -> value (empty: the input itself)
    float lag = 0;                            // the share of the last value kept each 60th of a second
    // Flashing (FLASHING_FREQUENCY not 0): times a wave of this many cycles a second, from min to 1.
    float flash_hz = 0, flash_min = 0, flash_power = 1;
    bool flash_linear = false, flash_skip_off = false, flash_skip_downhill = false;
    std::vector<std::pair<float, float>> flash_lut;
};

// The file's conditions after CSP's shared ones (conditions.ini, which tracks include: NIGHT_SMOOTH, NIGHT_SHARP,
// ALWAYS_ON, HAZARDS, ...), a later one of a name in place of an earlier; a note for each part not read. `folder`: the
// config's folder, for a table given as a file.
std::vector<Condition> read_conditions(const Ini& ini, const std::string& folder, std::vector<std::string>& notes);

// What the conditions read this moment.
struct ConditionInputs {
    float sun = 0;      // the sun's angle from straight up, degrees (90 at the horizon)
    float seconds = 0;  // the time of day, seconds since midnight
    double clock = 0;   // the drive's own seconds, for flashing
};

// The conditions' values as they go (each eased by its LAG from the last).
class Conditions {
public:
    explicit Conditions(std::vector<Condition> list) : list_(std::move(list)), values_(list_.size(), -1.0f) {}
    void update(const ConditionInputs& in, float seconds);
    // A condition's place by name (-1: none).
    int find(std::string_view name) const;
    float value(int i) const { return i >= 0 && size_t(i) < values_.size() ? std::max(values_[size_t(i)], 0.0f) : 0.0f; }
    const std::vector<Condition>& list() const { return list_; }

private:
    std::vector<Condition> list_;
    std::vector<float> values_; // -1: not yet
};

// A condition's value this moment before its LAG.
float condition_target(const Condition& c, const ConditionInputs& in);

} // namespace openac::csp
