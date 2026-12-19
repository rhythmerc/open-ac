#pragma once
// A track's Custom Shaders Patch config as the light uses it (docs/LIGHTING.md "CSP configs"): its conditions, and its
// material adjustments' emissions worked out each frame for the meshes they name. A content-driven enhancement: used
// only with "CSP configs" on.

#include "openac/formats/ac/kn5.h"
#include "openac/formats/csp/conditions.h"
#include "openac/formats/csp/material_adjustments.h"
#include "openac/formats/csp/model_replacements.h"
#include "openac/formats/csp/track_lights.h"
#include "openac/formats/csp/scene_changes.h"
#include "openac/render/forward.h"

#include "scene/model.h"

#include <map>
#include <memory>
#include <mutex>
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
    // Model replacements: the models inserted beside the track's model `file` (its file's name, against FILE's pattern;
    // `first`: the layout's first model, which a replacement naming no file goes with), as paths beside the config;
    // placed as the model is (the node they go in beside taken as at the model's origin: docs/formats/csp.md).
    struct Insert {
        std::string path;  // the model's file
        std::string after; // the node it goes in beside (INSERT_AFTER), "" none
    };
    std::vector<Insert> inserts_for(std::string_view file, bool first) const;
    // Whether the replacements are used (both helpers give nothing until they are): set before the models are read,
    // with the "CSP configs" switch on (vanilla's models otherwise).
    void use_models(bool on) { models_ = on; }
    // The nodes of `kn5` (the model `file`) its replacements hide, with what is under them; empty when none. A
    // replacement whose inserted model is not here (not fetched) hides nothing.
    std::vector<bool> hidden(const ac::Kn5& kn5, std::string_view file) const;
    // Its shader replacements and mesh adjustments (csp/scene_changes.h) made to `kn5` (the model `file`) as it is read,
    // in the file's order: materials' blend modes and numbers (a mesh named in MESHES given a material of its own), and
    // meshes' flags; then hidden(). The nodes not to be drawn, with what is under them; empty when none. Nothing
    // without use_models (vanilla's models).
    std::vector<bool> prepare(ac::Kn5& kn5, std::string_view file) const;
    // A picture a change gives from a file beside the config (SHADER_REPLACEMENT's RESOURCE_FILE_n), by the name prepare
    // gives it in a model ("csp:" and the file's name, lower case): its file's bytes, null when it is none or cannot be
    // read. Read once.
    std::shared_ptr<const gt3r::Bytes> picture(std::string_view name) const;
    size_t scene_changes() const { return changes_.size(); }
    const std::vector<csp::ModelReplacement>& replacements() const { return replace_; }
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
    std::vector<csp::ModelReplacement> replace_;
    std::vector<csp::SceneChange> changes_;
    std::string folder_; // the config's
    mutable std::mutex files_mutex_; // (cells are prepared on the streamer's threads)
    mutable std::map<std::string, std::shared_ptr<const gt3r::Bytes>> files_; // pictures read, by name
    bool models_ = false;
    std::vector<Lamp> fixed_;
};

} // namespace openac::light
