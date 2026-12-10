#include "openac/formats/ac/car_lods.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/picture.h"

#include <algorithm>
#include <cctype>
#include <tuple>

namespace openac::ac {

namespace scene = gt3r::scene;

std::vector<CarLod> read_car_lods(std::string_view lods_ini) {
    const AcIni ini = AcIni::parse(lods_ini);
    std::vector<CarLod> out;
    for (const std::string& section : ini.sections_starting("LOD_")) {
        const auto file = ini.get(section, "FILE");
        const CarLod l{file ? *file : std::string(), ini.number(section, "IN", 0), ini.number(section, "OUT", 0)};
        if (!l.file.empty() && l.out > l.in) out.push_back(l);
    }
    std::stable_sort(out.begin(), out.end(), [](const CarLod& a, const CarLod& b) { return a.in < b.in; });
    return out;
}

void join_meshes(const Kn5& from, scene::Model& model, std::vector<render::MeshSurface>& surfaces, const std::vector<int>* groups) {
    using Key = std::tuple<u32, bool, float, float, int>;
    std::map<Key, size_t> joined;
    std::vector<scene::Mesh> meshes;
    std::vector<render::MeshSurface> kept;
    for (size_t i = 0; i < model.meshes.size() && i < surfaces.size(); ++i) {
        scene::Mesh& m = model.meshes[i];
        const render::MeshSurface& s = surfaces[i];
        const u32 material = m.node >= 0 && size_t(m.node) < from.nodes.size() ? from.nodes[size_t(m.node)].material : ~0u;
        const int group = groups && m.node >= 0 && size_t(m.node) < groups->size() ? (*groups)[size_t(m.node)] : 0;
        const auto [it, first] = joined.try_emplace(Key{material, s.casts_shadows, s.lod_in, s.lod_out, group}, meshes.size());
        if (first || m.primitives.size() != 1 || material == ~0u) {
            if (!first) it->second = meshes.size();
            meshes.push_back(std::move(m)), kept.push_back(s);
            continue;
        }
        scene::Mesh& to = meshes[it->second]; // (kn5_model's meshes are in the model's frame, a primitive each)
        const u32 base = u32(to.vertices.size());
        to.vertices.insert(to.vertices.end(), m.vertices.begin(), m.vertices.end());
        for (const u32 k : m.indices) to.indices.push_back(base + k);
        to.primitives[0].index_count = u32(to.indices.size());
    }
    model.meshes = std::move(meshes), surfaces = std::move(kept);
}

OutsideModel outside_model(const Kn5& level, const Kn5& main, const std::map<std::string, Bytes>* extra, std::vector<std::string>& notes,
                           bool turning, const std::vector<std::string>* lamps) {
    const size_t n = level.nodes.size();
    // What is under the nodes of these names.
    const auto under = [&](auto&& named) {
        std::vector<bool> in(n, false);
        for (size_t i = 0; i < n; ++i) in[i] = named(level.nodes[i].name) || (level.nodes[i].parent >= 0 && in[size_t(level.nodes[i].parent)]);
        return in;
    };
    const bool plain_cabin = level.find("COCKPIT_LR") >= 0 && level.find("COCKPIT_HR") >= 0;
    const bool plain_wheel = plain_cabin && level.find("STEER_LR") >= 0;
    const std::vector<bool> left_out = under([&](const std::string& name) {
        return name.rfind("DAMAGE_GLASS", 0) == 0 || (plain_cabin && name == "COCKPIT_HR") || (plain_wheel && name == "STEER_HR");
    });
    std::vector<bool> take(n, false);
    for (size_t i = 0; i < n; ++i) {
        const Kn5::Node& node = level.nodes[i];
        // The stand-ins are switched off in the first level (the game shows them in place of the others).
        const bool on = node.active || (plain_cabin && (node.name == "COCKPIT_LR" || node.name == "STEER_LR"));
        take[i] = on && !left_out[i] && (node.parent < 0 || take[size_t(node.parent)]);
    }
    Kn5ModelOptions opt;
    opt.take = &take, opt.replace = extra, opt.pictures = &main, opt.texels = false;
    OutsideModel out;
    if (turning) {
        std::vector<int> corner(n, -1);
        static const char* names[4] = {"WHEEL_LF", "WHEEL_RF", "WHEEL_LR", "WHEEL_RR"};
        std::vector<bool> wheels(n, false);
        bool any = false;
        for (int c = 0; c < 4; ++c)
            if (const int root = level.find(names[c]); root >= 0) {
                const std::array<float, 16> w = level.world(root);
                out.wheel_middles[size_t(c)] = {w[12], w[13], w[14]};
                corner[size_t(root)] = c;
            }
        for (size_t i = 0; i < n; ++i) {
            if (corner[i] < 0 && level.nodes[i].parent >= 0) corner[i] = corner[size_t(level.nodes[i].parent)];
            if (corner[i] >= 0 && take[i]) wheels[i] = true, take[i] = false, any = true;
        }
        if (any) {
            Kn5ModelOptions own = opt;
            own.take = &wheels;
            out.wheels = kn5_model(level, own, notes, &out.wheel_surfaces);
            join_meshes(level, out.wheels, out.wheel_surfaces, &corner);
            for (size_t c = 0; c < 4; ++c)
                for (const scene::Mesh& m : out.wheels.meshes)
                    out.wheel_meshes[c].push_back(m.node >= 0 && corner[size_t(m.node)] == int(c));
        }
    }
    out.model = kn5_model(level, opt, notes, &out.surfaces);
    // Each node's lamps, and a group for each set of them (0: none), so a lamp's meshes are joined only with its own.
    std::vector<std::vector<int>> lit(n);
    std::vector<int> group(n, 0);
    if (lamps) {
        std::map<std::vector<int>, int> groups;
        for (size_t i = 0; i < n; ++i) {
            if (level.nodes[i].parent >= 0) lit[i] = lit[size_t(level.nodes[i].parent)];
            for (size_t k = 0; k < lamps->size(); ++k)
                if (level.nodes[i].name == (*lamps)[k] && std::find(lit[i].begin(), lit[i].end(), int(k)) == lit[i].end()) lit[i].push_back(int(k));
            if (!lit[i].empty()) group[i] = groups.try_emplace(lit[i], int(groups.size()) + 1).first->second;
        }
    }
    join_meshes(level, out.model, out.surfaces, lamps ? &group : nullptr);
    if (lamps)
        for (const scene::Mesh& m : out.model.meshes) out.lamps_of.push_back(m.node >= 0 && size_t(m.node) < n ? lit[size_t(m.node)] : std::vector<int>{});
    return out;
}

void CarPictures::dress(scene::Model& model, std::vector<std::string>& notes) {
    for (scene::Texture& t : model.textures) {
        const Bytes* data = nullptr;
        if (skin_)
            if (const auto s = skin_->find(t.name); s != skin_->end()) data = &s->second;
        auto& read = data ? worn_ : own_;
        auto it = read.find(t.name);
        if (it == read.end()) {
            it = read.emplace(t.name, scene::Texture{}).first;
            for (const Kn5::Texture& own : main_.textures) {
                if (data) break;
                std::string low = own.name;
                for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
                if (low == t.name && !own.data.empty()) data = &own.data;
            }
            try {
                if (data) {
                    Picture p = shrink_to(decode_picture(*data), max_);
                    it->second.width = p.width, it->second.height = p.height, it->second.rgba = std::move(p.rgba);
                    bytes_ += size_t(it->second.width) * it->second.height * 4 * 4 / 3;
                }
            } catch (const std::exception& e) {
                notes.push_back("picture " + t.name + ": " + e.what());
            }
            if (it->second.rgba.empty()) it->second.width = it->second.height = 1, it->second.rgba = std::vector<u32>{0xFF808080u}; // (a plain gray)
        }
        t.width = it->second.width, t.height = it->second.height, t.rgba = it->second.rgba;
    }
}

} // namespace openac::ac
