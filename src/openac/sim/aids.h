#pragma once
// The electronic aids as the player chooses them (a player's setting: launcher::PlayerSettings), as Assetto Corsa
// offers them: none; the car's own where it has one (electronics.ini's PRESENT), the default; or one for any car
// (docs/PHYSICS.md "Electronics").

#include <optional>
#include <string_view>

namespace openac::sim {

enum class Aid { Off, Factory, On };
std::optional<Aid> aid_named(std::string_view name); // "off", "factory", "on"
const char* aid_name(Aid aid);
struct Aids {
    Aid abs = Aid::Factory, traction_control = Aid::Factory;
    int tc_level = 0; // 0: original car threshold; 1–7: increasing intervention
    int stability = 0; // percent, independent of TC and ABS
    bool operator==(const Aids&) const = default;
};

} // namespace openac::sim
