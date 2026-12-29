#pragma once
// The player's settings, as the pause screen shows them (ui/pause_view.h). On a PC they are kept in settings.json in
// the player's folder; the headset keeps its own with everything its debug panel has (src/app/args_file.h).

#include "openac/sim/aids.h"

#include <string>
#include <map>

namespace openac::launcher {

struct PlayerSettings {
    enum class Mirrors { Off, Basic, Perspective }; // Perspective: each mirror its own reflection; in the headset, for each eye
    enum class Msaa { Off, X2, X4, X8 };              // samples a pixel (X8 the PC's alone)
    enum class Reflections { Sky, Low, Medium, High }; // the reflection map: none (the sky alone), 128, 256, 512 texels a side

    // View.
    bool in_car = false; // the camera: in the car, or behind it (PC)
    bool hud = true;
    Mirrors mirrors = Mirrors::Basic;
    bool tutorial = false; // the headset's Always show controls tutorial: the hints beside the wheel every drive
    // Picture. A new player's: TAA alone (it smooths the car too: what MSAA would), reflections of the sky. The headset's
    // antialiasing is not the player's: TAA alone, upscaled (src/app/args_file.cpp saved_args); its MSAA and TAA here are as it has them.
    Msaa msaa = Msaa::Off;
    bool taa = true;
    bool sharpen = true;            // the headset's TAA sharpening (RCAS: HeadsetOptions::taa_sharpen); the rest too
    Reflections reflections = Reflections::Sky;
    bool grass = true; // a track's grass and bushes (render::MeshSurface::grass)
    // Lighting: Enhanced (the default) or Vanilla, the picture lit as Assetto Corsa lights it (light::Look::set_lighting:
    // the weather's clouds and rain are the weather's). A PC's under Picture, the headset's under View.
    bool enhanced_lighting = true;
    // Tonemapping, under Enhanced alone (light::Look::filmic): Filmic (ACES's curve), or Neutral (as lit, its white held).
    bool filmic = true;
    bool dynamic_resolution = true;
    int min_resolution = 50; // the least dynamic resolution goes to, percent of the resolution chosen (the headset's)
    bool space_warp = true;
    // The wheel in the hands: its turn, lock to lock.
    int wheel_degrees = 360;
    // How strongly the hands feel each thing, percent (the headset's: feel/haptics.h): Motion's while the grips hold
    // the wheel, Stick's while the stick steers (no wheel's lock or steering force: a stick has no wheel to push).
    struct Haptics {
        int steering_force = 35, wheel_lock = 100, tires = 50, road = 50, hits = 50, shifts = 50, abs = 50;
        bool operator==(const Haptics&) const = default;
    };
    Haptics motion_haptics, stick_haptics{0, 0, 35, 50, 50, 50, 50};
    // Assists: the player's for every car (docs/DRIVING.md). The gearbox shifted by the player (else automatic), and ABS
    // and traction control (the car's own by default).
    bool manual = false;
    sim::Aids aids;
    // Stick Steering Assist: the stick's assist's strength, percent (sim::PadSteeringOptions::from_strength; 50 its
    // defaults, Advanced Gamepad Assist's).
    int stick_assist = 50;

    // TAA takes in the car too (its cabin and outline) when nothing else smooths its edges: without MSAA.
    bool taa_car() const { return taa && msaa == Msaa::Off; }
    static int samples(Msaa m) { return m == Msaa::X8 ? 8 : m == Msaa::X4 ? 4 : m == Msaa::X2 ? 2 : 1; }
    static Msaa msaa_of(int samples) { return samples >= 8 ? Msaa::X8 : samples >= 4 ? Msaa::X4 : samples >= 2 ? Msaa::X2 : Msaa::Off; }
    static int texels(Reflections r) { return r == Reflections::High ? 512 : r == Reflections::Medium ? 256 : r == Reflections::Low ? 128 : 0; }
    static Reflections reflections_of(int texels) {
        return texels <= 0 ? Reflections::Sky : texels <= 128 ? Reflections::Low : texels <= 256 ? Reflections::Medium : Reflections::High;
    }

    bool operator==(const PlayerSettings&) const = default;
};

// Custom: all driving assists and transmission are independent per car folder identifier.
struct CarAssists {
    sim::Aid tc = sim::Aid::Factory;
    int tc_level = 0, stability = 0;
    sim::Aid abs = sim::Aid::Factory;
    bool manual = false;
    int stick_assist = 50;
    bool operator==(const CarAssists&) const = default;
};
inline CarAssists assists_of(const PlayerSettings& p) { return {p.aids.traction_control, p.aids.tc_level, p.aids.stability, p.aids.abs, p.manual, p.stick_assist}; }
inline void apply_assists(PlayerSettings& p, const CarAssists& a) {
    p.aids.traction_control = a.tc; p.aids.tc_level = a.tc_level; p.aids.stability = a.stability; p.aids.abs = a.abs; p.manual = a.manual; p.stick_assist = a.stick_assist;
}
struct SavedPreferences {
    bool downloaded_only = false;
    std::map<std::string, CarAssists> cars;
    std::map<std::string, std::string> pad_by_car;
};
SavedPreferences read_preferences(const std::string& file);
bool write_preferences(const std::string& file, const SavedPreferences& p);
CarAssists car_assists(const SavedPreferences& p, const std::string& car);
std::string preferences_file();
void remember_car_assists(const std::string& car, const CarAssists& aids);

// "off", "basic", "perspective"; "off", "2x", "4x", "8x"; "sky", "low", "medium", "high": as the file and the screen's
// document name them.
const char* name_of(PlayerSettings::Mirrors m);
const char* name_of(PlayerSettings::Msaa m);
const char* name_of(PlayerSettings::Reflections r);
// False, `to` left as it is, when `name` is none of them.
bool from_name(const std::string& name, PlayerSettings::Mirrors& to);
bool from_name(const std::string& name, PlayerSettings::Msaa& to);
bool from_name(const std::string& name, PlayerSettings::Reflections& to);

// A choice on the pause screen's or the launcher's settings (their documents' set(key, value)): "camera" car|behind,
// "hud", "tutorial", "taa", "grass", "sharpen", "dynamic", "warp" on|off, "mirrors", "msaa", "reflections" by name,
// "lighting" vanilla|enhanced, "tonemapping" filmic|neutral (nothing under Vanilla), "least" a percent, "transmission" auto|manual, "abs", "tc" off|factory|on, "stick" a percent. False when nothing changed.
bool set_setting(PlayerSettings& s, const std::string& key, const std::string& value);

// A PC's: the camera, the HUD, the mirrors, the antialiasing, the reflections, the grass, the lighting and the assists. What the file does not
// say is as in `fallback`. A file from before MSAA and TAA were apart ("antialiasing": "off", "2x", "4x", "8x", "taa")
// is read as it meant: "taa" was TAA over 2xMSAA.
PlayerSettings read_settings(const std::string& file, const PlayerSettings& fallback = {});
bool write_settings(const std::string& file, const PlayerSettings& s);

} // namespace openac::launcher
