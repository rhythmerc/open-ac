#pragma once
// The player's settings, as the pause screen shows them (ui/pause_view.h). On a PC they are kept in settings.json in
// the player's folder; the headset keeps its own with everything its debug panel has (src/app/args_file.h).

#include <string>

namespace openac::launcher {

struct PlayerSettings {
    enum class Mirrors { Off, Basic, Perspective }; // Perspective: each mirror its own reflection; in the headset, for each eye
    enum class Antialiasing { Off, Msaa2, Msaa4, Msaa8, Taa }; // Taa: with 2xMSAA under it

    // View.
    bool in_car = false; // the camera: in the car, or behind it (PC)
    bool hud = true;
    Mirrors mirrors = Mirrors::Basic;
    // Picture.
    Antialiasing antialiasing = Antialiasing::Msaa4;
    bool sharpen = true;            // the headset's (the rest too)
    bool dynamic_resolution = true;
    bool space_warp = true;
    // The wheel in the hands: its turn, lock to lock, and how strongly the hands feel each thing, percent.
    int wheel_degrees = 360;
    int steering_force = 35, wheel_lock = 100, tires = 50, road = 50, hits = 50;

    bool operator==(const PlayerSettings&) const = default;
};

// "off", "basic", "perspective"; "off", "2x", "4x", "8x", "taa": as the file and the screen's document name them.
const char* name_of(PlayerSettings::Mirrors m);
const char* name_of(PlayerSettings::Antialiasing a);
// False, `to` left as it is, when `name` is none of them.
bool from_name(const std::string& name, PlayerSettings::Mirrors& to);
bool from_name(const std::string& name, PlayerSettings::Antialiasing& to);

// A PC's: the camera, the HUD, the mirrors and the antialiasing. What the file does not say is as in `fallback`.
PlayerSettings read_settings(const std::string& file, const PlayerSettings& fallback = {});
bool write_settings(const std::string& file, const PlayerSettings& s);

} // namespace openac::launcher
