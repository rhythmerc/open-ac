#pragma once
// Custom Shaders Patch's material adjustments (`[MATERIAL_ADJUSTMENT_...]`): a material's value set by a condition, from
// its "off" value to its "on" one (docs/formats/csp.md "Material adjustments"). Read so far: ksEmissive, the glow of
// lamps, signs and windows that a track switches on at night.

#include "openac/formats/csp/conditions.h"
#include "openac/formats/csp/csp_ini.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace openac::csp {

struct MaterialAdjustment {
    std::vector<std::string> materials, meshes; // patterns (name_matches); a mesh matches either list
    std::string condition;                      // its name (empty: on)
    // ksEmissive with the condition at 1 and at 0 (none: the material's own).
    std::optional<std::array<float, 3>> on, off;
};

// The file's adjustments that set ksEmissive (ACTIVE=0 ones left out), with a note for each part not read.
std::vector<MaterialAdjustment> read_material_adjustments(const Ini& ini, std::vector<std::string>& notes);

// The first adjustment for a mesh of this name and material (-1: none).
int adjustment_for(const std::vector<MaterialAdjustment>& list, std::string_view material, std::string_view mesh);

} // namespace openac::csp
