#pragma once
// Rain (docs/RAIN.md): the weather's state of it, which the light, the surfaces, the falling drops, the sound and the
// tyres' grip all read. Three numbers, as Custom Shaders Patch's Lua SDK (MIT) names its own:
//
// - intensity: how hard it rains: 0 none, 0.1 drizzle, 0.3 light rain, 0.5 heavy rain, past it a thunderstorm;
// - wetness: the surfaces' film of water, 0 dry to 1 wet through: up within minutes while it rains, down over a quarter
//   of an hour when it stops;
// - water: standing water, 0 none to 1: towards the intensity over half an hour, drained over two.
//
// The rain comes from the clouds' weather (render::CloudWeather::rain), over the whole track whatever their cover (a
// shower from a sky with gaps, the sun out: before 2026-12-14 it fell only where they covered 0.6 of the sky and more,
// which was held overcast while it rained); a weather system moves both. The rates are those of
// plugin-dynamic-conditions (step_rain).

#include "openac/render/forward.h"

#include <optional>
#include <string_view>

namespace openac::light {

struct RainState {
    float intensity = 0, wetness = 0, water = 0;
    bool operator==(const RainState&) const = default;
};

// The state `seconds` on, its intensity eased towards `target` (over a few seconds: none 9 s after heavy rain), on a road at `road_c`
// degrees Celsius (drying faster the warmer: 10 to 35 degrees span the rates).
void step_rain(RainState& state, float target, double seconds, float road_c = 20);

// How much of the sun the rain's clouds hide under an overcast: 0 none (no rain) to 1 all (0.2 and more).
float rain_overcast(float intensity);
// How much the rain's clouds are a sheet over the sky at the clouds' cover `cover` (render::CloudWeather::coverage):
// 0 up to half of it (heaps with the sun out between them: a shower in sunshine), 1 from 0.9 (overcast, as the game's
// 6_mid_clouds has no sun).
float rain_sheet(float cover);

// The light under the rain: `clear` (the weather's, its sun already shaded by the clouds over the car) with, under a
// sheet of cloud (rain_sheet of `cover`), the sun (and so its highlights) hidden by rain_overcast and part of its
// light turned into the ambient light (grey, dimmer the harder it rains); and the fog closer and greyer, its haze:
// under an overcast grey and as close as it is the harder it rains, under a sky with gaps (the sun out) lighter, less
// grey and further. The sky is left to the procedural clouds the rain falls from. `clear` itself for no rain.
render::Lighting rain_light(const render::Lighting& clear, float intensity, float cover);
// The parts of the light rain_light changes, from `from` into `to` (the rest of `to` as it is).
void copy_rain_light(const render::Lighting& from, render::Lighting& to);

// The spray the cars ahead throw up off a wet road, `thickness` 0..1 where the eyes are: the fog greyer (a little
// brighter than the haze's grey), thicker (towards 0.92 of it) and closer (towards 50 m).
void spray_fog(render::Lighting& light, float thickness);

// What a drive does with the rain (DriveOptions::rain).
struct RainOptions {
    // The state at the start and the rain from then on, by hand (--rain <intensity>[,<wetness>,<water>]): the clouds
    // made heavy enough to hold it. None: the weather's.
    std::optional<RainState> forced;
    double stop_after = -1; // --rain-stop: the forced rain lifted this many seconds into the drive (below 0: never)
    bool grip = true;  // the tyres' grip falls on a wet road (sim/wet_grip.h)
    bool sound = true; // its sound (sound/rain_sound.h)
    // Its sounds placed about the head as it turns (the rain around fixed in the world, the car's roof and glass on the
    // car); off: placed as the head facing ahead in the car whichever way it turns (for comparisons).
    bool sound_spatial = true;
    bool wiper_sound = true; // the player's car's wipers' (sound/wiper_sound.h)
    bool glass_film = true;  // heavy rain's film of water over the glass (render::glass_film; --glass-film)
    float splash_reach = 36; // how far out the drops land, metres (render::splash_layout: 9 the near square alone)
    bool lamp_light = true;  // the falling drops and the splashes lit by the track's lamps (render::RainDrops::lamp_light)
    // The splashes' look set by hand (--splash-tuning, the headset's debug panel), for tuning by eye; never saved.
    render::SplashTuning splash;
    // The player's car's wipers (docs/RAIN.md "The windscreen"): as hard as it rains (Auto: off when dry, a wipe every
    // 5 s in a drizzle, Slow from light rain, Fast in heavy rain), or held at a speed.
    enum class Wipers { Auto, Off, Slow, Fast };
    Wipers wipers = Wipers::Auto;
};

// --wipers' value: "auto", "off", "slow", "fast"; none for anything else. And a mode's name.
inline std::optional<RainOptions::Wipers> wipers_named(std::string_view name) {
    using W = RainOptions::Wipers;
    if (name == "auto") return W::Auto;
    if (name == "off") return W::Off;
    if (name == "slow") return W::Slow;
    if (name == "fast") return W::Fast;
    return std::nullopt;
}
inline const char* name_of(RainOptions::Wipers w) {
    using W = RainOptions::Wipers;
    return w == W::Off ? "off" : w == W::Slow ? "slow" : w == W::Fast ? "fast" : "auto";
}

// --rain's value: "<intensity>[,<wetness>,<water>]" (wetness 1 and water the intensity where not given, as after a
// while of rain); none for anything else.
std::optional<RainState> rain_named(const char* text);

} // namespace openac::light
