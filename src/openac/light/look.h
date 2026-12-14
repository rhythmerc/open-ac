#pragma once
// The enhancements over AC's own picture, each one switch (docs/LIGHTING.md): all off under the Vanilla preset, the
// picture then exactly AC's; on under Enhanced (a drive's default: DriveOptions::look); any other mix is Custom.
// Look{} is Vanilla.

#include <optional>
#include <string_view>

namespace openac::light {

struct Look {
    // Lit in linear light (render::Lighting::linear) instead of display space as AC draws.
    bool linear = false;
    // A track's Custom Shaders Patch config (extension/ext_config.ini): its materials' glow by the time of day.
    bool csp_configs = false;
    // Each car's headlamps light what is ahead of it (with its lights on).
    bool headlamps = false;
    // The sky's clouds: the game's pictures as AC lays them out (Vanilla), our own procedural ones (docs/CLOUDS.md),
    // or none.
    enum class Clouds { Game, Procedural, Off };
    Clouds clouds = Clouds::Game;
    // Rain (light/rain.h, docs/RAIN.md), past AC's range (it has none): the weather's rain, which greys the light and
    // wets the road; the surfaces darker and glossier as they get wet (`wet`), with water standing where it collects on
    // the road and its drained parts damp (`puddles`, with `wet`); falling drops about the eyes
    // (`rain_drops`); the haze thrown up behind cars on a wet road (`spray`); the drops landing on the ground about the
    // eyes, as crowns and on standing water as ripples (`splashes`); drops on the player's car's windscreen, cleared by
    // its wipers (`windscreen`), and on its other glass seen from the seat: the side, rear and quarter windows
    // (`side_glass`, with the windscreen's).
    bool rain = false, wet = false, puddles = false, rain_drops = false, spray = false, splashes = false, windscreen = false, side_glass = false;
    // The reflection looked up as from where the car is now, its faces drawn a few frames ago taken as moved with it
    // (render::ReflectionOptions::proxy): steady at speed with a face or two drawn a frame.
    bool steady_reflections = false;

    static Look vanilla() { return {}; }
    static Look enhanced() {
        Look l;
        l.linear = true, l.csp_configs = true, l.headlamps = true, l.clouds = Clouds::Procedural;
        l.rain = l.wet = l.puddles = l.rain_drops = l.spray = l.splashes = l.windscreen = l.side_glass = true;
        l.steady_reflections = true;
        return l;
    }
    // "vanilla", "enhanced"; none for another name.
    static std::optional<Look> preset(std::string_view name) {
        if (name == "vanilla") return vanilla();
        if (name == "enhanced") return enhanced();
        return std::nullopt;
    }
    // --clouds's names: "game", "procedural", "off"; none for another.
    static std::optional<Clouds> clouds_named(std::string_view name) {
        if (name == "game") return Clouds::Game;
        if (name == "procedural") return Clouds::Procedural;
        if (name == "off") return Clouds::Off;
        return std::nullopt;
    }
    static const char* name_of(Clouds c) { return c == Clouds::Procedural ? "procedural" : c == Clouds::Off ? "off" : "game"; }
    bool operator==(const Look&) const = default;
    // "vanilla", "enhanced" or "custom".
    const char* name() const { return *this == vanilla() ? "vanilla" : *this == enhanced() ? "enhanced" : "custom"; }
};

} // namespace openac::light
