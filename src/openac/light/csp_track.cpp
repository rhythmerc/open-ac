#include "openac/light/csp_track.h"

#include "base/file.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_map>

namespace openac::light {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::unique_ptr<CspTrack> CspTrack::read(const std::string& track_folder, const std::string& configs, std::vector<std::string>& notes,
                                          std::string* from) {
    // The track's own first: its author's (open-ac's choice: CSP's wiki does not say which wins, docs/CSP_CONFIGS.md).
    std::string folder = track_folder + "/extension", file = folder + "/ext_config.ini";
    auto bytes = gt3r::read_host_file(file);
    if (!bytes && !configs.empty()) {
        std::string id = track_folder;
        while (!id.empty() && (id.back() == '/' || id.back() == '\\')) id.pop_back();
        id = id.substr(id.find_last_of("/\\") + 1);
        folder = configs + "/config/tracks";
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
            if (!e.dir && lower(e.name) == lower(id) + ".ini") file = folder + "/" + e.name, bytes = gt3r::read_host_file(file);
    }
    if (!bytes) return nullptr;
    if (from) *from = file;
    return std::make_unique<CspTrack>(std::string(bytes->begin(), bytes->end()), folder, notes);
}

CspTrack::CspTrack(const std::string& text, const std::string& folder, std::vector<std::string>& notes)
    : CspTrack(csp::parse_ini(text), folder, notes) {}

CspTrack::CspTrack(const csp::Ini& ini, const std::string& folder, std::vector<std::string>& notes)
    : adjust_(csp::read_material_adjustments(ini, notes)), conditions_(csp::read_conditions(ini, folder, notes)),
      lights_(csp::read_track_lights(ini, notes)), replace_(csp::read_model_replacements(ini, notes)),
      changes_(csp::read_scene_changes(ini, notes)), folder_(folder) {
    for (size_t i = 0; i < lights_.size(); ++i) {
        const csp::LightSpec& l = lights_[i];
        const int c = l.condition.empty() ? -1 : conditions_.find(l.condition);
        if (!l.condition.empty() && c < 0) notes.push_back("light " + l.name + ": no condition " + l.condition + " (always on)");
        light_condition_.push_back(c);
        auto v = [](const csp::V3& a) { return gt3r::render::Vec3{a[0], a[1], a[2]}; };
        const gt3r::render::Vec3 offset = v(l.offset);
        for (size_t k = 0; k < l.positions.size(); ++k) {
            Lamp p;
            p.spec = int(i), p.position = v(l.positions[k]) + offset;
            p.direction = gt3r::render::normalize(v(l.directions[k] ? *l.directions[k] : l.direction));
            fixed_.push_back(p);
        }
        if (l.line_from) {
            Lamp p;
            p.spec = int(i), p.position = v(*l.line_from) + offset, p.line = v(*l.line_to) - v(*l.line_from);
            p.direction = gt3r::render::normalize(v(l.direction));
            fixed_.push_back(p);
        }
    }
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

std::vector<CspTrack::Lamp> CspTrack::lamps_of(const ac::Kn5& kn5) const {
    namespace gr = gt3r::render;
    std::vector<Lamp> out;
    for (size_t i = 0; i < lights_.size(); ++i) {
        const csp::LightSpec& l = lights_[i];
        if (l.meshes.empty() && l.materials.empty()) continue;
        // Groups of the named meshes' vertices (in the model's frame): each vertex joins the nearest group whose middle
        // is within `cluster` metres, else starts one (CSP's wiki, "About splitting into groups").
        struct Group {
            gr::Vec3 sum{}, lo, hi, normals{};
            size_t count = 0;
            gr::Vec3 middle() const { return sum * (1.0f / float(count)); }
        };
        std::vector<Group> groups;
        std::unordered_map<long long, std::vector<int>> near; // by the cell of `cluster` metres a group began in
        const float c = l.cluster;
        auto key = [&](long long x, long long y, long long z) { return (x * 73856093LL) ^ (y * 19349663LL) ^ (z * 83492791LL); };
        for (size_t n = 0; n < kn5.nodes.size(); ++n) {
            const ac::Kn5::Node& node = kn5.nodes[n];
            if (node.kind != ac::Kn5::Node::Mesh || node.vertices.empty()) continue;
            const std::string_view material = node.material < kn5.materials.size() ? std::string_view(kn5.materials[node.material].name) : "";
            bool named = false;
            for (const std::string& p : l.meshes) named = named || csp::name_matches(p, node.name);
            for (const std::string& p : l.materials) named = named || csp::name_matches(p, material);
            if (!named) continue;
            const std::array<float, 16> m = kn5.world(int(n));
            for (const ac::Kn5::Vertex& vx : node.vertices) {
                const float* q = vx.pos;
                const gr::Vec3 p{q[0] * m[0] + q[1] * m[4] + q[2] * m[8] + m[12], q[0] * m[1] + q[1] * m[5] + q[2] * m[9] + m[13],
                                 q[0] * m[2] + q[1] * m[6] + q[2] * m[10] + m[14]};
                const float* nv = vx.normal;
                const gr::Vec3 nw{nv[0] * m[0] + nv[1] * m[4] + nv[2] * m[8], nv[0] * m[1] + nv[1] * m[5] + nv[2] * m[9],
                                  nv[0] * m[2] + nv[1] * m[6] + nv[2] * m[10]};
                const long long cx = (long long)std::floor(p.x / c), cy = (long long)std::floor(p.y / c), cz = (long long)std::floor(p.z / c);
                int best = -1;
                float best_d = c;
                for (long long dx = -1; dx <= 1; ++dx)
                    for (long long dy = -1; dy <= 1; ++dy)
                        for (long long dz = -1; dz <= 1; ++dz) {
                            const auto it = near.find(key(cx + dx, cy + dy, cz + dz));
                            if (it == near.end()) continue;
                            for (int g : it->second)
                                if (const float d = gr::length(groups[size_t(g)].middle() - p); d < best_d) best_d = d, best = g;
                        }
                if (best < 0) {
                    best = int(groups.size());
                    groups.push_back({{}, p, p, {}, 0});
                    near[key(cx, cy, cz)].push_back(best);
                }
                Group& g = groups[size_t(best)];
                g.sum = g.sum + p, g.normals = g.normals + nw, ++g.count;
                g.lo = {std::min(g.lo.x, p.x), std::min(g.lo.y, p.y), std::min(g.lo.z, p.z)};
                g.hi = {std::max(g.hi.x, p.x), std::max(g.hi.y, p.y), std::max(g.hi.z, p.z)};
            }
        }
        if (groups.empty()) continue;
        if (!l.series) {
            // A single light: the largest group alone.
            size_t largest = 0;
            for (size_t g = 1; g < groups.size(); ++g)
                if (groups[g].count > groups[largest].count) largest = g;
            groups = {groups[largest]};
        }
        const gr::Vec3 offset{l.offset[0], l.offset[1], l.offset[2]};
        for (const Group& g : groups) {
            Lamp p;
            p.spec = int(i);
            p.position = (g.lo + g.hi) * 0.5f + offset; // (❓ the group's box's middle)
            const gr::Vec3 along = l.direction_normal && gr::length(g.normals) > 0
                                       ? gr::normalize(g.normals) + gr::Vec3{l.direction_offset[0], l.direction_offset[1], l.direction_offset[2]}
                                       : gr::Vec3{l.direction[0], l.direction[1], l.direction[2]};
            p.direction = gr::length(along) > 0 ? gr::normalize(along) : gr::Vec3{0, -1, 0};
            out.push_back(p);
        }
    }
    return out;
}

void CspTrack::add_lights(const std::vector<Lamp>& lamps, const gt3r::render::Vec3& offset, const gt3r::render::Vec3& eyes,
                          std::vector<render::Light>& out) const {
    namespace gr = gt3r::render;
    for (const Lamp& p : lamps) {
        const csp::LightSpec& l = lights_[size_t(p.spec)];
        const int c = light_condition_[size_t(p.spec)];
        const float on = c < 0 ? 1.0f : conditions_.value(c);
        if (on <= 0) continue;
        render::Light r;
        r.position = p.position + offset, r.line = p.line, r.direction = p.direction;
        // Half its strength at fade_at metres, fading over fade_smooth.
        const float far = gr::length(r.position + r.line * 0.5f - eyes), half = std::max(l.fade_smooth, 1.0f) * 0.5f;
        const float t = std::clamp((far - (l.fade_at - half)) / (2 * half), 0.0f, 1.0f), fade = 1 - t * t * (3 - 2 * t);
        if (fade <= 0) continue;
        r.color = gr::Vec3{l.color[0], l.color[1], l.color[2]} * (on * fade);
        r.range = l.range, r.gradient = l.gradient, r.spot = l.spot, r.sharpness = l.sharpness;
        r.concentration = l.concentration, r.specular = l.specular;
        out.push_back(r);
    }
}

void CspTrack::update(const csp::ConditionInputs& in, float seconds) {
    conditions_.update(in, seconds);
    for (size_t i = 0; i < glow_.size(); ++i) glow_[i].share = condition_of_[i] < 0 ? 1.0f : conditions_.value(condition_of_[i]);
}


std::vector<CspTrack::Insert> CspTrack::inserts_for(std::string_view file, bool first) const {
    std::vector<Insert> out;
    if (!models_) return out;
    for (const csp::ModelReplacement& r : replace_)
        if (!r.insert.empty() && (r.file.empty() ? first : csp::name_matches(r.file, file))) {
            const std::string path = folder_ + "/" + r.insert;
            if (std::find_if(out.begin(), out.end(), [&](const Insert& i) { return i.path == path; }) == out.end()) out.push_back({path, r.after});
        }
    return out;
}

std::vector<bool> CspTrack::hidden(const ac::Kn5& kn5, std::string_view file) const {
    std::vector<const csp::ModelReplacement*> mine;
    if (!models_) return {};
    for (const csp::ModelReplacement& r : replace_)
        // (What a model inserted in their place replaces stays while that model is not here: Highlands' config hides the
        // whole town for a 107 MB file of its own, a player who drives without it keeps the track's.)
        if (!r.hide.empty() && (r.file.empty() || csp::name_matches(r.file, file)) && (r.insert.empty() || gt3r::host_path_exists(folder_ + "/" + r.insert)))
            mine.push_back(&r);
    if (mine.empty()) return {};
    std::vector<bool> out(kn5.nodes.size(), false);
    bool any = false;
    for (size_t i = 0; i < kn5.nodes.size(); ++i) {
        const ac::Kn5::Node& n = kn5.nodes[i];
        bool h = n.parent >= 0 && size_t(n.parent) < i && out[size_t(n.parent)];
        if (!h && csp::hideable(n.name))
            for (const csp::ModelReplacement* r : mine)
                for (const std::string& p : r->hide) h = h || csp::name_matches(p, n.name);
        out[i] = h, any = any || h;
    }
    if (!any) return {};
    return out;
}

std::vector<bool> CspTrack::prepare(ac::Kn5& kn5, std::string_view file) const {
    std::vector<bool> out = hidden(kn5, file);
    if (!models_ || changes_.empty()) return out;
    const size_t nodes = kn5.nodes.size();
    std::vector<bool> off(nodes, false);
    bool any_off = false;
    std::vector<int> own(nodes, -1); // a mesh's own material (made for a change naming it in MESHES)
    for (const csp::SceneChange& c : changes_) {
        std::vector<bool> changed(kn5.materials.size(), false); // (each material once a change)
        const auto restyle = [&](ac::Kn5::Material& m) {
            if (c.shader) {
                // A shader whose txMaps weighed the highlights changed for one without: its strong ksSpecular, drawn plain,
                // would whiten it towards the sun (Highlands' grass, 0.4; the stock ksGrass have 0.05 at most). The
                // section's own, if any, below.
                const auto mapped = [](const std::string& s) { return s.rfind("ksPerPixelMultiMap", 0) == 0; };
                if (mapped(m.shader) && !mapped(*c.shader)) m.values["ksSpecular"] = {0, 0, 0, 0};
                m.shader = *c.shader;
            }
            for (const auto& [slot, path] : c.files) {
                // The picture beside the config, once in the model (a name of its own: never one of the model's).
                const std::string name = "csp:" + lower(path);
                if (!picture(name)) continue;
                if (std::none_of(kn5.textures.begin(), kn5.textures.end(), [&](const ac::Kn5::Texture& t) { return t.name == name; })) {
                    ac::Kn5::Texture t;
                    t.name = name;
                    kn5.textures.push_back(std::move(t)); // (its bytes from picture(): ac::Kn5ModelOptions::more_pictures)
                }
                m.textures[slot] = name;
            }
            if (c.blend) m.blend = u8(*c.blend);
            if (c.alpha_tested) m.alpha_tested = *c.alpha_tested;
            for (const auto& [name, v] : c.props) {
                // A number in the first lane; a colour or a pair in the rest as well (ac::Kn5::Material::values).
                std::array<float, 4> lanes{v[0], 0, 0, 0};
                if (v.size() > 1) lanes = {v[0], v[0], v[1], v.size() > 2 ? v[2] : 0};
                m.values[name] = lanes;
            }
        };
        const bool restyles = c.blend || c.alpha_tested || !c.props.empty() || c.shader || !c.files.empty();
        for (size_t i = 0; i < nodes; ++i) {
            ac::Kn5::Node& n = kn5.nodes[i];
            if (n.kind == ac::Kn5::Node::Transform || n.material >= kn5.materials.size()) continue;
            const ac::Kn5::Material& mt = kn5.materials[n.material];
            std::vector<std::string> textures;
            for (const auto& [slot, t] : mt.textures) textures.push_back(t);
            bool by_material = false, by_mesh = false;
            for (const std::string& p : c.materials) by_material = by_material || csp::material_matches(p, mt.name, mt.shader, textures);
            for (const std::string& p : c.meshes) by_mesh = by_mesh || csp::name_matches(p, n.name);
            if (!by_material && !by_mesh) continue;
            if (c.drawn) off[i] = !*c.drawn, any_off = any_off || off[i];
            if (c.transparent) n.transparent = *c.transparent;
            if (c.casts_shadows) n.casts_shadows = *c.casts_shadows;
            if (!restyles || c.mesh_adjustment) continue;
            if (by_material) {
                if (!changed[n.material]) changed[n.material] = true, restyle(kn5.materials[n.material]);
            } else {
                // Named by its mesh: a material of its own (CSP's wiki: "each mesh in MESHES would get its own material").
                if (own[i] < 0) {
                    own[i] = int(kn5.materials.size());
                    kn5.materials.push_back(kn5.materials[n.material]);
                    changed.push_back(false), n.material = u32(own[i]);
                }
                restyle(kn5.materials[n.material]);
            }
        }
    }
    if (!any_off) return out;
    if (out.empty()) out.assign(nodes, false);
    for (size_t i = 0; i < nodes; ++i) out[i] = out[i] || off[i] || (kn5.nodes[i].parent >= 0 && size_t(kn5.nodes[i].parent) < i && out[size_t(kn5.nodes[i].parent)]);
    return out;
}

std::shared_ptr<const gt3r::Bytes> CspTrack::picture(std::string_view name) const {
    if (name.rfind("csp:", 0) != 0) return nullptr;
    const std::string key(name);
    std::lock_guard<std::mutex> hold(files_mutex_);
    if (const auto it = files_.find(key); it != files_.end()) return it->second;
    std::shared_ptr<const gt3r::Bytes> bytes;
    // The file by its name without case (configs are written on Windows).
    const std::string want = key.substr(4);
    std::string dir = folder_, leaf = want;
    if (const size_t slash = want.find_last_of("/\\"); slash != std::string::npos) dir += "/" + want.substr(0, slash), leaf = want.substr(slash + 1);
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir))
        if (!e.dir && lower(e.name) == leaf)
            if (auto b = gt3r::read_host_file(dir + "/" + e.name)) bytes = std::make_shared<const gt3r::Bytes>(std::move(*b));
    files_[key] = bytes;
    return bytes;
}

} // namespace openac::light
