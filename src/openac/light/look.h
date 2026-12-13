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

    static Look vanilla() { return {}; }
    static Look enhanced() {
        Look l;
        l.linear = true, l.csp_configs = true, l.headlamps = true, l.clouds = Clouds::Procedural;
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
