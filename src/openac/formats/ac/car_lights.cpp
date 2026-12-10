#include "openac/formats/ac/car_lights.h"

namespace openac::ac {

std::vector<CarLamp> read_car_lights(const AcIni& ini) {
    std::vector<CarLamp> out;
    const bool combined = ini.number("HEADER", "VERSION", 1) > 1;
    for (const char* prefix : {"BRAKE_", "LIGHT_"}) {
        const bool brake = prefix[0] == 'B';
        for (const std::string& s : ini.sections_starting(prefix)) {
            // Only BRAKE_<n> and LIGHT_<n> (LIGHT_ANIMATION_n and others are not lamps).
            if (s.size() == std::string(prefix).size() || s.find_first_not_of("0123456789", std::string(prefix).size()) != std::string::npos) continue;
            const auto name = ini.get(s, "NAME");
            if (!name || name->empty()) continue;
            CarLamp l;
            l.node = *name, l.brake = brake;
            l.color = ini.vec3(s, "COLOR").value_or(std::array<float, 3>{});
            if (brake && combined) l.off = ini.vec3(s, "OFF_COLOR");
            out.push_back(std::move(l));
        }
    }
    return out;
}

std::optional<std::array<float, 3>> lamp_emission(const CarLamp& lamp, bool braking, bool lights) {
    auto size = [](const std::array<float, 3>& c) { return c[0] * c[0] + c[1] * c[1] + c[2] * c[2]; };
    if (!lamp.brake) return lights ? std::optional(lamp.color) : std::nullopt;
    if (braking && lights && lamp.off && size(*lamp.off) > size(lamp.color)) return lamp.off;
    if (braking) return lamp.color;
    if (lights) return lamp.off;
    return std::nullopt;
}

void lamp_glow(const std::vector<CarLamp>& lamps, const std::vector<std::vector<int>>& lamps_of, bool braking, bool lights,
               std::vector<std::array<float, 4>>& glow) {
    glow.assign(lamps_of.size(), std::array<float, 4>{});
    for (size_t m = 0; m < lamps_of.size(); ++m)
        for (const int k : lamps_of[m]) {
            if (k < 0 || size_t(k) >= lamps.size()) continue;
            const auto e = lamp_emission(lamps[size_t(k)], braking, lights);
            std::array<float, 4>& g = glow[m];
            if (e && (g[3] == 0 || (*e)[0] * (*e)[0] + (*e)[1] * (*e)[1] + (*e)[2] * (*e)[2] > g[0] * g[0] + g[1] * g[1] + g[2] * g[2]))
                g = {(*e)[0], (*e)[1], (*e)[2], 1};
        }
}

} // namespace openac::ac
