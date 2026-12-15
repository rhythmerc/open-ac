#pragma once
// Custom Shaders Patch's changes to a track's meshes and materials as it loads (docs/formats/csp.md "Shader replacements
// and mesh adjustments"): `[SHADER_REPLACEMENT_...]` (a material's blend mode, its numbers, a mesh shown or not) and
// `[MESH_ADJUSTMENT_...]` (a mesh's flags: drawn or not); a material's shader and pictures from files beside the config. Read as CSP's wiki gives their keys; applied in the file's order.

#include "openac/formats/csp/csp_ini.h"

#include <optional>
#include <string>
#include <vector>

namespace openac::csp {

struct SceneChange {
    // Patterns (name_matches; "material:", "shader:", "texture:" with a name against the material's, its shader's or one
    // of its textures'). A mesh matches by its own name in `meshes`, or by its material in `materials`.
    std::vector<std::string> materials, meshes;
    // The mesh drawn (IS_VISIBLE; a mesh adjustment's IS_RENDERABLE and IS_ACTIVE: false not drawn).
    std::optional<bool> drawn;
    std::optional<bool> transparent;   // IS_TRANSPARENT
    std::optional<bool> casts_shadows; // CAST_SHADOWS (0, 1; TERRAIN as 1)
    // BLEND_MODE: 0 opaque, 1 alpha blended, 2 alpha to coverage (the kn5's own codes); alpha tested with it.
    std::optional<int> blend;
    std::optional<bool> alpha_tested;
    // PROP_n / PROP_... / KEY_n and VALUE_n: a material's number by name, its values as written (one to four).
    std::vector<std::pair<std::string, std::vector<float>>> props;
    // SHADER: the material's shader by name (its numbers above are for it).
    std::optional<std::string> shader;
    // RESOURCE_n with RESOURCE_FILE_n: a slot of the material (txDetailNM, ...) given a picture from a file beside the
    // config (its name as written).
    std::vector<std::pair<std::string, std::string>> files;
    bool mesh_adjustment = false; // a [MESH_ADJUSTMENT_...] (its flags alone)
};

// The file's shader replacements and mesh adjustments (ACTIVE=0 left out), in its order, with a note for each part not
// read (RESOURCE_n other than with a file, CULL_MODE, DEPTH_MODE, the blend modes ADD, MULTIPLY, TRANSPARENT_AS_BLACK,
// queries in braces).
std::vector<SceneChange> read_scene_changes(const Ini& ini, std::vector<std::string>& notes);

// Whether a pattern of MATERIALS names this material (its name, shader and textures for the "property:" forms).
bool material_matches(std::string_view pattern, std::string_view material, std::string_view shader,
                      const std::vector<std::string>& textures);

} // namespace openac::csp
