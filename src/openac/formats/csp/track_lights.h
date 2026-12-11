#pragma once
// Custom Shaders Patch's track lights (`[LIGHT_...]`, `[LIGHT_SERIES_...]`): lights at places given, or one at each
// group of the vertices of the meshes named, shining by a condition (docs/formats/csp.md "Lights").

#include "openac/formats/csp/csp_ini.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace openac::csp {

using V3 = std::array<float, 3>;

struct LightSpec {
    bool series = false;
    // Where (any of): places with their own directions (none: `direction`), a line, or the meshes named by name or by
    // material (`?`, `*`), split into groups of vertices within `cluster` metres; a single light takes the largest
    // group, a series one at each. Each moved by `offset`.
    std::vector<V3> positions;
    std::vector<std::optional<V3>> directions; // per position
    std::optional<V3> line_from, line_to;
    std::vector<std::string> meshes, materials;
    float cluster = 10;
    V3 offset{};
    // Where it shines: `direction`, or with `direction_normal` its group's vertices' normals summed, plus
    // `direction_offset`.
    V3 direction{0, -1, 0};
    bool direction_normal = false;
    V3 direction_offset{0, -0.4f, 0};
    // How.
    V3 color{40, 40, 40};
    float spot = 120, sharpness = 0.3f, range = 40, gradient = 0.2f;
    float specular = 0, concentration = 0.88f;
    float fade_at = 400, fade_smooth = 50; // half its strength at fade_at metres from the eyes, fading over fade_smooth
    std::string condition;                 // empty: always on
    std::string name;                      // DESCRIPTION, or its section's
};

// The file's lights (ACTIVE=0 ones left out), with a note for each part not read.
std::vector<LightSpec> read_track_lights(const Ini& ini, std::vector<std::string>& notes);

} // namespace openac::csp
