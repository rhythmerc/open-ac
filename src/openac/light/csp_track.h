#pragma once
// A track's Custom Shaders Patch config as the light uses it (docs/LIGHTING.md "CSP configs"): its conditions, and its
// material adjustments' emissions worked out each frame for the meshes they name. A content-driven enhancement: used
// only with "CSP configs" on.

#include "openac/formats/ac/kn5.h"
#include "openac/formats/csp/conditions.h"
#include "openac/formats/csp/material_adjustments.h"
#include "openac/formats/csp/track_lights.h"
#include "openac/render/forward.h"

#include "scene/model.h"

#include <memory>
#include <string>
#include <vector>

namespace openac::light {

class CspTrack {
public:
    // A light of the config placed: its spec (in `lights()`), where it is and which way it shines (in its model's frame,
    // or the world's for a light at a place given).
    struct Lamp {
        int spec = 0;
        gt3r::render::Vec3 position, direction{0, -1, 0}, line{};
    };

    // The track folder's extension/ext_config.ini; without one, the track's in a copy of CSP's configs project
    // (`configs`: its folder, docs/CSP_CONFIGS.md; config/tracks/<track>.ini, the name without case); null without
    // either. `from`: the file read. Its notes: what it holds that is not read.
    static std::unique_ptr<CspTrack> read(const std::string& track_folder, const std::string& configs, std::vector<std::string>& notes,
                                          std::string* from = nullptr);
    CspTrack(const std::string& text, const std::string& folder, std::vector<std::string>& notes);

    // Each mesh of `model` (ac::kn5_model's of `kn5`) that an adjustment names, by its material or its own name:
    // MeshSurface::adjust. The number marked.
    int mark(const ac::Kn5& kn5, const gt3r::scene::Model& model, std::vector<render::MeshSurface>& surfaces) const;
    // The conditions and the emissions they set, `seconds` after the last.
    void update(const csp::ConditionInputs& in, float seconds);
    const std::vector<render::GlowAdjust>& glow() const { return glow_; }

    // The lights of the meshes of `kn5` (a track model's, or a cell of its pack) that the lights name: one at each group
    // of their vertices (a single light: at its largest group), in the model's frame.
    std::vector<Lamp> lamps_of(const ac::Kn5& kn5) const;
    // The lights at places given (their own, in the world).
    const std::vector<Lamp>& fixed_lamps() const { return fixed_; }
    // `lamps` moved by `offset` (their model's place) as they shine this moment, seen from `eyes`: by their condition,
    // faded with the distance; those at 0 left out.
    void add_lights(const std::vector<Lamp>& lamps, const gt3r::render::Vec3& offset, const gt3r::render::Vec3& eyes,
                    std::vector<render::Light>& out) const;
    const std::vector<csp::LightSpec>& lights() const { return lights_; }
    size_t adjustments() const { return adjust_.size(); }
    size_t conditions() const { return conditions_.list().size(); }

private:
    CspTrack(const csp::Ini& ini, const std::string& folder, std::vector<std::string>& notes);
    std::vector<csp::MaterialAdjustment> adjust_;
    std::vector<int> condition_of_; // each adjustment's condition (-1: none, always on)
    csp::Conditions conditions_;
    std::vector<render::GlowAdjust> glow_;
    std::vector<csp::LightSpec> lights_;
    std::vector<int> light_condition_; // each light's condition (-1: none, always on)
    std::vector<Lamp> fixed_;
};

} // namespace openac::light
