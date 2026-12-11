#pragma once
// A track's Custom Shaders Patch config as the light uses it (docs/LIGHTING.md "CSP configs"): its conditions, and its
// material adjustments' emissions worked out each frame for the meshes they name. A content-driven enhancement: used
// only with "CSP configs" on.

#include "openac/formats/ac/kn5.h"
#include "openac/formats/csp/conditions.h"
#include "openac/formats/csp/material_adjustments.h"
#include "openac/render/forward.h"

#include "scene/model.h"

#include <memory>
#include <string>
#include <vector>

namespace openac::light {

class CspTrack {
public:
    // The track folder's extension/ext_config.ini; null without one. Its notes: what it holds that is not read.
    static std::unique_ptr<CspTrack> read(const std::string& track_folder, std::vector<std::string>& notes);
    CspTrack(const std::string& text, const std::string& folder, std::vector<std::string>& notes);

    // Each mesh of `model` (ac::kn5_model's of `kn5`) that an adjustment names, by its material or its own name:
    // MeshSurface::adjust. The number marked.
    int mark(const ac::Kn5& kn5, const gt3r::scene::Model& model, std::vector<render::MeshSurface>& surfaces) const;
    // The conditions and the emissions they set, `seconds` after the last.
    void update(const csp::ConditionInputs& in, float seconds);
    const std::vector<render::GlowAdjust>& glow() const { return glow_; }
    size_t adjustments() const { return adjust_.size(); }
    size_t conditions() const { return conditions_.list().size(); }

private:
    std::vector<csp::MaterialAdjustment> adjust_;
    std::vector<int> condition_of_; // each adjustment's condition (-1: none, always on)
    csp::Conditions conditions_;
    std::vector<render::GlowAdjust> glow_;
};

} // namespace openac::light
