#include "openac/light/csp_track.h"

#include "base/file.h"

namespace openac::light {

std::unique_ptr<CspTrack> CspTrack::read(const std::string& track_folder, std::vector<std::string>& notes) {
    const std::string folder = track_folder + "/extension";
    const auto bytes = gt3r::read_host_file(folder + "/ext_config.ini");
    if (!bytes) return nullptr;
    return std::make_unique<CspTrack>(std::string(bytes->begin(), bytes->end()), folder, notes);
}

CspTrack::CspTrack(const std::string& text, const std::string& folder, std::vector<std::string>& notes)
    : conditions_([&] {
          const csp::Ini ini = csp::parse_ini(text);
          adjust_ = csp::read_material_adjustments(ini, notes);
          return csp::read_conditions(ini, folder, notes);
      }()) {
    for (const csp::MaterialAdjustment& a : adjust_) {
        const int c = a.condition.empty() ? -1 : conditions_.find(a.condition);
        if (!a.condition.empty() && c < 0) notes.push_back("material adjustment: no condition " + a.condition + " (always on)");
        condition_of_.push_back(c);
        render::GlowAdjust g;
        if (a.on) g.on = {(*a.on)[0], (*a.on)[1], (*a.on)[2]};
        if (a.off) g.off = {(*a.off)[0], (*a.off)[1], (*a.off)[2]};
        g.own_on = !a.on, g.own_off = !a.off;
        glow_.push_back(g);
    }
}

int CspTrack::mark(const ac::Kn5& kn5, const gt3r::scene::Model& model, std::vector<render::MeshSurface>& surfaces) const {
    if (adjust_.empty()) return 0;
    int marked = 0;
    for (size_t i = 0; i < model.meshes.size() && i < surfaces.size(); ++i) {
        const int node = model.meshes[i].node;
        if (node < 0 || size_t(node) >= kn5.nodes.size()) continue;
        const ac::Kn5::Node& n = kn5.nodes[size_t(node)];
        const std::string_view material = n.material < kn5.materials.size() ? std::string_view(kn5.materials[n.material].name) : std::string_view();
        const int a = csp::adjustment_for(adjust_, material, n.name);
        if (a >= 0) surfaces[i].adjust = a, ++marked;
    }
    return marked;
}

void CspTrack::update(const csp::ConditionInputs& in, float seconds) {
    conditions_.update(in, seconds);
    for (size_t i = 0; i < glow_.size(); ++i) glow_[i].share = condition_of_[i] < 0 ? 1.0f : conditions_.value(condition_of_[i]);
}

} // namespace openac::light
