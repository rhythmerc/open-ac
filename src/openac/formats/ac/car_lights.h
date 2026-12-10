#pragma once
// A car's lamps (data/lights.ini): the meshes its brake lamps and its lights light, and their colours
// (docs/formats/assetto_corsa.md, "Lamps").
#include "openac/formats/ac/ac_text.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace openac::ac {

struct CarLamp {
    std::string node;                          // NAME: the node lit (a mesh, or a node over meshes)
    bool brake = false;                        // a [BRAKE_n]: lit while braking (else a [LIGHT_n]: with the lights)
    std::array<float, 3> color{};              // COLOR: its emission when lit
    std::optional<std::array<float, 3>> off;   // a brake lamp's OFF_COLOR, files of [HEADER] VERSION 2 on: its emission
                                               // with the lights on and the brake let go
};

std::vector<CarLamp> read_car_lights(const AcIni& ini);

// A lamp's emission (none: the material's own): a brake lamp braking is COLOR (with the lights on too, the brighter
// of COLOR and OFF_COLOR), with only the lights on OFF_COLOR; a light with the lights on is COLOR.
std::optional<std::array<float, 3>> lamp_emission(const CarLamp& lamp, bool braking, bool lights);

// Each mesh's emission from the lamps that light it (`lamps_of`: per mesh, their places in `lamps`): the brightest of
// theirs as rgb with w 1, or all 0 when none is lit (its material's own). `glow` is sized as `lamps_of`.
void lamp_glow(const std::vector<CarLamp>& lamps, const std::vector<std::vector<int>>& lamps_of, bool braking, bool lights,
               std::vector<std::array<float, 4>>& glow);

} // namespace openac::ac
