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

    static Look vanilla() { return {}; }
    static Look enhanced() {
        Look l;
        l.linear = true, l.csp_configs = true, l.headlamps = true;
        return l;
    }
    // "vanilla", "enhanced"; none for another name.
    static std::optional<Look> preset(std::string_view name) {
        if (name == "vanilla") return vanilla();
        if (name == "enhanced") return enhanced();
        return std::nullopt;
    }
    bool operator==(const Look&) const = default;
    // "vanilla", "enhanced" or "custom".
    const char* name() const { return *this == vanilla() ? "vanilla" : *this == enhanced() ? "enhanced" : "custom"; }
};

} // namespace openac::light
