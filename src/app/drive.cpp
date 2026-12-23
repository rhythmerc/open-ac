#include "drive.h"

#include "launched.h"

#include "car_files.h"
#include "car_lod_files.h"
#include "openac/render/shadow_mesh.h"
#include "other_cars.h"
#include "car_shadows.h"

#include "openac/configs/service.h"
#include "openac/sound/car_sound.h"

#include "openac/base/game_folder.h"
#include "openac/base/user_data.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/ambient_shadows.h"
#include "openac/formats/ac/car_lights.h"
#include "openac/formats/ac/driver.h"
#include "openac/formats/ac/instruments.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/picture.h"
#include "openac/formats/ac/track.h"
#include "openac/formats/ac/weather.h"
#include "openac/hud/best_laps.h"
#include "openac/formats/csp/track_params.h"
#include "openac/light/atmosphere.h"
#include "openac/light/cabin.h"
#include "openac/light/day.h"
#include "openac/light/drops.h"
#include "openac/light/headlamps.h"
#include "openac/race/start.h"
#include "openac/render/sky_visibility.h"
#include "openac/render/wet.h"
#include "openac/sim/car_spec.h"
#include "openac/sim/contact.h"
#include "openac/sim/start_place.h"
#include "openac/stream/picture_blocks.h"
#include "openac/stream/track_pack.h"

#include "base/file.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <thread>
#include <functional>
#include <map>
#include <set>
#include <random>
#include <cstdlib>
#include <optional>
#include <filesystem>

namespace gt3r::font_data { // (the engine's UI fonts, embedded: revisited::ui_fonts)
extern const unsigned char kBody[];
extern const std::size_t kBody_size;
} // namespace gt3r::font_data

namespace openac::app {

namespace gr = gt3r::render;

namespace {

constexpr double kGridHold = 5; // s the other cars stand before they go, until there are lights


constexpr float kPi = 3.14159265358979f;

size_t picture_bytes(const gt3r::scene::Model& m) {
    size_t n = 0;
    for (const gt3r::scene::Texture& t : m.textures) n += size_t(t.width) * t.height * 4 * (t.no_mips ? 3 : 4) / 3;
    return n;
}

} // namespace

// The cabin's instruments (data/analog_instruments.ini, digital_instruments.ini).
struct CarGauges {
    std::vector<ac::Needle> needles;
    std::vector<ac::Instrument> instruments;
    std::map<std::string, ac::ReadoutFont> fonts; // the readouts' fonts by name (content/fonts)
    std::vector<ac::CarLamp> lamps;               // data/lights.ini
};


struct Drive::CarPart {
    enum Kind { Wheel, Disc, Suspension, SteeringWheel, Needle, NeedleMax, Lamp, Readout, MirrorCabin, Wiper };
    gt3r::scene::Model model;
    std::vector<render::MeshSurface> surfaces;
    gt3r::scene::Mesh shadow; // as Loaded::shadow
    gr::Vec3 pivot;
    gr::Vec3 axis{0, 0, 1}; // a steering wheel's column, pointing ahead
    int corner = 0;         // 0 LF, 1 RF, 2 LR, 3 RR
    Kind kind = Wheel;
    int gauge = -1;          // a needle's (Loaded::gauges.needles), a lamp's or readout's (gauges.instruments)
    float lamp_from = 0;     // a lamp: lit from this value on
    bool on_wheel = false;   // under the steering wheel (STEER_HR): turns with it
    std::vector<char> shown; // a readout: its glyphs drawn now (one per mesh)
    std::vector<std::vector<int>> readout_first; // a readout's first mesh per layout and place (ac::Readout::first)
    std::vector<std::vector<int>> lamps_of;      // per mesh, the lamps (gauges.lamps) that light it; empty: none
    std::vector<std::array<float, 4>> glow;      // per mesh, their emission (render::ForwardRenderer::Item::glow)
    std::vector<gr::Mat4> wipe;                  // a wiper: its placement in the car at each of kWipeFrames through its cycle
    static constexpr int kWipeFrames = 64;
    // A steering wheel's rim (measured as the car is read: its meshes go to the GPU): its radius (0: not a wheel a hand
    // holds) and its middle along the column from the pivot.
    float rim_radius = 0, rim_along = 0;
};

namespace {

// A steering wheel's rim from its vertices, each as far from the column and along it as it is: the rim is most of the
// far ones (the hub and spokes near, a paddle or a badge a few), so the radius is the 90th of a hundred by distance, and
// its middle along the column the middle of those beyond the 80th.
void measure_rim(Drive::CarPart& p) {
    std::vector<std::pair<float, float>> out_along; // distance from the column, along it
    for (const gt3r::scene::Mesh& m : p.model.meshes) {
        const auto& t = m.transform; // (column-major)
        for (const gt3r::scene::Vertex& v : m.vertices) {
            const gr::Vec3 at{t[0] * v.pos[0] + t[4] * v.pos[1] + t[8] * v.pos[2] + t[12], t[1] * v.pos[0] + t[5] * v.pos[1] + t[9] * v.pos[2] + t[13],
                              t[2] * v.pos[0] + t[6] * v.pos[1] + t[10] * v.pos[2] + t[14]};
            const gr::Vec3 d = at - p.pivot;
            const float along = gr::dot(d, p.axis);
            out_along.push_back({gr::length(d - p.axis * along), along});
        }
    }
    if (out_along.size() < 16) return;
    std::sort(out_along.begin(), out_along.end());
    const float radius = out_along[out_along.size() * 9 / 10].first;
    std::vector<float> along;
    for (size_t i = out_along.size() * 8 / 10; i < out_along.size(); ++i) along.push_back(out_along[i].second);
    std::nth_element(along.begin(), along.begin() + std::ptrdiff_t(along.size() / 2), along.end());
    if (radius < 0.08f || radius > 0.4f) return;
    p.rim_radius = radius, p.rim_along = along[along.size() / 2];
}

} // namespace

struct Drive::Loaded {
    std::string name;
    std::vector<CarPart> parts;
    CarGauges gauges;
    gt3r::scene::Model model;
    std::vector<render::MeshSurface> surfaces;
    gt3r::scene::Mesh shadow; // a car's: render/shadow_mesh.h, for the GPU model
    std::vector<ac::TrackPlace> places;
    std::array<float, 3> position{};
    std::vector<std::string> notes;
    std::string error;
    std::unique_ptr<sim::TrackCollision> collision; // its physical meshes (a track model's)
    std::vector<std::string> cabin_inside; // the names of the meshes under COCKPIT_HR, when a MirrorCabin stands in
    std::vector<std::vector<int>> lamps_of;  // a car's: per mesh of `model`, the lamps (gauges.lamps) that light it
    std::vector<std::array<float, 4>> glow;  // per mesh of `model`, their emission (Item::glow)
    std::vector<light::CspTrack::Lamp> lamps; // a track model's: the CSP config's lights of its meshes
    std::vector<gr::Vec3> headlamps;          // a car's: where its headlamps shine from (light::headlamp_places)
    // A car's ambient shadows (the body's, then the tyres'), an item each, each item showing its own mesh.
    CarShadows shadows;
    size_t shadow_item = 0;
    std::vector<std::unique_ptr<Loaded>> inserted; // a track model's: the models its CSP config inserts beside it
};

namespace {

// A mirror mesh holding several mirrors (pieces not joined: the X-Bow's two in one) split into a mesh each, the first
// in its place and the others after the model's meshes (so the others keep theirs); then each mirror mesh's plane
// (MeshSurface::mirror_*): its triangles' area-weighted middle and normal (facing as its vertices' normals do), its
// sides along the model's up across the plane and the direction across it. The number of mirrors.
int mirror_planes(gt3r::scene::Model& m, std::vector<render::MeshSurface>& surfaces) {
    using gt3r::scene::Mesh;
    const size_t count = std::min(m.meshes.size(), surfaces.size());
    for (size_t i = 0; i < count; ++i) {
        if (!surfaces[i].mirror) continue;
        const Mesh& mesh = m.meshes[i];
        // Its pieces: vertices joined by their triangles and by their places (to the millimetre).
        std::vector<gt3r::u32> root(mesh.vertices.size());
        for (size_t v = 0; v < root.size(); ++v) root[v] = gt3r::u32(v);
        auto find = [&](gt3r::u32 v) {
            while (root[v] != v) v = root[v] = root[root[v]];
            return v;
        };
        auto join = [&](gt3r::u32 a, gt3r::u32 b) { root[find(a)] = find(b); };
        std::map<std::array<long long, 3>, gt3r::u32> at;
        for (size_t v = 0; v < mesh.vertices.size(); ++v) {
            std::array<long long, 3> key{};
            for (int k = 0; k < 3; ++k) key[size_t(k)] = std::llround(double(mesh.vertices[v].pos[k]) * 1000.0);
            if (const auto [it, added] = at.emplace(key, gt3r::u32(v)); !added) join(gt3r::u32(v), it->second);
        }
        for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) join(mesh.indices[t], mesh.indices[t + 1]), join(mesh.indices[t], mesh.indices[t + 2]);
        std::map<gt3r::u32, size_t> piece_of;
        for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) piece_of.emplace(find(mesh.indices[t]), piece_of.size());
        if (piece_of.size() < 2) continue;
        std::vector<Mesh> pieces(piece_of.size());
        std::vector<std::vector<gt3r::u32>> remap(pieces.size(), std::vector<gt3r::u32>(mesh.vertices.size(), ~0u));
        for (Mesh& piece : pieces) piece.name = mesh.name, piece.lod = mesh.lod, piece.node = mesh.node, piece.transform = mesh.transform;
        for (const gt3r::scene::Primitive& pr : mesh.primitives) {
            std::vector<gt3r::u32> first(pieces.size());
            for (size_t k = 0; k < pieces.size(); ++k) first[k] = gt3r::u32(pieces[k].indices.size());
            for (gt3r::u32 t = pr.first_index; t + 2 < pr.first_index + pr.index_count && t + 2 < mesh.indices.size(); t += 3) {
                const size_t k = piece_of[find(mesh.indices[t])];
                for (int c = 0; c < 3; ++c) {
                    const gt3r::u32 v = mesh.indices[t + gt3r::u32(c)];
                    if (remap[k][v] == ~0u) remap[k][v] = gt3r::u32(pieces[k].vertices.size()), pieces[k].vertices.push_back(mesh.vertices[v]);
                    pieces[k].indices.push_back(remap[k][v]);
                }
            }
            for (size_t k = 0; k < pieces.size(); ++k)
                if (pieces[k].indices.size() > first[k]) {
                    gt3r::scene::Primitive own = pr;
                    own.first_index = first[k], own.index_count = gt3r::u32(pieces[k].indices.size()) - first[k];
                    pieces[k].primitives.push_back(own);
                }
        }
        const render::MeshSurface surface = surfaces[i];
        m.meshes[i] = std::move(pieces[0]);
        for (size_t k = 1; k < pieces.size(); ++k) m.meshes.push_back(std::move(pieces[k])), surfaces.push_back(surface);
    }
    int mirrors = 0;
    for (size_t i = 0; i < m.meshes.size() && i < surfaces.size(); ++i) {
        render::MeshSurface& s = surfaces[i];
        if (!s.mirror) continue;
        const Mesh& mesh = m.meshes[i];
        auto pos = [&](gt3r::u32 v) { return gr::Vec3{mesh.vertices[v].pos[0], mesh.vertices[v].pos[1], mesh.vertices[v].pos[2]}; };
        gr::Vec3 normal{0, 0, 0}, middle{0, 0, 0}, normals{0, 0, 0};
        float area = 0;
        for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
            const gr::Vec3 a = pos(mesh.indices[t]), b = pos(mesh.indices[t + 1]), c = pos(mesh.indices[t + 2]);
            const gr::Vec3 cr = gr::cross(b - a, c - a);
            const float x = gr::length(cr) * 0.5f;
            normal = normal + cr, middle = middle + (a + b + c) * (x / 3.0f), area += x;
        }
        for (const gt3r::scene::Vertex& v : mesh.vertices) normals = normals + gr::Vec3{v.normal[0], v.normal[1], v.normal[2]};
        if (area <= 0 || gr::length(normal) <= 0) continue;
        gr::Vec3 n = gr::normalize(normal);
        if (gr::dot(n, normals) < 0) n = -n;
        middle = middle * (1.0f / area);
        gr::Vec3 up = gr::Vec3{0, 1, 0} - n * n.y;
        if (gr::length(up) < 0.1f) up = gr::Vec3{0, 0, 1} - n * n.z;
        up = gr::normalize(up);
        const gr::Vec3 right = gr::cross(up, n);
        float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
        for (const gt3r::scene::Vertex& v : mesh.vertices) {
            const gr::Vec3 d = gr::Vec3{v.pos[0], v.pos[1], v.pos[2]} - middle;
            const float x = gr::dot(d, right), y = gr::dot(d, up);
            lo[0] = std::min(lo[0], x), hi[0] = std::max(hi[0], x), lo[1] = std::min(lo[1], y), hi[1] = std::max(hi[1], y);
        }
        const gr::Vec3 centre = middle + right * (0.5f * (lo[0] + hi[0])) + up * (0.5f * (lo[1] + hi[1]));
        const gr::Vec3 vs[4] = {centre, n, right, up};
        float* out[4] = {s.mirror_centre, s.mirror_normal, s.mirror_right, s.mirror_up};
        for (int k = 0; k < 4; ++k) out[k][0] = vs[k].x, out[k][1] = vs[k].y, out[k][2] = vs[k].z;
        s.mirror_half_w = 0.5f * (hi[0] - lo[0]), s.mirror_half_h = 0.5f * (hi[1] - lo[1]);
        ++mirrors;
    }
    return mirrors;
}

std::string lower_name(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The pictures a track's CSP config gives its materials from files beside it (CspTrack::picture).
std::function<std::optional<ac::Picture>(const std::string&)> csp_pictures(const light::CspTrack& csp) {
    return [&csp](const std::string& name) -> std::optional<ac::Picture> {
        if (const std::shared_ptr<const gt3r::Bytes> b = csp.picture(name)) try {
                return ac::decode_picture(*b);
            } catch (const std::exception&) {
            }
        return std::nullopt;
    };
}

// A model a CSP config inserts beside a track's model (docs/CSP_CONFIGS.md), placed as that model is, with the pictures
// it lacks taken from it (`more`). Drawn only: nothing of it is physical, so a drive's physics is the same with the
// "CSP configs" switch on or off.
std::unique_ptr<Drive::Loaded> load_insert(const std::string& path, std::array<float, 3> position,
                                           std::function<std::optional<ac::Picture>(const std::string&)> more, int max_picture,
                                           const light::CspTrack& csp) {
    auto l = std::make_unique<Drive::Loaded>();
    l->name = base_name(path) + " (CSP config)";
    l->position = position;
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) {
        l->error = "cannot be read";
        return l;
    }
    try {
        const ac::Kn5 kn5 = ac::Kn5::parse(*bytes);
        ac::Kn5ModelOptions opt;
        opt.max_picture = max_picture;
        opt.more_pictures = std::move(more);
        l->model = ac::kn5_model(kn5, opt, l->notes, &l->surfaces);
        csp.mark(kn5, l->model, l->surfaces), l->lamps = csp.lamps_of(kn5);
    } catch (const std::exception& e) {
        l->error = e.what();
    }
    return l;
}

// The pictures of a track's pack by lower-case name (its file, else a prepared form's first level): an inserted
// model's from its track's.
std::function<std::optional<ac::Picture>(const std::string&)> pack_pictures(const stream::TrackPack& pack) {
    return [&pack](const std::string& name) -> std::optional<ac::Picture> {
        for (size_t i = 0; i < pack.pictures().size(); ++i) {
            const stream::TrackPack::Picture& p = pack.pictures()[i];
            if (p.name != name) continue;
            try {
                if (p.size > 0) return ac::decode_picture(pack.read_picture(i));
                for (const stream::TrackPack::Form& f : p.forms)
                    if (f.kind == stream::TrackPack::Form::Astc4x4 && f.levels > 0) {
                        const gt3r::Bytes b = pack.read_form(f);
                        return stream::astc_picture(b.data(), b.size(), f.width, f.height);
                    }
            } catch (const std::exception&) {
            }
            return std::nullopt;
        }
        return std::nullopt;
    };
}

std::unique_ptr<Drive::Loaded> load_kn5(const std::string& path, std::array<float, 3> position, const std::map<std::string, gt3r::Bytes>* replace,
                                        const std::vector<sim::Surface>* surfaces, bool car_parts, int max_picture,
                                        CarGauges gauges, const light::CspTrack* csp,
                                        std::vector<std::pair<light::CspTrack::Insert, bool>> inserts, bool wipers, bool lighter = false) {
    auto l = std::make_unique<Drive::Loaded>();
    l->name = base_name(path);
    l->position = position;
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) {
        l->error = "cannot be read";
        return l;
    }
    try {
        ac::Kn5 kn5 = ac::Kn5::parse(*bytes); // (CSP's config may change its materials: CspTrack::prepare)
        if (lighter)
            if (auto light = light_model(path); light && light->materials.size() == kn5.materials.size()) {
                const auto count = [](const ac::Kn5& m) {
                    size_t n = 0;
                    for (const ac::Kn5::Node& node : m.nodes) n += node.indices.size() / 3;
                    return n;
                };
                l->notes.push_back("the car's lighter model: " + std::to_string(count(*light)) + " triangles of " + std::to_string(count(kn5)));
                kn5.nodes = std::move(light->nodes);
            }
        l->places = ac::track_places(kn5);
        ac::Kn5ModelOptions opt;
        opt.max_picture = max_picture;
        opt.replace = replace;
        if (csp) opt.more_pictures = csp_pictures(*csp);
        std::vector<bool> body = ac::active_nodes(kn5);
        // A track's places (AC_START_n, AC_PIT_n, ...) carry marker meshes: left out with whatever is under them.
        std::vector<bool> marker(kn5.nodes.size(), false);
        for (size_t i = 0; i < kn5.nodes.size(); ++i) {
            marker[i] = kn5.nodes[i].name.rfind("AC_", 0) == 0 || (kn5.nodes[i].parent >= 0 && marker[size_t(kn5.nodes[i].parent)]);
            if (marker[i]) body[i] = false;
        }
        if (car_parts) {
            // A car's broken glass (DAMAGE_GLASS_CENTER_1, _FRONT_, _REAR_, _LEFT_, _RIGHT_ and what is under them),
            // shown in place of the glass once it breaks: no damage breaks it, so it is left out.
            std::vector<bool> broken(kn5.nodes.size(), false);
            for (size_t i = 0; i < kn5.nodes.size(); ++i) {
                broken[i] = kn5.nodes[i].name.rfind("DAMAGE_GLASS", 0) == 0 || (kn5.nodes[i].parent >= 0 && broken[size_t(kn5.nodes[i].parent)]);
                if (broken[i]) body[i] = false;
            }
            using Part = Drive::CarPart;
            auto split = [&](int root, Part::Kind kind, int corner) -> Part* {
                std::vector<bool> take(kn5.nodes.size(), false), in(kn5.nodes.size(), false);
                for (size_t i = size_t(root); i < kn5.nodes.size(); ++i) {
                    in[i] = int(i) == root || (kn5.nodes[i].parent >= 0 && in[size_t(kn5.nodes[i].parent)]);
                    take[i] = in[i] && body[i];
                    if (in[i]) body[i] = false;
                }
                if (std::find(take.begin(), take.end(), true) == take.end()) return nullptr; // inactive (a lower detail level's)
                ac::Kn5ModelOptions part_opt = opt;
                part_opt.take = &take;
                Part p;
                p.model = ac::kn5_model(kn5, part_opt, l->notes, &p.surfaces);
                const std::array<float, 16> w = kn5.world(root);
                p.pivot = {w[12], w[13], w[14]};
                p.axis = gr::normalize({w[8], w[9], w[10]}); // row vectors: the node's z axis is row 2
                if (p.axis.z < 0) p.axis = -p.axis;
                p.corner = corner;
                p.kind = kind;
                l->parts.push_back(std::move(p));
                return &l->parts.back();
            };
            // The instruments first (some sit on the steering wheel, which takes what is left under it).
            const int steer = kn5.find("STEER_HR");
            auto on_wheel = [&](int node) {
                for (int n = node; n >= 0; n = kn5.nodes[size_t(n)].parent)
                    if (n == steer) return true;
                return false;
            };
            auto named = [&](const std::string& name) {
                std::vector<int> out;
                for (size_t i = 0; i < kn5.nodes.size(); ++i)
                    if (!name.empty() && kn5.nodes[i].name == name) out.push_back(int(i));
                return out;
            };
            l->gauges = std::move(gauges);
            for (size_t g = 0; g < l->gauges.needles.size(); ++g) {
                const ac::Needle& n = l->gauges.needles[g];
                for (const auto& [name, kind] : {std::pair{n.node, Part::Needle}, std::pair{n.max_node, Part::NeedleMax}})
                    for (const int root : named(name))
                        if (Part* p = split(root, kind, 0)) {
                            const std::array<float, 16> w = kn5.world(root);
                            p->axis = gr::normalize({w[8], w[9], w[10]}); // its z, as the model has it
                            p->gauge = int(g), p->on_wheel = on_wheel(root);
                        }
            }
            for (size_t g = 0; g < l->gauges.instruments.size(); ++g) {
                const ac::Instrument& in = l->gauges.instruments[g];
                for (const auto& [name, from] : in.lamps)
                    for (const int root : named(name))
                        if (Part* p = split(root, Part::Lamp, 0)) {
                            p->gauge = int(g), p->lamp_from = from, p->on_wheel = on_wheel(root);
                            if (!in.led) continue;
                            // An LED: its own emissive and diffuse.
                            for (gt3r::scene::Mesh& mesh : p->model.meshes)
                                for (gt3r::scene::Primitive& pr : mesh.primitives)
                                    for (size_t k = 0; k < 3; ++k) {
                                        pr.material.emission[k] = in.emissive[k];
                                        if (in.diffuse >= 0) pr.material.diffuse[k] = in.diffuse;
                                    }
                        }
                if (in.layouts.empty()) continue;
                const int parent = kn5.find(in.parent);
                if (parent < 0) {
                    l->notes.push_back("instrument " + in.name + ": no node " + in.parent + " to write on");
                    continue;
                }
                // On the node's face: its x-y plane, read from its -z side, the text along its -x.
                const std::array<float, 16> w = kn5.world(parent);
                std::array<float, 3> origin{}, right{}, up{};
                for (size_t k = 0; k < 3; ++k) {
                    origin[k] = w[12 + k] + in.position[0] * w[k] + in.position[1] * w[4 + k] + in.position[2] * w[8 + k];
                    right[k] = -w[k], up[k] = w[4 + k];
                }
                const gr::Vec3 r = gr::normalize({right[0], right[1], right[2]}), u = gr::normalize({up[0], up[1], up[2]});
                const auto font = l->gauges.fonts.find(in.font);
                ac::Readout readout = ac::readout_model(in, font != l->gauges.fonts.end() ? font->second : l->gauges.fonts[""], origin,
                                                        {r.x, r.y, r.z}, {u.x, u.y, u.z});
                if (readout.model.meshes.empty()) continue;
                Part p;
                p.model = std::move(readout.model);
                p.readout_first = std::move(readout.first);
                p.kind = Part::Readout, p.gauge = int(g), p.on_wheel = on_wheel(parent);
                p.shown.assign(p.model.meshes.size(), 0);
                l->parts.push_back(std::move(p));
            }
            static const char* corners[4] = {"LF", "RF", "LR", "RR"};
            for (int c = 0; c < 4; ++c) {
                const std::pair<const char*, Part::Kind> kinds[] = {{"WHEEL_", Part::Wheel}, {"DISC_", Part::Disc}, {"SUSP_", Part::Suspension}};
                for (const auto& [prefix, kind] : kinds)
                    if (const int root = kn5.find(std::string(prefix) + corners[c]); root >= 0) split(root, kind, c);
            }
            for (const char* name : {"STEER_HR", "STEER_LR"})
                if (const int root = kn5.find(name); root >= 0)
                    if (Part* p = split(root, Part::SteeringWheel, 0)) measure_rim(*p);
            // The wipers (docs/RAIN.md "The windscreen"): the nodes the car's animations/car_wiper.ksanim moves through
            // its cycle (a file may hold the whole car still: only those whose matrix changes), each a part, the deepest
            // first (an arm's blade turns on it); each frame's placement in the car (its world as the frame has it, the
            // animated matrices standing in for the nodes' own, after its world at rest undone). Only with `wipers` (the
            // look's rain on): split off, a few pixels of the picture differ from AC's (tools/baseline.py; not yet traced).
            const std::filesystem::path wiper_file = std::filesystem::path(path).parent_path() / "animations" / "car_wiper.ksanim";
            if (const auto anim = wipers ? gt3r::read_host_file(wiper_file.string()) : std::nullopt) {
                try {
                    constexpr int kFrames = Part::kWipeFrames;
                    std::vector<std::map<std::string, std::array<float, 16>>> frames(kFrames);
                    for (int f = 0; f < kFrames; ++f) frames[size_t(f)] = ac::ksanim_frame(*anim, double(f) / kFrames);
                    std::vector<std::pair<int, int>> moved; // depth, node
                    for (const auto& [name, first] : frames[0]) {
                        bool moves = false;
                        for (int f = 1; f < kFrames && !moves; ++f) {
                            const auto it = frames[size_t(f)].find(name);
                            if (it == frames[size_t(f)].end()) continue;
                            for (size_t k = 0; k < 16; ++k) moves = moves || std::fabs(it->second[k] - first[k]) > 1e-4f;
                        }
                        const int node = moves ? kn5.find(name) : -1;
                        if (node < 0) continue;
                        int depth = 0;
                        for (int n = node; n >= 0; n = kn5.nodes[size_t(n)].parent) ++depth;
                        moved.push_back({depth, node});
                    }
                    std::sort(moved.begin(), moved.end(), [](auto& a, auto& b) { return a.first > b.first; });
                    for (const auto& [depth, node] : moved) {
                        Part* p = split(node, Part::Wiper, 0);
                        if (!p) continue;
                        const gr::Mat4 rest_inverse = gr::inverse(gr::Mat4::from(kn5.world(node)));
                        for (int f = 0; f < kFrames; ++f) {
                            gr::Mat4 w; // (column vectors: the root's matrix first)
                            std::vector<int> chain;
                            for (int n = node; n >= 0; n = kn5.nodes[size_t(n)].parent) chain.push_back(n);
                            for (auto n = chain.rbegin(); n != chain.rend(); ++n) {
                                const ac::Kn5::Node& kn = kn5.nodes[size_t(*n)];
                                const auto it = frames[size_t(f)].find(kn.name);
                                w = w * gr::Mat4::from(it != frames[size_t(f)].end() ? it->second : kn.matrix);
                            }
                            p->wipe.push_back(w * rest_inverse);
                        }
                    }
                } catch (const std::exception& e) {
                    l->notes.push_back(std::string("wipers: ") + e.what());
                }
            }
            // The cabin as seen from outside (COCKPIT_LR, switched off in the nearest level): the mirrors' own
            // reflections show it in place of the cabin seen from inside (COCKPIT_HR), far heavier.
            const int lr = kn5.find("COCKPIT_LR"), hr = kn5.find("COCKPIT_HR");
            if (lr >= 0 && hr >= 0 && !kn5.nodes[size_t(lr)].active) {
                std::vector<bool> take(kn5.nodes.size(), false), inside(kn5.nodes.size(), false);
                for (size_t i = size_t(lr); i < kn5.nodes.size(); ++i)
                    take[i] = int(i) == lr || (kn5.nodes[i].parent >= 0 && take[size_t(kn5.nodes[i].parent)] && kn5.nodes[i].active && !broken[i]);
                ac::Kn5ModelOptions part_opt = opt;
                part_opt.take = &take;
                Part p;
                p.model = ac::kn5_model(kn5, part_opt, l->notes, &p.surfaces);
                p.kind = Part::MirrorCabin;
                if (!p.model.meshes.empty()) {
                    l->parts.push_back(std::move(p));
                    for (size_t i = size_t(hr); i < kn5.nodes.size(); ++i) {
                        inside[i] = int(i) == hr || (kn5.nodes[i].parent >= 0 && inside[size_t(kn5.nodes[i].parent)]);
                        if (inside[i] && kn5.nodes[i].kind != ac::Kn5::Node::Transform) l->cabin_inside.push_back(kn5.nodes[i].name);
                    }
                }
            }
        }
        if (csp) // (CSP's model replacements and scene changes: what they hide)
            if (const std::vector<bool> hid = csp->prepare(kn5, l->name); !hid.empty()) {
                size_t n = 0;
                for (size_t i = 0; i < hid.size(); ++i)
                    if (hid[i] && body[i]) body[i] = false, ++n;
                l->notes.push_back("CSP config: " + std::to_string(n) + " nodes hidden");
            }
        opt.take = &body;
        l->model = ac::kn5_model(kn5, opt, l->notes, &l->surfaces);
        if (csp) csp->mark(kn5, l->model, l->surfaces), l->lamps = csp->lamps_of(kn5);
        // The models its CSP config inserts, with its pictures (read here: the model is parsed once): those that go in
        // beside a node of it, and those that name none when it is the first model they go with (the bool).
        for (const auto& [in, first] : inserts) {
            if (in.after.empty() ? !first : kn5.find(in.after) < 0) continue;
            l->inserted.push_back(load_insert(
                in.path, position,
                [&kn5](const std::string& name) -> std::optional<ac::Picture> {
                    for (const ac::Kn5::Texture& t : kn5.textures)
                        if (!t.data.empty() && lower_name(t.name) == name) try {
                                return ac::decode_picture(t.data);
                            } catch (const std::exception&) {
                                return std::nullopt;
                            }
                    return std::nullopt;
                },
                max_picture, *csp));
        }
        // The lamps' meshes: their node's, or the meshes under it (the body's and the parts' alike).
        if (!l->gauges.lamps.empty()) {
            std::vector<std::vector<int>> lit(kn5.nodes.size());
            std::vector<bool> found(l->gauges.lamps.size(), false);
            for (size_t i = 0; i < kn5.nodes.size(); ++i) {
                if (kn5.nodes[i].parent >= 0) lit[i] = lit[size_t(kn5.nodes[i].parent)];
                for (size_t k = 0; k < l->gauges.lamps.size(); ++k)
                    if (kn5.nodes[i].name == l->gauges.lamps[k].node) lit[i].push_back(int(k)), found[k] = true;
            }
            for (size_t k = 0; k < found.size(); ++k)
                if (!found[k]) l->notes.push_back("lights.ini: no node " + l->gauges.lamps[k].node);
            auto of = [&](const gt3r::scene::Model& m, std::vector<std::vector<int>>& out) {
                bool any = false;
                out.assign(m.meshes.size(), {});
                for (size_t k = 0; k < m.meshes.size(); ++k)
                    if (const int n = m.meshes[k].node; n >= 0 && size_t(n) < lit.size()) out[k] = lit[size_t(n)], any = any || !out[k].empty();
                if (!any) out.clear();
            };
            of(l->model, l->lamps_of);
            for (Drive::CarPart& p : l->parts) of(p.model, p.lamps_of);
        }
        if (car_parts) { // what casts for them while the shadows are light: the last, their meshes as they stay
            l->shadow = render::shadow_mesh(l->model, l->surfaces, render::kShadowMeshMoves);
            for (Drive::CarPart& p : l->parts)
                if (p.kind != Drive::CarPart::Readout && p.kind != Drive::CarPart::MirrorCabin)
                    p.shadow = render::shadow_mesh(p.model, p.surfaces, render::kShadowMeshMoves);
        }
        if (surfaces) {
            l->collision = std::make_unique<sim::TrackCollision>(*surfaces);
            std::vector<std::string> unnamed;
            l->collision->add_model(kn5, {position[0], position[1], position[2]}, unnamed);
            if (!unnamed.empty())
                l->notes.push_back(std::to_string(unnamed.size()) + " meshes start with digits but name no surface, e.g. " + unnamed.front());
        }
    } catch (const std::exception& e) {
        l->error = e.what();
    }
    return l;
}

// A cell of a track's pack (docs/STREAMING.md), placed at its model's `position`: its pieces drawn as the model's own
// meshes are, each measuring its draw distances from the middle of the mesh it was cut from, and its physical pieces.
std::unique_ptr<Drive::Loaded> load_cell(const stream::TrackPack& pack, size_t cell, std::array<float, 3> position,
                                         const std::vector<sim::Surface>& surfaces, int max_picture, const light::CspTrack* csp) {
    auto l = std::make_unique<Drive::Loaded>();
    const stream::TrackPack::Cell& c = pack.cells()[cell];
    l->name = pack.sources()[c.source].file + (c.whole ? " (whole)" : " cell " + std::to_string(c.x) + "," + std::to_string(c.z));
    l->position = position;
    try {
        stream::TrackPack::CellModel cm = pack.read_cell(cell, true);
        ac::Kn5ModelOptions opt;
        opt.max_picture = max_picture;
        if (csp) opt.more_pictures = csp_pictures(*csp);
        std::vector<bool> take; // (CSP's model replacements: what they hide)
        if (csp)
            if (const std::vector<bool> hid = csp->prepare(cm.model, pack.sources()[c.source].file); !hid.empty()) {
                take = ac::active_nodes(cm.model);
                for (size_t i = 0; i < hid.size() && i < take.size(); ++i) take[i] = take[i] && !hid[i];
                opt.take = &take;
            }
        l->model = ac::kn5_model(cm.model, opt, l->notes, &l->surfaces);
        if (csp) csp->mark(cm.model, l->model, l->surfaces), l->lamps = csp->lamps_of(cm.model);
        // On the ground for the lights on the ground (MeshSurface::ground_lit): most of a few normals spread over it facing
        // up, within 45 degrees (a piece has no physical ground at hand here).
        for (size_t i = 0; i < l->model.meshes.size() && i < l->surfaces.size(); ++i) {
            const gt3r::scene::Mesh& mesh = l->model.meshes[i];
            if (mesh.vertices.empty()) continue;
            const auto& m = mesh.transform; // column-major
            const size_t step = std::max<size_t>(1, mesh.vertices.size() / 24);
            int tried = 0, up = 0;
            for (size_t k = 0; k < mesh.vertices.size(); k += step, ++tried) {
                const float* n = mesh.vertices[k].normal;
                up += m[1] * n[0] + m[5] * n[1] + m[9] * n[2] > 0.7f;
            }
            l->surfaces[i].ground_lit = up * 5 >= tried * 3;
        }
        for (size_t i = 0; i < l->model.meshes.size() && i < l->surfaces.size(); ++i)
            if (const int node = l->model.meshes[i].node; node >= 0 && size_t(node) < cm.middles.size()) {
                render::MeshSurface& s = l->surfaces[i];
                s.lod_from = false; // (each piece's draw distance from its own middle: stream::CellChoice::mesh_middles)
                for (size_t k = 0; k < 3; ++k) s.lod_middle[k] = cm.middles[size_t(node)][k];
                if (size_t(node) < cm.meshes.size()) s.order = (cm.meshes[size_t(node)] & 0x7fffffffu) + 1;
            }
        if (c.physical > 0) {
            l->collision = std::make_unique<sim::TrackCollision>(surfaces);
            std::vector<std::string> unnamed;
            l->collision->add_model(cm.model, {position[0], position[1], position[2]}, unnamed, &cm.meshes);
        }
    } catch (const std::exception& e) {
        l->error = e.what();
    }
    return l;
}

} // namespace

Drive::~Drive() {
    keep_race(true);
    for (Remote& r : remotes_)
        if (r.coming.valid()) r.coming.wait(); // (it may be making a sound on our mixer)
    release_gpu();
}

bool Drive::start_sound() {
    if (!start_sound_offline()) return false;
    if (!output_) {
        output_ = sound::AudioOutput::open(*mixer_);
        if (output_ && sound_paused_) output_->pause(true);
    }
    return output_ != nullptr;
}

bool Drive::start_sound_offline() {
    if (!sim_ || car_folder_.empty()) return false;
    if (!mixer_) mixer_ = std::make_unique<sound::Mixer>(48000);
    if (!sound_) sound_ = sound::CarSound::load(car_folder_, *mixer_, game_folder_);
    // The other cars': each kind's read once, its recordings shared by every car of it.
    if (sound_ && field_ && others_ && field_sounds_.empty()) {
        const Uint64 t0 = SDL_GetTicksNS();
        std::map<std::string, std::unique_ptr<sound::CarSound>> kinds;
        for (size_t i = 0; i < field_cars_.size(); ++i) {
            const std::string& folder = others_->folder(field_cars_[i]);
            auto it = kinds.find(folder);
            if (it == kinds.end()) it = kinds.emplace(folder, sound::CarSound::load(folder, *mixer_, game_folder_, true)).first;
            field_sounds_.push_back(it->second ? it->second->copy() : nullptr);
        }
        field_heard_.assign(field_sounds_.size(), 0);
        std::printf("sound of other cars: %zu kinds read in %.1f s\n", kinds.size(), double(SDL_GetTicksNS() - t0) * 1e-9);
    }
    // The traffic's likewise, a copy each slot.
    if (sound_ && traffic_cars_ && traffic_sounds_.empty()) {
        std::map<std::string, std::unique_ptr<sound::CarSound>> kinds;
        for (size_t i = 0; i < traffic_cars_->size(); ++i) {
            const std::string& folder = traffic_cars_->folder(i);
            auto it = kinds.find(folder);
            if (it == kinds.end()) it = kinds.emplace(folder, sound::CarSound::load(folder, *mixer_, game_folder_, true)).first;
            traffic_sounds_.push_back(it->second ? it->second->copy() : nullptr);
        }
        traffic_heard_.assign(traffic_sounds_.size(), 0), traffic_gear_.assign(traffic_sounds_.size(), 1);
    }
    // The other players' likewise.
    if (sound_) {
        std::map<std::string, std::unique_ptr<sound::CarSound>> kinds;
        for (Remote& r : remotes_) {
            if (!r.cars || r.sound) continue;
            const std::string& folder = r.cars->folder(0);
            auto it = kinds.find(folder);
            if (it == kinds.end()) it = kinds.emplace(folder, sound::CarSound::load(folder, *mixer_, game_folder_, true)).first;
            r.sound = it->second ? it->second->copy() : nullptr;
        }
    }
    return sound_ != nullptr;
}

void Drive::trace_sound(std::FILE* f) {
    if (sound_) sound_->trace = f;
    for (auto& s : field_sounds_)
        if (s) s->trace = f; // (their events by the same names)
    for (auto& s : traffic_sounds_)
        if (s) s->trace = f;
}

std::string Drive::sound_report() const { return sound_ ? sound_->report() : std::string(); }

void Drive::mix_sound(float* out, size_t frames) {
    if (mixer_) mixer_->mix(out, frames);
    else std::fill(out, out + 2 * frames, 0.0f);
}

void Drive::pause_sound(bool paused) {
    if (paused == sound_paused_) return;
    sound_paused_ = paused;
    if (output_) output_->pause(paused);
    sound_clock_set_ = false; // (the pause is not the sound's time)
}

void Drive::stop_sound() {
    if (sound_) std::printf("sound: started %s\n", sound_->report().c_str());
    field_sounds_.clear(), field_heard_.clear();
    traffic_sounds_.clear(), traffic_heard_.clear(), traffic_gear_.clear();
    for (Remote& r : remotes_) r.sound.reset(), r.heard = false;
    if (rain_sound_coming_.valid()) rain_sound_coming_.wait();
    rain_sound_coming_ = {};
    rain_sound_.reset();
    if (wiper_sound_coming_.valid()) wiper_sound_coming_.wait();
    wiper_sound_coming_ = {};
    wiper_sound_.reset();
    if (thunder_coming_.valid()) thunder_coming_.wait();
    thunder_coming_ = {};
    thunder_.reset();
    sound_.reset();
    output_.reset(), sound_paused_ = false;
}

size_t Drive::sound_left_over() {
    stop_sound();
    std::vector<float> block(2 * 4800);
    for (int i = 0; i < 3000 && mixer_ && mixer_->voices() > 0; ++i) mix_sound(block.data(), block.size() / 2);
    return mixer_ ? mixer_->voices() : 0;
}

namespace {

// A car's state as its sounds take it: its pedals, the way it faces, and the ground's surfaces under it (none: no surface
// sounds).
sound::CarSoundState sound_state(const sim::CarSim& sim, double throttle, double brake, const gr::Vec3& forward, const sim::Ground* ground) {
    const sim::CarState& s = sim.state();
    auto v = [](const sim::V3& p) { return gr::Vec3{float(p.x), float(p.y), float(p.z)}; };
    sound::CarSoundState st;
    st.rpm = s.rpm();
    st.throttle = throttle, st.brake = brake;
    st.gear = s.gear, st.boost = s.boost;
    st.speed_kmh = sim.speed() * 3.6;
    st.velocity = v(s.velocity);
    // The driven wheels' rims: the faster axle's (either may be the driven one).
    const sim::CarSpec& spec = sim.spec();
    const double front = (std::fabs(s.wheels[0].omega) + std::fabs(s.wheels[1].omega)) / 2 * spec.front.tyre.radius;
    const double rear = (std::fabs(s.wheels[2].omega) + std::fabs(s.wheels[3].omega)) / 2 * spec.rear.tyre.radius;
    st.drivetrain_kmh = std::max(front, rear) * 3.6;
    st.center = v(s.position);
    st.front_axle = (v(s.wheels[0].hub) + v(s.wheels[1].hub)) * 0.5f;
    st.rear_axle = (v(s.wheels[2].hub) + v(s.wheels[3].hub)) * 0.5f;
    st.forward = forward;
    st.limiter_rpm = spec.limiter_rpm;
    // Each wheel: its share of the car's weight at rest from the weight's split between the axles.
    const double weight = spec.mass * 9.81;
    for (size_t i = 0; i < 4; ++i) {
        const sim::WheelState& w = s.wheels[i];
        const bool front = i < 2;
        const sim::AxleSpec& axle = front ? spec.front : spec.rear;
        sound::WheelSoundState& o = st.wheels[i];
        o.hub = v(w.hub), o.contact = w.contact;
        o.load_share = w.load / std::max(weight * (front ? spec.cg_front : 1 - spec.cg_front) / 2, 1.0);
        o.slip_ratio = w.slip_ratio, o.slip_angle = w.slip_angle * 180 / kPi;
        o.peak_angle = axle.tyre.friction_limit_angle;
        o.rolling_kmh = std::fabs(w.omega) * axle.tyre.radius * 3.6;
        o.surface = ground && w.contact && w.surface >= 0 ? ground->surface(w.surface).sound : std::string();
        st.suspension_speed = std::max(st.suspension_speed, std::fabs(w.travel_speed));
    }
    st.body_touching = s.ground_touching, st.body_point = v(s.body_point), st.body_slide_kmh = s.body_slide * 3.6;
    st.car_touching = s.car_touching, st.car_point = v(s.car_point), st.car_slide_kmh = s.car_slide * 3.6;
    return st;
}

} // namespace

void Drive::update_sound(const sound::Listener& listener, bool inside, double given_dt) {
    if (!sound_ || !sim_ || sound_paused_) return;
    // Real time since the last call (the sound runs at the listener's pace, whatever the physics did).
    const auto now = std::chrono::steady_clock::now();
    const double dt = given_dt >= 0 ? given_dt : sound_clock_set_ ? std::chrono::duration<double>(now - sound_clock_).count() : 0.0;
    sound_clock_ = now, sound_clock_set_ = true;
    if (mixer_) mixer_->set_level((1 - fade_) * (1 - opening_)); // (it fades with the picture)
    auto v = [](const sim::V3& p) { return gr::Vec3{float(p.x), float(p.y), float(p.z)}; };
    sound::CarSoundState st = sound_state(*sim_, throttle_, brake_, gr::normalize(car_at_.transform_point({0, 0, 1}) - car_at_.transform_point({0, 0, 0})),
                                          road());
    st.horn = horn_;
    st.impact_kmh = sound_hit_.speed * 3.6, st.impact_angle = sound_hit_.angle, st.impact_point = v(sound_hit_.point);
    st.impact_by_car = sound_hit_.car;
    sound_hit_ = {};
    st.inside = inside;
    sound_->update(st, listener, std::min(dt, 0.25));
    // The rain's: its loops made on a thread the first time it rains, then heard as hard as it rains.
    if (rain_options_.sound && !rain_sound_ && !rain_sound_coming_.valid() && (rain_.intensity > 0 || rain_.wetness > 0)) {
        sound::Mixer* mixer = mixer_.get(); // (the loops made; no voice played until update)
        rain_sound_coming_ = std::async(std::launch::async, [mixer] { return std::make_unique<sound::RainSound>(*mixer); });
    }
    if (rain_sound_coming_.valid() && rain_sound_coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) rain_sound_ = rain_sound_coming_.get();
    // The rain's and the wipers' heard from the head as it turns (off: as it faces ahead in the car).
    sound::Listener rain_ear = listener;
    if (!rain_options_.sound_spatial) {
        const gr::Vec3 o = car_at_.transform_point({0, 0, 0});
        rain_ear.right = gr::normalize(car_at_.transform_point({-1, 0, 0}) - o), rain_ear.forward = gr::normalize(car_at_.transform_point({0, 0, 1}) - o);
    }
    if (rain_sound_) {
        sound::RainHeard h;
        if (rain_options_.sound) h.intensity = rain_.intensity, h.wetness = rain_.wetness, h.water = rain_.water;
        h.speed = float(sim_->speed()), h.inside = inside;
        // The car's roof and glass where they are on it, the glass by the drops the rain brings onto each as the car
        // moves, the spray at each side's wheels.
        h.ear = rain_ear;
        const sim::CarState& s = sim_->state();
        const sim::M3 body = s.rotation.matrix(); // (its columns the car's axes in the world)
        const gr::Vec3 velocity{float(sim::dot(body.column(0), s.velocity)), float(sim::dot(body.column(1), s.velocity)),
                                float(sim::dot(body.column(2), s.velocity))};
        sound::place_cabin(h, rain_cabin_, car_at_, velocity);
        for (int k = 0; k < 2; ++k) h.wheels[k] = (v(s.wheels[size_t(k)].hub) + v(s.wheels[size_t(k + 2)].hub)) * 0.5f;
        if (glass_) h.windscreen_wet = windscreen_wet();
        // Under a roof or a bridge (the falling drops' cover over the eyes, where it is known): no rain about them.
        const render::RainDrops& d = rain_drops_;
        if (d.cell > 0) {
            const int side = render::RainDrops::kCover;
            const int cx = int(std::floor((listener.position.x - d.cover_x) / d.cell)), cz = int(std::floor((listener.position.z - d.cover_z) / d.cell));
            if (cx >= 0 && cz >= 0 && cx < side && cz < side) h.sheltered = d.heights[cz * side + cx] > listener.position.y + 0.5f;
        }
        rain_sound_->update(h, float(std::min(dt, 0.25)));
    }
    // The wipers': made on a thread once the car has wipers and it rains or they move (about 30 ms on the desktop), then
    // heard as they go.
    if (rain_options_.wiper_sound && !wiper_stroke_.out.empty() && (rain_.intensity > 0 || wiper_heard_.moving) && !wiper_sound_ &&
        !wiper_sound_coming_.valid()) {
        sound::Mixer* mixer = mixer_.get();
        wiper_sound_coming_ = std::async(std::launch::async, [mixer] { return std::make_unique<sound::WiperSound>(*mixer); });
    }
    if (wiper_sound_coming_.valid() && wiper_sound_coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) wiper_sound_ = wiper_sound_coming_.get();
    if (wiper_sound_) {
        sound::WiperHeard h = wiper_heard_;
        if (!rain_options_.wiper_sound) h.moving = false, h.strokes = 0;
        h.strokes = std::min(h.strokes, 2), h.inside = inside;
        // From the windscreen (inside; from outside the car, as before, in both ears alike).
        if (inside) {
            const sound::EarGains e = sound::ear_gains(rain_ear, car_at_.transform_point(rain_cabin_.glass[sound::Windscreen]) - rain_ear.position);
            h.left = e.left, h.right = e.right;
        }
        wiper_sound_->update(h, float(std::min(dt, 0.25)));
    }
    wiper_heard_.strokes = 0;
    // The thunder: its clips made on a thread when a storm first strikes (about half a second on a desktop's core);
    // each strike's heard its distance / 343 m/s after its flash, from the way it struck.
    if (rain_options_.sound && !thunder_ && !thunder_coming_.valid() && !thunder_due_.empty()) {
        sound::Mixer* mixer = mixer_.get();
        thunder_coming_ = std::async(std::launch::async, [mixer] { return std::make_unique<sound::Thunder>(*mixer); });
    }
    if (thunder_coming_.valid() && thunder_coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) thunder_ = thunder_coming_.get();
    if (thunder_) {
        for (size_t i = 0; i < thunder_due_.size();) {
            const light::Strike& k = thunder_due_[i];
            if (k.thunder_at() > storm_.clock()) {
                ++i;
                continue;
            }
            const float a = k.bearing * 3.14159265f / 180;
            if (rain_options_.sound) thunder_->play(int(k.thunder()), k.variant, k.distance, {std::sin(a), 0.1f, std::cos(a)}, k.energy);
            thunder_due_.erase(thunder_due_.begin() + long(i));
        }
        thunder_->update(listener, inside);
    }
    hear_traffic(listener, std::min(dt, 0.25));
    hear_players(listener, std::min(dt, 0.25));
    // The other cars: the nearest few within reach heard, from outside each.
    if (!field_ || field_sounds_.empty()) return;
    constexpr float kReach = 150; // m
    std::vector<std::pair<float, size_t>> near;
    for (size_t i = 0; i < field_sounds_.size() && i < field_->size(); ++i)
        if (field_sounds_[i])
            if (const float d = gr::length(v(field_->car(i).state().position) - listener.position); d < kReach) near.push_back({d, i});
    std::sort(near.begin(), near.end());
    near.resize(std::min(near.size(), heard_));
    for (size_t i = 0; i < field_sounds_.size(); ++i) {
        if (!field_sounds_[i]) continue;
        const bool heard = std::any_of(near.begin(), near.end(), [&](const auto& n) { return n.second == i; });
        if (!heard) {
            if (field_heard_[i]) field_sounds_[i]->silence(), field_heard_[i] = 0;
            continue;
        }
        const sim::CarSim& car = field_->car(i);
        const gr::Mat4 at = gr::Mat4::from(car.model_matrix());
        const sim::Controls& c = field_->driver(i).controls();
        sound::CarSoundState o = sound_state(car, c.throttle, c.brake, gr::normalize(at.transform_point({0, 0, 1}) - at.transform_point({0, 0, 0})), nullptr);
        field_sounds_[i]->update(o, listener, std::min(dt, 0.25)), field_heard_[i] = 1;
    }
}

namespace {

// A weather's clouds: the game's cloud pictures (`folder`: content/texture/clouds, cloud1C.dds, cloud2C.dds and on
// while there are more; each at most 1024 texels a side) on its quads (ac::cloud_places). None without pictures.
render::Clouds load_clouds(const ac::Weather& w, const std::string& folder, unsigned seed) {
    render::Clouds out;
    for (int n = 1;; ++n) {
        const auto file = gt3r::read_host_file(folder + "/cloud" + std::to_string(n) + "C.dds");
        if (!file) break;
        try {
            ac::Picture p = ac::shrink_to(ac::decode_picture(*file), 1024);
            out.pictures.push_back({p.width, p.height, std::move(p.rgba)});
        } catch (const std::exception& e) {
            std::printf("note: cloud picture %d: %s\n", n, e.what());
            break;
        }
    }
    if (out.pictures.empty()) {
        std::printf("note: no cloud pictures in %s: a clear sky\n", folder.c_str());
        return out;
    }
    for (const ac::CloudPlace& p : ac::cloud_places(w.clouds, int(out.pictures.size()), seed)) {
        const gr::Vec3 c{p.centre[0], p.centre[1], p.centre[2]};
        const gr::Vec3 across = gr::cross({0, 1, 0}, c); // (straight up: any way round)
        const gr::Vec3 right = gr::length(across) > 1e-4f ? gr::normalize(across) : gr::Vec3{1, 0, 0}, up = gr::cross(c, right);
        out.quads.push_back({c, right * (0.5f * p.width), up * (0.5f * p.height), p.picture});
    }
    return out;
}

} // namespace

float Drive::steer_lock() const { return sim_ ? sim_->spec().steer_lock : 0.0f; }

std::optional<Drive::SteeringWheel> Drive::steering_wheel() const {
    if (!car_) return std::nullopt;
    for (const CarPart& p : car_->parts)
        if (p.kind == CarPart::SteeringWheel && p.rim_radius > 0) return SteeringWheel{p.pivot + p.axis * p.rim_along, p.axis, p.rim_radius};
    return std::nullopt;
}

std::unique_ptr<Drive> Drive::load(const DriveOptions& given) {
    DriveOptions opt = given;
    std::unique_ptr<Drive> d(new Drive);
    // The names the player sees: the cars' and the layout's ui_*.json, else the folders'.
    const auto ui_name = [](const std::string& file) {
        const auto bytes = gt3r::read_host_file(file);
        return bytes ? ac::ui_json_name(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size())) : std::string();
    };
    {
        const std::string track = ui_name(opt.track + "/ui/" + (opt.layout.empty() ? "" : opt.layout + "/") + "ui_track.json");
        const std::string car = ui_name(opt.car + "/ui/ui_car.json");
        d->session_.track = track.empty() ? base_name(opt.track) : track, d->session_.layout = opt.layout;
        d->session_.car = car.empty() ? base_name(opt.car) : car;
        if (opt.race_laps > 0) d->session_.kind = "race";
        else if (opt.free_roam) d->session_.kind = "freeroam", d->free_roam_ = true;
    }
    // The car's model, before anything is read on other threads (a return with them still reading crashed) or a session
    // is joined.
    const auto car_data = opt.car.empty() ? decltype(sim::car_data_files(opt.car)){} : sim::car_data_files(opt.car);
    const std::string car_file = opt.car.empty() ? std::string() : car_model_file(opt.car, car_data ? &*car_data : nullptr);
    if (!opt.car.empty() && car_file.empty()) {
        std::fprintf(stderr, "no car model in %s\n", opt.car.c_str());
        return nullptr;
    }
    const Uint64 t0 = SDL_GetTicksNS();
    // Multiplayer (docs/MULTIPLAYER.md): the session hosted or joined before anything is read, for the others' cars; a
    // guest on the grid's place of its number. Each car from our own cars by its folder's name, else ours stands in for it.
    if (opt.multiplayer.on() && !opt.car.empty() && opt.glide <= 0) {
        net::SessionOptions so;
        so.host = opt.multiplayer.host, so.port = gt3r::u16(opt.multiplayer.port), so.address = opt.multiplayer.connect;
        // Through the lobby service unless hosting without it or connecting to an address.
        if ((so.host && opt.multiplayer.lobby) || !opt.multiplayer.join.empty()) {
            so.lobby_url = opt.multiplayer.lobby_url;
            if (so.lobby_url.empty())
                if (const char* url = std::getenv("OPENAC_LOBBY_URL")) so.lobby_url = url;
            if (so.lobby_url.empty()) so.lobby_url = net::kLobbyUrl;
            so.code = opt.multiplayer.join, so.identity_file = net::identity_file();
            so.relay_only = opt.multiplayer.relay_only;
            if (so.host && !opt.multiplayer.lobby_id.empty()) so.lobby_id = opt.multiplayer.lobby_id, so.code = opt.multiplayer.lobby_code;
            if (so.host) so.port = 0; // (any: the lobby gives our address)
        }
        so.players = std::clamp(opt.multiplayer.players, 2, 8), so.wait_s = opt.multiplayer.wait_s;
        // Free roam: the host drives at once, the others joining and leaving as it does (a race waits for its grid). A
        // guest through a lobby: the host is there already, so a while is enough.
        so.open = opt.race_laps <= 0;
        if (!so.host && !so.lobby_url.empty()) so.wait_s = std::min(so.wait_s, 30.0);
        if (so.host && !so.open && !so.lobby_id.empty()) so.start_after_s = 45; // (a race from the lobby: those who came)
        so.me.name = opt.multiplayer.name;
        if (so.me.name.empty())
            if (const char* user = std::getenv("USER")) so.me.name = user;
        if (so.me.name.empty()) so.me.name = "player";
        so.me.car = base_name(opt.car), so.me.skin = opt.skin;
        so.track = base_name(opt.track), so.layout = opt.layout;
        // From the launcher's lobby: back to it once over (the host's open there again, a guest's seat kept).
        so.back_to_lobby = launched() && !so.lobby_url.empty() && (!so.host || !so.lobby_id.empty());
        so.status.said = true, so.status.car = base_name(opt.car), so.status.car_name = d->session_.car;
        d->net_back_ = so.back_to_lobby;
        std::string why;
        d->net_ = net::Session::start(so, &why);
        if (!d->net_) {
            std::fprintf(stderr, "multiplayer: %s\n", why.c_str());
            return nullptr;
        }
        // A guest's place: in a race its grid place; in free roam the host's kind of place, its own number further on (a
        // grid spot's a pit box: off the line the others drive), so not in the host's car (nor anyone's: clear_start()).
        if (const int id = d->net_->me().id; !so.open) opt.place = "AC_START_" + std::to_string(id); // (the host's 0)
        else if (id > 0) {
            int n = 0;
            char kind[24] = {};
            if (opt.place.starts_with("AC_START_")) opt.place = "AC_PIT_" + std::to_string(id);
            else if (std::sscanf(opt.place.c_str(), "AC_%20[A-Z_]%d", kind, &n) == 2 && std::string(kind).ends_with("_"))
                opt.place = "AC_" + std::string(kind) + std::to_string(n + id);
        }
        // A race: the AI cars the host's alone (docs/MULTIPLAYER.md "Races"), a guest's shown as the host sends them.
        d->net_race_ = opt.race_laps > 0, d->net_race_laps_ = opt.race_laps;
        if (d->net_race_ && !so.host) opt.opponents.clear();
        d->net_car_ = opt.car, d->net_skin_ = opt.skin;
        d->net_cars_ = opt.other_cars, d->net_cars_.game = opt.game;
        for (const net::Player& p : d->net_->others()) d->add_player(p);
    }
    // A track's own pack, streamed, unless one is named or its models are asked for.
    if (opt.pack.empty() && !opt.models && !opt.track.empty())
        if (std::string found = stream::find_track_pack(opt.track); !found.empty()) opt.pack = std::move(found), opt.stream = true;
    std::optional<ac::TrackLayout> layout;
    if (!opt.track.empty()) {
        // (With a pack, its models whether their files are here or not: the pack may stand for them.)
        layout = ac::track_layout(opt.track, opt.layout, !opt.pack.empty());
        if (!layout) {
            std::fprintf(stderr, "no track models in %s\n", opt.track.c_str());
            return nullptr;
        }
        std::printf("track %s%s%s: %zu models\n", base_name(opt.track).c_str(), layout->layout.empty() ? "" : " / ",
                    layout->layout.c_str(), layout->models.size());
    }
    // The surfaces: the game's own (system/data/surfaces.ini), then the track's.
    std::vector<sim::Surface> surfaces;
    std::vector<std::future<std::unique_ptr<Loaded>>> jobs;
    // CSP's model replacements: the models a config inserts beside the layout's model i (a track's extras, fetched with
    // it: docs/CSP_CONFIGS.md), those that are here.
    // Each with whether i is the first model it goes with.
    std::map<std::string, size_t> insert_first; // by path
    std::set<std::string> inserts_missing;
    auto csp_inserts = [&](size_t i) {
        std::vector<std::pair<light::CspTrack::Insert, bool>> out;
        if (!d->csp_ || !layout) return out;
        for (light::CspTrack::Insert& in : d->csp_->inserts_for(base_name(layout->models[i].file), i == 0)) {
            if (!gt3r::host_path_exists(in.path)) {
                if (inserts_missing.insert(in.path).second)
                    std::printf("note: CSP config: %s not here (the track's extras: not downloaded)\n", base_name(in.path).c_str());
                continue;
            }
            const bool first = insert_first.emplace(in.path, i).first->second == i;
            out.emplace_back(std::move(in), first);
        }
        return out;
    };
    std::unique_ptr<stream::TrackPack> pack;
    if (layout) {
        for (const std::string& f : {game_folder(opt.game, opt.track) + "/system/data/surfaces.ini", layout->data_dir() + "/surfaces.ini"})
            if (const auto text = gt3r::read_host_file(f)) sim::read_surfaces(std::string(text->begin(), text->end()), surfaces);
        std::printf("%zu surfaces\n", surfaces.size());
        // Its CSP config, read whatever the look: the switch can turn it on during the drive.
        std::vector<std::string> notes;
        std::string csp_file;
        d->csp_ = light::CspTrack::read(opt.track, configs::default_folder(), notes, &csp_file);
        if (d->csp_) d->csp_->use_models(opt.look.csp_configs);
        if (d->csp_)
            std::printf("CSP config (%s): %zu material adjustments, %zu lights, %zu conditions%s\n", csp_file.c_str(), d->csp_->adjustments(),
                        d->csp_->lights().size(), d->csp_->conditions(), opt.look.csp_configs ? "" : " (not used: CSP configs off)");
        for (const std::string& n : notes) std::printf("note: CSP config: %s\n", n.c_str());
        if (!opt.pack.empty()) {
            std::string why;
            pack = stream::TrackPack::open(opt.pack, &why);
            if (!pack) std::fprintf(stderr, "%s: the track's models instead\n", why.c_str());
            else if (std::string stale; !pack->fresh(layout->root, &stale)) {
                std::fprintf(stderr, "%s was built from other models (%s): the track's models instead\n", opt.pack.c_str(), stale.c_str());
                pack.reset();
            }
            if (!pack) { // the models whose files are here
                layout = ac::track_layout(opt.track, opt.layout);
                if (!layout) {
                    std::fprintf(stderr, "no track models in %s\n", opt.track.c_str());
                    return nullptr;
                }
            }
        }
        if (!pack)
            for (size_t i = 0; i < layout->models.size(); ++i) {
                const ac::TrackLayout::Model& m = layout->models[i];
                jobs.push_back(std::async(std::launch::async, load_kn5, layout->root + "/" + m.file, m.position,
                                          static_cast<const std::map<std::string, gt3r::Bytes>*>(nullptr), &surfaces, false, opt.max_picture,
                                          CarGauges{}, static_cast<const light::CspTrack*>(d->csp_.get()), csp_inserts(i), false, false));
            }
    }
    // A pack's: the models its CSP config inserts, each once, read beside the first model it goes with (the pack has no
    // node names to look the one it names up in), with its pictures from the pack.
    if (layout && pack && d->csp_)
        for (size_t i = 0; i < layout->models.size(); ++i)
            for (const auto& [in, first] : csp_inserts(i))
                if (first)
                    jobs.push_back(std::async(std::launch::async, load_insert, in.path, layout->models[i].position, pack_pictures(*pack),
                                              opt.max_picture, std::cref(*d->csp_)));
    std::future<std::unique_ptr<OtherCars>> others_job;
    d->full_grid_ = opt.other_cars.full_grid;
    if (layout && !opt.opponents.empty()) {
        OtherCarsOptions o = opt.other_cars;
        o.game = opt.game;
        o.turning_to /= grid_scale(opt.opponents.size(), o.full_grid); // (a level shown from nearer in a full grid turns its wheels there)
        others_job = std::async(std::launch::async, [cars = opt.opponents, o] { return OtherCars::load(cars, o); });
    }
    // Traffic (docs/TRAFFIC.md): the layout's lanes, and the cars drawn on them, read beside the rest. A slot each car
    // drawn at once, the kinds in turn, each kind's skins read among them (a car wears any when it comes: place_traffic()).
    std::future<std::unique_ptr<OtherCars>> traffic_job;
    int traffic_slots = 0;
    if (layout && opt.traffic.cars > 0) {
        std::string why;
        std::optional<TrafficLanes> lanes;
        if (opt.traffic.lanes.empty()) lanes = read_traffic_lanes(layout->traffic_places(), &why);
        else lanes = read_traffic_path(opt.traffic.lanes, &why);
        // The cars beside the tracks folder, by the path's own text: a headset's picked folder has content:// paths,
        // whose "//" std::filesystem would fold.
        std::string cars_dir = opt.track;
        while (cars_dir.size() > 1 && cars_dir.back() == '/') cars_dir.pop_back();
        for (int up = 0; up < 2; ++up) cars_dir = cars_dir.rfind('/') == std::string::npos ? "." : cars_dir.substr(0, cars_dir.rfind('/'));
        cars_dir += "/cars/";
        std::vector<std::string> kinds;
        for (const std::string& k : opt.traffic.kinds) kinds.push_back(k.find('/') == std::string::npos ? cars_dir + k : k);
        // (none given: the launcher always gives them, traffic_cars_of; a command line's, the everyday few beside the
        // track, else the car driven)
        if (kinds.empty())
            for (const std::string& k : traffic::default_cars([&](const std::string& k) { return gt3r::host_path_exists(cars_dir + k); }))
                kinds.push_back(cars_dir + k);
        if (kinds.empty() && !opt.car.empty()) kinds.push_back(opt.car);
        if (!lanes) {
            std::printf("traffic: none (%s)\n", why.c_str());
        } else if (kinds.empty()) {
            std::printf("traffic: none (no cars to draw it as)\n");
        } else {
            d->traffic_lanes_ = std::make_unique<TrafficLanes>(std::move(*lanes));
            if (opt.free_roam) { // the map: the lanes, the area round the car
                std::vector<std::vector<std::array<float, 2>>> roads;
                for (const TrafficLanes::Lane& l : d->traffic_lanes_->lanes) {
                    auto& r = roads.emplace_back();
                    for (const TrafficLanes::Point& p : l.points) r.push_back({p.position[0], p.position[2]});
                    if (l.loop && !r.empty()) r.push_back(r.front());
                }
                d->map_ = hud::make_area_map(roads);
            }
            traffic::Params tp;
            tp.max_cars = opt.traffic.cars, tp.spacing = traffic::density_spacing(opt.traffic.density);
            const unsigned seed = opt.traffic.seed ? opt.traffic.seed
                                                   : unsigned(std::chrono::system_clock::now().time_since_epoch() / std::chrono::milliseconds(1));
            // (driving together: each player's car numbers from its own, every player's look of a car from its number)
            d->traffic_ = std::make_unique<traffic::Traffic>(*d->traffic_lanes_, tp, seed, d->net_ ? uint32_t(d->net_->me().id) << 24 : 0u);
            d->traffic_seed_ = seed;
            d->traffic_kind_folders_ = kinds, d->traffic_density_ = opt.traffic.density;
            // As many slots as it wants at most anywhere on its lanes (or `cars`, if fewer).
            const int most = d->traffic_->most_wanted();
            traffic_slots = std::max(std::min(opt.traffic.cars, most), 1);
            d->traffic_->params().max_cars = traffic_slots;
            // Each kind in a few of its skins, a new few each drive (drawn at random from them all).
            const int skins_each = OtherCarsOptions::kLight ? 4 : 6;
            std::vector<std::vector<std::string>> skins(kinds.size());
            // (driving together: the same skins on every machine, picked by the track's name)
            std::mt19937 pick(d->net_ ? unsigned(std::hash<std::string>{}(base_name(opt.track) + "/" + opt.layout) & 0xFFFFFFFFu) : seed);
            for (size_t k = 0; k < kinds.size(); ++k) {
                for (const gt3r::HostDirEntry& s : gt3r::host_dir_entries(kinds[k] + "/skins"))
                    if (s.dir) skins[k].push_back(s.name);
                std::sort(skins[k].begin(), skins[k].end());
                std::shuffle(skins[k].begin(), skins[k].end(), pick);
                if (int(skins[k].size()) > skins_each) skins[k].resize(size_t(skins_each));
            }
            std::vector<OtherCar> slots;
            for (int i = 0; i < traffic_slots; ++i) {
                const size_t k = size_t(i) % kinds.size(), s = size_t(i) / kinds.size();
                slots.push_back({kinds[k], skins[k].empty() ? std::string() : skins[k][s % skins[k].size()]});
            }
            std::printf("traffic: %zu lanes (%s), %s, up to %d cars (%d wanted at most) as %zu kinds\n", d->traffic_lanes_->lanes.size(),
                        d->traffic_lanes_->author.empty() ? "no author named" : d->traffic_lanes_->author.c_str(), opt.traffic.density.c_str(),
                        traffic_slots, most, kinds.size());
            OtherCarsOptions o = opt.other_cars;
            o.game = opt.game;
            traffic_job = std::async(std::launch::async, [slots, o] { return OtherCars::load(slots, o); });
        }
    }
    std::optional<std::future<std::unique_ptr<Loaded>>> car_job;
    std::string skin;
    const std::map<std::string, gt3r::Bytes> skin_files =
        car_file.empty() ? std::map<std::string, gt3r::Bytes>{} : skin_pictures(opt.car, opt.skin, skin);
    if (!car_file.empty()) {
        std::printf("car %s, skin %s\n", base_name(opt.car).c_str(), skin.empty() ? "(none)" : skin.c_str());
        // The cabin's instruments, from the car's data.
        CarGauges gauges;
        if (const auto files = sim::car_data_files(opt.car)) {
            std::vector<std::string> notes;
            if (const auto a = files->find("analog_instruments.ini"); a != files->end())
                gauges.needles = ac::read_analog_instruments(ac::AcIni::parse(a->second), *files, notes);
            if (const auto dg = files->find("digital_instruments.ini"); dg != files->end())
                gauges.instruments = ac::read_digital_instruments(ac::AcIni::parse(dg->second), notes);
            if (const auto li = files->find("lights.ini"); li != files->end()) gauges.lamps = ac::read_car_lights(ac::AcIni::parse(li->second));
            // The readouts' fonts: content/fonts/<FONT>.txt and its picture, beside the cars' folder; the UI's own font for
            // one the game does not have.
            gauges.fonts[""] = ac::readout_font_from_ttf(gt3r::ByteSpan(gt3r::font_data::kBody, gt3r::font_data::kBody_size));
            const std::string fonts = game_folder(opt.game, opt.car) + "/content/fonts";
            for (const ac::Instrument& in : gauges.instruments) {
                if (in.layouts.empty() || in.font.empty() || gauges.fonts.count(in.font)) continue;
                std::string lower = in.font;
                for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
                std::optional<gt3r::Bytes> text, picture;
                for (const std::string& name : {in.font, lower}) {
                    if (!text) text = gt3r::read_host_file(fonts + "/" + name + ".txt");
                    for (const char* ext : {".png", ".bmp", ".PNG", ".BMP"})
                        if (!picture) picture = gt3r::read_host_file(fonts + "/" + name + ext);
                }
                if (!text || !picture) {
                    notes.push_back("no font " + in.font + " in " + fonts + ": the UI's font instead");
                    continue;
                }
                try {
                    gauges.fonts[in.font] = ac::read_readout_font(std::string(text->begin(), text->end()), ac::decode_picture(*picture));
                } catch (const std::exception& e) {
                    notes.push_back("font " + in.font + ": " + e.what());
                }
            }
            for (const std::string& n : notes) std::printf("note: instruments: %s\n", n.c_str());
            if (const auto c = files->find("car.ini"); c != files->end()) d->fuel_l_ = ac::AcIni::parse(c->second).number("FUEL", "FUEL", 0);
        }
        car_job = std::async(std::launch::async, load_kn5, car_file, std::array<float, 3>{}, &skin_files,
                             static_cast<const std::vector<sim::Surface>*>(nullptr), true, opt.max_picture, std::move(gauges),
                             static_cast<const light::CspTrack*>(nullptr), std::vector<std::pair<light::CspTrack::Insert, bool>>{},
                             opt.look.raining(), opt.light_car); // (the wipers split off only where it may rain: AC's picture else)
    }
    std::set<std::string> inserted_names;
    for (auto& j : jobs) {
        std::unique_ptr<Loaded> l = j.get();
        std::vector<std::unique_ptr<Loaded>> inserted = std::move(l->inserted);
        if (l->name.find(" (CSP config)") != std::string::npos) inserted_names.insert(l->name);
        d->track_.push_back(std::move(l));
        for (auto& in : inserted)
            if (inserted_names.insert(in->name).second) d->track_.push_back(std::move(in)); // (once, if two models hold its node)
    }
    for (const auto& [path, first] : insert_first)
        if (!inserted_names.count(base_name(path) + " (CSP config)"))
            std::printf("note: CSP config: %s not inserted (none of the layout's models holds the node it goes in beside)\n",
                        base_name(path).c_str());
    if (pack && opt.stream) {
        // Streamed: the cells loaded once the car's place is known (below), and as it drives.
        auto places = std::make_unique<Loaded>();
        places->name = "places";
        std::vector<stream::Placed> placed;
        for (const ac::TrackLayout::Model& m : layout->models) {
            const int source = pack->source_of(m.file);
            if (source < 0) continue;
            placed.push_back({gt3r::u32(source), {m.position[0], m.position[1], m.position[2]}});
            for (const stream::TrackPack::Place& p : pack->places())
                if (p.source == gt3r::u32(source)) places->places.push_back(p.place);
        }
        TrackStream::Options so;
        d->cell_levels_ = opt.cell_levels;
        so.max_picture = opt.max_picture;
        so.choice.limit = opt.draw_limit;
        so.choice.blocks = opt.blocks;
        so.threads = std::clamp(int(std::thread::hardware_concurrency()) / 2, 2, 4);
        so.csp = d->csp_.get();
        d->stream_ = std::make_unique<TrackStream>(std::move(pack), std::move(placed), surfaces, so);
        d->track_.push_back(std::move(places));
    }
    if (pack) {
        // Held whole: every cell of the layout's models, read on as many threads as the processor has.
        std::vector<std::pair<size_t, std::array<float, 3>>> wanted;
        auto places = std::make_unique<Loaded>();
        places->name = "places";
        for (const ac::TrackLayout::Model& m : layout->models) {
            const int source = pack->source_of(m.file);
            if (source < 0) continue;
            for (size_t c = 0; c < pack->cells().size(); ++c)
                if (pack->cells()[c].source == gt3r::u32(source) && !pack->cells()[c].is_block()) wanted.push_back({c, m.position});
            for (const stream::TrackPack::Place& p : pack->places())
                if (p.source == gt3r::u32(source)) places->places.push_back(p.place);
        }
        std::vector<std::unique_ptr<Loaded>> cells(wanted.size());
        std::atomic<size_t> next{0};
        std::vector<std::thread> threads(std::max(1u, std::thread::hardware_concurrency()));
        for (std::thread& t : threads)
            t = std::thread([&] {
                for (size_t i; (i = next++) < wanted.size();)
                    cells[i] = load_cell(*pack, wanted[i].first, wanted[i].second, surfaces, opt.max_picture, d->csp_.get());
            });
        for (std::thread& t : threads) t.join();
        std::printf("pack %s: %zu cells\n", opt.pack.c_str(), cells.size());
        d->track_.push_back(std::move(places));
        for (auto& c : cells) d->track_.push_back(std::move(c));
    }
    if (car_job) d->car_ = car_job->get();
    if (d->car_) {
        d->car_->headlamps = light::headlamp_places(d->car_->model, d->car_->lamps_of, d->car_->gauges.lamps);
        std::vector<std::string> notes;
        d->car_->shadows.pictures = ac::read_ambient_shadows(opt.car, car_data ? &*car_data : nullptr, notes);
        for (const std::string& n : notes) std::printf("note: ambient shadows: %s\n", n.c_str());
        // The sky the car's body, cabin and parts (at rest) see past the car itself.
        const Uint64 t0 = SDL_GetTicksNS();
        std::vector<gt3r::scene::Model*> parts{&d->car_->model};
        for (CarPart& p : d->car_->parts)
            if (p.kind != CarPart::MirrorCabin) parts.push_back(&p.model);
        size_t n = render::bake_sky_visibility(parts);
        // The mirrors' cabin, in the body without the cabin it stands in for.
        for (CarPart& p : d->car_->parts)
            if (p.kind == CarPart::MirrorCabin) {
                const std::vector<std::string>& inside = d->car_->cabin_inside;
                const gt3r::scene::Model shell = gt3r::scene::extract(d->car_->model, [&](const gt3r::scene::Mesh& m) {
                    return std::find(inside.begin(), inside.end(), m.name) == inside.end();
                });
                n += render::bake_sky_visibility({&p.model}, {}, {&shell});
            }
        std::printf("car's sky visibility: %zu vertices in %.2f s\n", n, double(SDL_GetTicksNS() - t0) * 1e-9);
    }
    size_t triangles = 0, textures = 0;
    for (const auto& l : d->track_) {
        if (!l->error.empty()) std::fprintf(stderr, "%s: %s\n", l->name.c_str(), l->error.c_str());
        for (const std::string& n : l->notes) std::printf("note: %s: %s\n", l->name.c_str(), n.c_str());
        const gr::ModelStats st = gr::model_stats(l->model);
        triangles += st.triangles, textures += st.textures;
        d->texture_bytes_ += picture_bytes(l->model);
        if (l->name.find(" (CSP config)") != std::string::npos && l->error.empty())
            std::printf("%s: %zu meshes, %zu triangles, %zu lights%s\n", l->name.c_str(), l->model.meshes.size(), size_t(st.triangles),
                        l->lamps.size(), l->lamps.empty() ? "" : (", the first at " + std::to_string(int(l->lamps[0].position.x + l->position[0])) + "," +
                                                                  std::to_string(int(l->lamps[0].position.y + l->position[1])) + "," +
                                                                  std::to_string(int(l->lamps[0].position.z + l->position[2]))).c_str());
    }
    if (d->car_) {
        if (!d->car_->error.empty()) std::fprintf(stderr, "%s: %s\n", d->car_->name.c_str(), d->car_->error.c_str());
        for (const std::string& n : d->car_->notes) std::printf("note: %s: %s\n", d->car_->name.c_str(), n.c_str());
        d->texture_bytes_ += picture_bytes(d->car_->model);
        for (const CarPart& p : d->car_->parts) d->texture_bytes_ += picture_bytes(p.model);
        int needles = 0, lamps = 0, readouts = 0;
        for (const CarPart& p : d->car_->parts)
            needles += p.kind == CarPart::Needle || p.kind == CarPart::NeedleMax, lamps += p.kind == CarPart::Lamp,
                readouts += p.kind == CarPart::Readout;
        std::printf("instruments: %d needles, %d lamps, %d readouts\n", needles, lamps, readouts);
    }
    std::printf("loaded in %.1f s: track %zu triangles, %zu textures; %.0f MB of pictures\n", double(SDL_GetTicksNS() - t0) / 1e9,
                triangles, textures, double(d->texture_bytes_) / 1048576.0);

    // How far its meshes are drawn by our own rule (render/draw_reach.h), where a view asks for it. Not a pack's pieces.
    {
        std::vector<render::ReachPart> parts;
        for (auto& l : d->track_) parts.push_back({&l->model, &l->surfaces, l->position});
        std::printf("draw distances: %d meshes by their nearest point\n", render::measure_reach(parts));
    }

    // What the car touches, and the car's physics.
    if (layout) {
        d->ground_ = std::make_unique<sim::TrackCollision>(surfaces);
        for (auto& l : d->track_)
            if (l->collision) d->ground_->merge(*l->collision), l->collision.reset();
        d->ground_->build();
        std::printf("collision: %zu triangles\n", d->ground_->triangles());
        // The ground as drawn (MeshSurface::ground): the meshes with draw distances of which most of a few vertices
        // spread over each lie on the track's physical ground (within 15 cm above or below a surface but a wall, facing
        // up), whatever they are named (a track's physical meshes are often apart from the ones drawn), or face up
        // (their normals within 45 degrees of straight up: terrain with no surface of its own). And what rain does to
        // a mesh (MeshSurface::wet) from the ground it lies on, over what its names say (render/wet.h
        // wet_kind_on_ground: a road's on paved surfaces, a rough ground's on grass, gravel, sand).
        int grounds = 0, roads = 0, rough = 0, plain = 0, lit = 0;
        for (auto& l : d->track_)
            for (size_t i = 0; i < l->model.meshes.size() && i < l->surfaces.size(); ++i) {
                const gt3r::scene::Mesh& mesh = l->model.meshes[i];
                render::MeshSurface& s = l->surfaces[i];
                if (!s.grass && !mesh.primitives.empty())
                    if (const auto was = s.wet; (s.wet = render::wet_kind_on_ground(mesh, l->position.data(), *d->ground_, was)) != was)
                        ++(s.wet == render::MeshSurface::Wet::Road ? roads : s.wet == render::MeshSurface::Wet::Rough ? rough : plain);
                // (Every mesh, for the lights on the ground: MeshSurface::ground_lit; the ground as drawn only those with
                // draw distances.)
                if (mesh.vertices.empty()) continue;
                const auto& m = mesh.transform; // column-major
                const size_t step = std::max<size_t>(1, mesh.vertices.size() / 24);
                int tried = 0, on = 0, up = 0;
                for (size_t k = 0; k < mesh.vertices.size(); k += step, ++tried) {
                    const float* p = mesh.vertices[k].pos;
                    const float* n = mesh.vertices[k].normal;
                    up += m[1] * n[0] + m[5] * n[1] + m[9] * n[2] > 0.7f;
                    const sim::V3 at{m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12] + l->position[0],
                                     m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13] + l->position[1],
                                     m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14] + l->position[2]};
                    const auto hit = d->ground_->cast(at + sim::V3{0, 0.15, 0}, {0, -1, 0}, 0.3);
                    if (hit && hit->surface >= 0 && hit->normal.y > 0.5)
                        on += !d->ground_->surface(hit->surface).wall;
                }
                if (tried > 0 && (on * 5 >= tried * 3 || up * 5 >= tried * 3)) {
                    s.ground_lit = true, ++lit;
                    if (s.lod_out > 0) s.ground = true, ++grounds;
                }
            }
        std::printf("track: %d meshes of ground (%d on it in all); wet, by the ground under them, %d more as road, %d as rough ground, %d plain\n",
                    grounds, lit, roads, rough, plain);
    }
    if (d->car_) {
        if (const auto files = sim::car_data_files(opt.car)) {
            // The mirrors: the meshes mirrors.ini names (each [MIRROR_n]'s NAME), in the body or a moving part.
            if (const auto it = files->find("mirrors.ini"); it != files->end()) {
                const ac::AcIni ini = ac::AcIni::parse(it->second);
                std::vector<std::string> names;
                for (const std::string& section : ini.sections_starting("MIRROR_"))
                    if (const auto name = ini.get(section, "NAME"); name && !name->empty()) names.push_back(*name);
                int found = 0;
                auto mark = [&](const gt3r::scene::Model& m, std::vector<render::MeshSurface>& surfaces) {
                    for (size_t i = 0; i < m.meshes.size() && i < surfaces.size(); ++i)
                        if (std::find(names.begin(), names.end(), m.meshes[i].name) != names.end()) surfaces[i].mirror = true, ++found;
                };
                mark(d->car_->model, d->car_->surfaces);
                for (CarPart& p : d->car_->parts) mark(p.model, p.surfaces);
                int planes = mirror_planes(d->car_->model, d->car_->surfaces);
                for (CarPart& p : d->car_->parts) planes += mirror_planes(p.model, p.surfaces);
                std::printf("mirrors: %d meshes of the %zu mirrors.ini names, %d mirrors\n", found, names.size(), planes);
            }
            // The cabin seen from inside left out of the mirrors' own reflections, where its stand-in shows.
            if (!d->car_->cabin_inside.empty()) {
                const std::vector<std::string>& inside = d->car_->cabin_inside;
                auto leave_out = [&](const gt3r::scene::Model& m, std::vector<render::MeshSurface>& surfaces) {
                    for (size_t i = 0; i < m.meshes.size() && i < surfaces.size(); ++i)
                        if (std::find(inside.begin(), inside.end(), m.meshes[i].name) != inside.end()) surfaces[i].in_mirrors = false;
                };
                leave_out(d->car_->model, d->car_->surfaces);
                for (CarPart& p : d->car_->parts)
                    if (p.kind != CarPart::MirrorCabin) leave_out(p.model, p.surfaces);
            }
            if (const auto it = files->find("car.ini"); it != files->end()) {
                const ac::AcIni ini = ac::AcIni::parse(it->second);
                if (const auto e = ini.vec3("GRAPHICS", "DRIVEREYES")) d->eyes_ = {(*e)[0], (*e)[1], (*e)[2]};
                d->onboard_pitch_ = ini.number("GRAPHICS", "ON_BOARD_PITCH_ANGLE", 0) * kPi / 180;
            }
            if (d->road()) {
                sim::CarSpec spec = sim::read_car_spec(*files, base_name(opt.car));
                sim::read_car_hull(spec, opt.car);
                for (const std::string& n : spec.notes) std::printf("note: physics: %s\n", n.c_str());
                d->sim_ = std::make_unique<sim::CarSim>(std::move(spec), *d->road());
                d->sim_->set_aids(opt.aids);
                d->car_folder_ = opt.car, d->game_folder_ = game_folder(opt.game, opt.car);
                if (opt.torque_levels) {
                    const auto t0 = std::chrono::steady_clock::now();
                    const std::string data = user_data_folder();
                    const std::string cache = data.empty() ? "" : data + "/cache/steering/" + base_name(opt.car) + ".txt";
                    bool cached = false;
                    // (The car's setup: none yet. A setup changing the car's physics must pass its values here, so the levels kept
                    // for another setup are measured again.)
                    const std::string setup;
                    d->torque_levels_ = feel::car_torque_levels(d->sim_->spec(), *files, setup, cache, &cached);
                    std::string levels;
                    char one[32];
                    for (size_t i = 0; i < d->torque_levels_.kmh.size(); ++i)
                        std::snprintf(one, sizeof one, " %.0f:%.1f", double(d->torque_levels_.kmh[i]), double(d->torque_levels_.level[i])), levels += one;
                    std::printf("steering torque levels (km/h:N m)%s, %s in %.0f ms\n", levels.c_str(),
                                cached ? "kept" : "measured",
                                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
                }
            }
        } else {
            std::printf("note: %s has no data.acd or data folder: the car stands still\n", opt.car.c_str());
        }
    }

    d->fit_windscreen();

    // The car's place: a distance along the layout's AI line (a number), the named one, else the first grid spot or pit
    // box, else the origin.
    std::optional<ac::TrackPlace> on_line;
    if (char* end = nullptr; layout && !opt.place.empty() && (std::strtof(opt.place.c_str(), &end), *end == 0)) {
        if (auto line = ac::read_ai_line(*layout)) {
            std::array<float, 3> f{};
            const float along = std::strtof(opt.place.c_str(), nullptr);
            const auto p = line->at(along, &f);
            if (opt.glide > 0) d->line_ = std::move(line), d->glide_ = opt.glide / 3.6f, d->along_ = along;
            on_line = ac::TrackPlace{opt.place + " m along the AI line", {f[2], 0, -f[0], 0, 0, 1, 0, 0, f[0], 0, f[2], 0, p[0], p[1], p[2], 1}};
        } else {
            std::printf("note: no AI line (%s/fast_lane.ai) to place the car on\n", layout->ai_dir().c_str());
        }
    }
    // Or a point and a heading (x,y,z,degrees: 0 along +z, 90 along +x), put on the ground under it (cast from 2 m
    // over it, so not onto a deck above) once it is there.
    bool at_point = false;
    if (float x, y, z, h; !on_line && std::sscanf(opt.place.c_str(), "%f,%f,%f,%f", &x, &y, &z, &h) == 4) {
        const float fx = std::sin(h * 3.14159265f / 180), fz = std::cos(h * 3.14159265f / 180);
        on_line = ac::TrackPlace{opt.place, {fz, 0, -fx, 0, 0, 1, 0, 0, fx, 0, fz, 0, x, y, z, 1}};
        at_point = true;
    }
    const ac::TrackPlace* found = on_line ? &*on_line : nullptr;
    for (const auto& l : d->track_)
        for (const ac::TrackPlace& p : l->places)
            if (!found && p.name == opt.place) found = &p;
    // A pit box (or grid spot, hot lap start) past the track's last: one of them all the same (a player's number can be
    // larger than its pits).
    for (const char* kind : {"AC_PIT_", "AC_START_", "AC_HOTLAP_START_"})
        if (int box = 0; !found && opt.place.starts_with(kind) && std::sscanf(opt.place.c_str() + std::strlen(kind), "%d", &box) == 1) {
            std::vector<const ac::TrackPlace*> boxes;
            for (const auto& l : d->track_)
                for (const ac::TrackPlace& p : l->places)
                    if (p.name.starts_with(kind)) boxes.push_back(&p);
            if (!boxes.empty()) {
                const std::string name = kind + std::to_string(box % int(boxes.size()));
                for (const ac::TrackPlace* p : boxes)
                    if (!found && p->name == name) found = p;
            }
        }
    for (const char* fallback : {"AC_START_0", "AC_PIT_0", "AC_HOTLAP_START_0"})
        for (const auto& l : d->track_)
            for (const ac::TrackPlace& p : l->places)
                if (!found && p.name == fallback) found = &p;
    // The lap's timing: the layout's timing lines and its AI line.
    std::vector<ac::TrackPlace> places;
    for (const auto& l : d->track_) places.insert(places.end(), l->places.begin(), l->places.end());
    if (auto gates = hud::timing_gates(places); !gates.empty()) {
        if (layout) d->timing_line_ = ac::read_ai_line(*layout);
        d->timer_ = std::make_unique<hud::LapTimer>(std::move(gates), d->timing_line_ ? &*d->timing_line_ : nullptr);
        if (d->timing_line_ && !d->map_) d->map_ = hud::make_track_map(*d->timing_line_, d->timer_->start_along(), d->timer_->gates()[0]);
        std::printf("timing: %zu line%s%s\n", size_t(d->timer_->state().sector_count), d->timer_->state().sector_count == 1 ? "" : "s",
                    d->timing_line_ ? "" : ", no AI line (no delta)");
        if (!opt.laps.empty() && layout && !opt.car.empty() && opt.glide <= 0 && opt.follow <= 0 && !opt.free_roam) {
            d->best_file_ = hud::best_lap_file(opt.laps, base_name(opt.car), base_name(opt.track), layout->layout);
            if (auto best = hud::read_best_lap(d->best_file_)) {
                d->best_kept_ = best->lap.time;
                std::printf("best lap here: %s\n", hud::lap_time_text(best->lap.time).c_str());
                d->timer_->set_best(std::move(*best));
            }
        }
    }
    d->start_fwd_ = {0, 0, 1};
    const auto put_at = [&](const ac::TrackPlace& place) {
        const auto pos = place.position(), fwd = place.forward();
        d->start_pos_ = {pos[0], pos[1], pos[2]};
        d->start_fwd_ = gr::normalize({fwd[0], 0, fwd[2]});
        d->car_at_ = gr::Mat4::from(place.matrix); // row vectors (p x M) read column-major: the same placement
        std::printf("car at %s: (%.1f, %.1f, %.1f) facing (%.2f, %.2f, %.2f)\n", place.name.c_str(), double(pos[0]), double(pos[1]),
                    double(pos[2]), double(fwd[0]), double(fwd[1]), double(fwd[2]));
    };
    if (found) put_at(*found);
    else if (!d->track_.empty()) std::printf("no grid spot or pit box: the car at the origin\n");
    // Online in free roam: the places another player can be moved to from ours, ours's kind first.
    if (d->net_ && !d->net_race_) {
        const std::string first = found ? found->name.substr(0, found->name.find_last_of('_') + 1) : "AC_PIT_";
        for (const std::string kind : {first, std::string("AC_PIT_"), std::string("AC_START_"), std::string("AC_HOTLAP_START_")})
            for (const ac::TrackPlace& p : places)
                if (p.name.starts_with(kind) && std::none_of(d->start_places_.begin(), d->start_places_.end(), [&](const StartPlace& s) { return s.name == p.name; })) {
                    const auto pos = p.position(), fwd = p.forward();
                    d->start_places_.push_back({{pos[0], pos[1], pos[2]}, gr::normalize({fwd[0], 0, fwd[2]}), p.name});
                }
    }
    if (d->stream_) {
        const Uint64 t0 = SDL_GetTicksNS();
        const sim::V3 at{d->start_pos_.x, d->start_pos_.y, d->start_pos_.z};
        d->stream_->wait(at, {at});
        const TrackStream::Stats st = d->stream_->stats();
        std::printf("streamed: the ground under the car (%zu cells, %zu triangles) in %.1f s\n", st.grounds, d->stream_->ground().triangles(),
                    double(SDL_GetTicksNS() - t0) * 1e-9);
    }
    // A starting place with no ground under it, where the car would fall and go on falling: the nearest that has one.
    if (found && sim::is_start_place(found->name))
        if (const sim::Ground* g = d->road()) {
            const auto ready = [&](const sim::V3& at) {
                if (d->stream_) d->stream_->wait(at, {at});
            };
            const ac::TrackPlace* stand = sim::start_with_ground(places, *found, *g, ready);
            if (!stand) {
                std::printf("note: no ground under %s, nor under any other grid spot or pit box\n", found->name.c_str());
            } else if (stand->name != found->name) {
                std::printf("note: no ground under %s: the nearest place with ground taken\n", found->name.c_str());
                put_at(*stand);
                found = stand;
            }
        }
    if (at_point)
        if (const sim::Ground* g = d->road()) {
            if (const auto hit = g->cast({d->start_pos_.x, d->start_pos_.y + 2.0, d->start_pos_.z}, {0, -1, 0}, 60)) {
                d->start_pos_.y = float(hit->point.y), d->car_at_.m[13] = float(hit->point.y);
                std::printf("car on the ground at %.1f m\n", hit->point.y);
            } else {
                std::printf("note: no ground under %s\n", opt.place.c_str());
            }
        }
    // The other cars on the grid's places, the player's passed over.
    if (others_job.valid()) d->others_ = others_job.get();
    if (d->others_ && d->road()) {
        size_t next = 0;
        int taken = -1; // (racing together: the players' places first, each its id's)
        if (d->net_race_)
            for (const net::Player& p : d->net_->others()) taken = std::max(taken, p.id);
        for (int n = 0; next < opt.opponents.size(); ++n) {
            const std::string name = "AC_START_" + std::to_string(n);
            const auto at = std::find_if(places.begin(), places.end(), [&](const ac::TrackPlace& p) { return p.name == name; });
            if (at == places.end()) break;
            if ((found && found->name == name) || n <= taken) continue;
            const auto pos = at->position(), fwd = at->forward();
            d->others_->place(next++, *d->road(), {pos[0], pos[1], pos[2]}, gr::normalize({fwd[0], 0, fwd[2]}));
        }
        std::printf("grid: %zu of %zu other cars have a place\n", next, opt.opponents.size());
        d->texture_bytes_ += d->others_->texture_bytes();
    }
    // The other players' cars read by now, hidden until their states come (step_players()); the rest as they are read.
    d->arrive_players();
    // The traffic's slots, standing at the start until there are cars for them (hidden then: place_traffic()).
    if (traffic_job.valid()) d->traffic_cars_ = traffic_job.get();
    if (d->traffic_cars_ && d->road()) {
        for (int i = 0; i < traffic_slots; ++i) d->traffic_cars_->place(size_t(i), *d->road(), d->start_pos_, d->start_fwd_);
        d->traffic_slot_.assign(d->traffic_cars_->size(), 0), d->traffic_turn_.assign(d->traffic_cars_->size(), 0);
        d->traffic_bodies_.resize(d->traffic_cars_->size()), d->traffic_touched_.assign(d->traffic_cars_->size(), -1000);
        d->traffic_loose_at_.assign(d->traffic_cars_->size(), 0);
        d->traffic_wreck_id_.assign(d->traffic_cars_->size(), 0), d->traffic_wreck_remote_.resize(d->traffic_cars_->size());
        d->traffic_wreck_heard_.assign(d->traffic_cars_->size(), 0);
        d->texture_bytes_ += d->traffic_cars_->texture_bytes();
    } else {
        d->traffic_.reset();
    }
    // The mirrors' view: the game's settings (system/cfg/assetto_corsa.ini [MIRRORS]).
    if (!opt.car.empty())
        if (const auto text = gt3r::read_host_file(game_folder(opt.game, opt.car) + "/system/cfg/assetto_corsa.ini")) {
            const ac::AcIni ini = ac::AcIni::parse(std::string(text->begin(), text->end()));
            d->mirror_.fov = ini.number("MIRRORS", "FOV", d->mirror_.fov);
            d->mirror_.far = ini.number("MIRRORS", "FAR_PLANE", d->mirror_.far);
        }
    // Without physics the model's lowest point on the place.
    if (d->car_) d->car_at_ = d->car_at_ * gr::translate({0, -d->car_->model.bounds_min[1], 0});
    if ((opt.follow > 0 || d->others_ || d->net_race_) && d->sim_ && layout)
        if (const auto line = ac::read_ai_line(*layout)) {
            const Uint64 t0 = SDL_GetTicksNS();
            d->racing_line_ = sim::RacingLine::make(*line, d->road());
            if (d->racing_line_)
                SDL_Log("racing line: the road wider than the AI file's edges along %.0f m (up to %.1f m more), brought in to a rail or wall along %.0f m; %.0f ms",
                        d->racing_line_->widened(), d->racing_line_->widest(), d->racing_line_->narrowed(), double(SDL_GetTicksNS() - t0) / 1e6);
        }
    if (opt.race_laps > 0 && d->racing_line_) d->race_start_ = race::start_along(*d->racing_line_, places);
    if (d->others_ && d->racing_line_ && d->road() && opt.glide <= 0) {
        const Uint64 t0 = SDL_GetTicksNS();
        const int threads = opt.field_threads >= 0 ? opt.field_threads : std::clamp(int(std::thread::hardware_concurrency()) / 2 - 1, 0, 3);
        d->heard_ = size_t(std::max(opt.heard, 0));
        d->race_seed_ = opt.race_seed ? opt.race_seed : unsigned(std::chrono::system_clock::now().time_since_epoch() / std::chrono::milliseconds(1)) % 1000000 + 1;
        d->field_ = std::make_unique<sim::Field>(*d->racing_line_, *d->road(), threads, opt.strength);
        for (size_t i = 0; i < d->others_->size(); ++i)
            if (const auto spec = d->others_->spec(i)) {
                d->field_->add(spec, d->others_->ground_place(i), d->others_->facing(i));
                d->field_cars_.push_back(i), d->field_ids_.push_back(base_name(opt.opponents[i].car));
            }
        if (opt.race_laps > 0) {
            if (!d->net_race_) d->race_ = std::make_unique<race::Race>(race::Options{opt.race_laps, d->field_->size() + 1, d->racing_line_->length(), opt.grid_wait});
            d->race_names_.push_back(d->session_.car);
            d->races_ = opt.races, d->race_car_ = base_name(opt.car), d->race_track_ = base_name(opt.track), d->race_strength_ = opt.strength;
            for (size_t k = 0; k < d->field_cars_.size(); ++k) {
                const OtherCar& c = opt.opponents[d->field_cars_[k]];
                const std::string name = ui_name(c.car + "/ui/ui_car.json");
                d->race_names_.push_back(name.empty() ? base_name(c.car) : name);
                d->race_cars_.push_back({int(k), -1});
                if (d->net_race_) d->race_ai_.push_back({int(k), base_name(c.car), c.skin, d->race_names_.back()});
            }
        }
        std::printf("%zu other cars drive, on %d threads beside this one; made ready in %.0f ms\n", d->field_->size(), threads, double(SDL_GetTicksNS() - t0) * 1e-6);
    }
    if (opt.follow > 0 && d->sim_ && layout) {
        if (d->racing_line_) {
            d->limits_ = std::make_unique<sim::CarLimits>(d->sim_->spec());
            sim::PaceOptions pace;
            pace.most = opt.follow / 3.6;
            d->pace_ = sim::make_pace(*d->limits_, *d->racing_line_, pace);
            d->driver_ = std::make_unique<sim::Driver>(*d->racing_line_, *d->limits_, d->pace_);
            std::printf("driven along the AI line: %s a lap at its pace\n", hud::lap_time_text(d->pace_.lap).c_str());
        } else {
            std::printf("note: no AI line to drive along\n");
        }
    }
    d->reset();

    d->changes_ = opt.changes;
    d->look_ = opt.look, d->light_levels_ = opt.light_levels;
    d->time_speed_ = std::max(double(opt.time_speed), 0.0);
    if (layout) d->sun_path_ = ac::track_sun_path(*layout);
    std::string weather_name = opt.weather;
    if (!opt.track.empty() && (opt.made || !opt.weather.empty())) {
        const std::string content = game_folder(opt.game, opt.track) + "/content";
        // The Enhanced weather: made at its cover from the install's clear and overcast weathers (light/made_weather.h).
        if (opt.made) {
            const auto clear = ac::read_weather(content + "/weather/3_clear"), overcast = ac::read_weather(content + "/weather/7_heavy_clouds");
            if (clear && overcast) {
                d->weather_ = light::made_weather(*clear, *overcast, opt.made->cover);
                d->made_from_ = MadeFrom{*clear, *overcast}, d->made_cover_ = opt.made->cover; // (overcast if it rains: no other kept)
                // Its wind near the ground (sim/wind.h), the clouds drifting faster aloft.
                d->has_wind_ = true;
                d->wind_.speed = sim::ms_of(std::clamp(opt.wind.value_or(light::kMadeWind), 0.0f, 200.0f));
                d->wind_.heading = opt.wind_heading.value_or(light::kWindHeading);
                d->cloud_sky_.weather = light::made_clouds(opt.made->cover, float(d->wind_.speed * sim::kWindAloft));
                d->cloud_sky_.weather.wind_heading = float(d->wind_.heading);
                // Its thunderstorm, while it rains (the same strikes for the same race seed).
                d->storm_ = light::Storm(opt.race_seed ? opt.race_seed : 1u);
                d->storm_.set_strength(opt.storm.value_or(0.0f));
                d->storm_strike_ = opt.storm_strike;
                if (d->storm_.strength() > 0) std::printf("storm: %.0f%%, while it rains\n", double(d->storm_.strength()) * 100);
                std::printf("wind: %.0f km/h near the ground towards %.0f degrees (gusts of %.0f%%), %.1f m/s aloft\n", sim::kmh_of(d->wind_.speed),
                            d->wind_.heading, sim::kGusts * 100, double(d->cloud_sky_.weather.wind));
                // Its sun where the sky has it at the track's place on the equinox, as CSP places it (light::SkyPath):
                // the place from CSP's configs (docs/LIGHTING.md "The sun's place").
                const std::string id = base_name(opt.track);
                std::optional<csp::TrackPlace> at;
                if (const auto ini = gt3r::read_host_file(configs::default_folder() + "/config/data_track_params.ini"))
                    at = csp::track_place(std::string_view(reinterpret_cast<const char*>(ini->data()), ini->size()), id);
                d->sun_path_.place = light::sun_place(at, d->sun_path_.game.heading);
                const light::SunPlace& sp = *d->sun_path_.place;
                std::printf("sun: placed at %.4f, %.4f (%s), UTC%+.1f h on the equinox, north turned %.1f degrees\n", sp.latitude, sp.longitude,
                            at ? "CSP's configs" : "not in CSP's configs: CSP's own 0, 0", double(sp.utc_minutes) / 60, double(sp.heading));
                char name[64];
                std::snprintf(name, sizeof name, "made at a cover of %.2f", double(opt.made->cover));
                weather_name = name;
            } else {
                std::printf("no 3_clear and 7_heavy_clouds in %s/weather to make the weather from: the one named\n", content.c_str());
            }
        }
        if (!d->weather_ && !opt.weather.empty()) {
            const std::string folder = content + "/weather/" + opt.weather;
            if (const auto w = ac::read_weather(folder)) {
                d->weather_ = *w;
                d->named_weather_ = opt.weather;
                if (const auto text = gt3r::read_host_file(folder + "/weather.ini"))
                    d->named_weather_name_ = ac::AcIni::parse(std::string(text->begin(), text->end())).get("LAUNCHER", "NAME").value_or("");
                d->cloud_sky_.weather = light::cloud_weather(*w);
                if (w->clouds.number > 0 && w->clouds.cover > 0)
                    d->clouds_ = load_clouds(*w, content + "/texture/clouds",
                                             opt.cloud_seed ? opt.cloud_seed : unsigned(SDL_GetTicksNS() ^ (SDL_GetTicksNS() >> 32)) | 1u);
            } else {
                std::printf("no weather %s: a plain sky\n", folder.c_str());
            }
        }
        if (d->weather_ && opt.fog_km) {
            light::set_fog(*d->weather_, *opt.fog_km);
            std::printf("fog: %.1f km to see through (BLEND %.2f, DISTANCE %.0f)\n", double(*opt.fog_km), double(d->weather_->fog_blend), double(d->weather_->fog_distance));
        }
    }
    d->cloud_options_ = opt.clouds;
    opt.clouds.weather.apply(d->cloud_sky_.weather);
    // The rain: the weather's, or as given (its clouds made heavy enough, the knobs set by hand over them).
    d->rain_options_ = opt.rain;
    d->pad_steering_.set_options(opt.stick_assist == 50 ? opt.pad_steering
                                                        : sim::PadSteeringOptions::from_strength(opt.stick_assist / 100.0, opt.pad_steering));
    d->weather_clouds_ = d->cloud_sky_.weather;
    if (opt.rain.forced) {
        d->rain_ = *opt.rain.forced, d->rain_forced_ = true;
        light::raining_clouds(d->cloud_sky_.weather, opt.rain.forced->intensity);
        opt.clouds.weather.apply(d->cloud_sky_.weather);
        std::printf("rain: %.2f, the road's wetness %.2f, its water %.2f\n", double(d->rain_.intensity), double(d->rain_.wetness), double(d->rain_.water));
    }
    if (d->made_from_) d->made_rain_ = d->cloud_sky_.weather.rain, d->fog_km_ = opt.fog_km;
    d->cloud_sky_.size = opt.clouds.size, d->cloud_sky_.slices = opt.clouds.slices, d->cloud_sky_.temporal = opt.clouds.temporal, d->cloud_sky_.follow = opt.clouds.follow;
    d->set_hours(opt.hours);
    if (d->weather_)
        std::printf("weather %s at %d:%02d, the sun %.0f degrees up, %zu clouds\n", weather_name.c_str(), int(d->hours_),
                    int(std::fmod(d->hours_, 1.0) * 60), double(light::sun_elevation(d->sun_path_, float(d->hours_))), d->clouds_.quads.size());
    return d;
}

void Drive::set_hours(double hours) {
    hours_ = light::day_hours(float(hours));
    relight();
}

void Drive::relight() {
    const float h = float(hours_);
    if (weather_) {
        light::NightLook night_look;
        night_look.by_moon = look_.moonlit_sky;
        light_ = light::day_light(*weather_, sun_path_, h, night_look);
    } else {
        // A plain sky: the sun where the time puts it (held within AC's day), the rest as it is.
        light_ = render::Lighting{};
        light_.sun_strength = 2.2f;
        light_.ambient = {0.55f, 0.62f, 0.72f};
        const auto sun = sun_path_.game.at(std::clamp(light::sun_angle_at(h), -80.0f, 80.0f));
        light_.sun = {sun[0], sun[1], sun[2]};
    }
    lights_on_ = light::sun_elevation(sun_path_, h) < kLightsOn;
    // The clouds: the game's pictures (as set_clouds has them), ours (their noise made the first time), or none.
    if (look_.clouds == light::Look::Clouds::Off) light_.sky.cloud_cover = 0;
    if (look_.clouds == light::Look::Clouds::Procedural && weather_ && cloud_sky_.weather.coverage > 0) {
        if (cloud_textures_.shape.empty()) {
            const Uint64 t0 = SDL_GetTicksNS();
            cloud_textures_ = render::make_cloud_textures();
            std::printf("procedural clouds: their noise made in %.0f ms\n", double(SDL_GetTicksNS() - t0) * 1e-6);
        }
        cloud_sky_.textures = &cloud_textures_;
        light_.sky.procedural = &cloud_sky_;
    }
    const float elevation = light::sun_elevation(sun_path_, h), night = weather_ ? light::night_share(elevation) : 0.0f;
    light_.cabin_ambient = light::cabin_ambient(night);
    moonlit_ = weather_ && elevation < -2;
    if (moonlit_ && light_levels_.moon != 1) {
        // By hand, in linear light: here the colours are display space's, decoded after.
        const float shown = std::pow(std::max(light_levels_.moon, 0.0f), 1 / 2.2f);
        light_.sun_color = light_.sun_color * shown, light_.sky.cloud_light = light_.sky.cloud_light * shown;
    }
    light::scale_night_sky(light_, light_levels_.night_sky);
    if (weather_ && look_.simulated_sky) light::simulate_sky(light_, weather_->sun.low[3] / 30); // (3_clear's 40; an overcast's 0)
    light_.sky.stars *= light_levels_.stars, light_.sky.moon_glare *= light_levels_.moon_glow;
    light_.sky.sun_glare = weather_ && look_.sun_glare ? 1.0f : 0.0f, light_.sun_haze = weather_ && look_.sun_haze ? 1.0f : 0.0f;
    update_csp(0);
    if (look_.linear) {
        // The weather's colours are AC's, for lighting in display space. In linear light the fog's is decoded (the sky
        // is drawn from the display-space colours and decoded after), and the sun and the ambient light rebalanced:
        // scaled so the result comes closest to AC's picture (the sun fitted on the Nordschleife's grid, the ambient light
        // over four clear and two overcast sets of views: docs/formats/assetto_corsa.md "Light"; light::LightLevels).
        const float kSun = look_.hard_sun && weather_ ? 1.56f * light::Look::kHardSun : 1.56f, deeper = look_.hard_sun && weather_ ? light::Look::kHardShade : 1.0f;
        render::Lighting& lt = light_;
        auto decode = [](gr::Vec3 c) { return gr::Vec3{std::pow(c.x, 2.2f), std::pow(c.y, 2.2f), std::pow(c.z, 2.2f)}; };
        lt.linear = true;
        lt.highlight /= kSun; // the highlights are added in display space, by AC's own sun
        // The fit holds for the day's light. The night's own (light::day_light past AC's day), far dimmer, is decoded
        // instead, so a surface it lights shows as in display space: the ambient light going to its decoding as the
        // night comes on, and the moon's light decoded (without the sun's scale; it comes in from 4 degrees down,
        // after the sun's light is gone).
        const gr::Vec3 shade = weather_ && look_.sky_shade ? light::sky_shade(lt.sky) : gr::Vec3{1, 1, 1}, day = lt.ambient * ((look_.exposure && weather_ ? light_levels_.ambient_exposed : light_levels_.ambient) * deeper * (1 - night));
        lt.ambient = gr::Vec3{day.x * shade.x, day.y * shade.y, day.z * shade.z} + decode(lt.ambient) * (night * light_levels_.night_ambient);
        if (moonlit_) lt.sun_color = decode(lt.sun_color);
        else lt.sun_strength *= kSun;
        lt.fog = decode(lt.fog);
    }
    const bool can_expose = look_.linear && weather_;
    night_ = night, exposure_by_day_ = can_expose && look_.exposure ? 1 - night : 0, exposure_by_night_ = can_expose && look_.night_exposure ? night : 0;
    sun_unshaded_ = light_.sun_strength, highlight_unshaded_ = light_.highlight;
    clear_light_ = light_;
    shade_sun();
}

void Drive::expose() {
    // (The night's curve is there with its exposure or without: its lamps bent short of white, the rest as it is.)
    const bool follows = exposure_by_day_ + exposure_by_night_ > 0;
    const light::ExposureTuning tuning = light_levels_.exposure.toned(look_.filmic);
    light_.exposure_curve = look_.linear && weather_ ? tuning.shader_curve_at(night_, look_.exposure) : 0.0f;
    const bool curved = look_.linear && weather_;
    light_.may_curves = curved ? tuning.curves_at(night_, look_.exposure) : 0;
    light_.next_curves = curved ? tuning.curves_at(night_ > 0 ? 0.0f : 1.0f, look_.exposure) : 0;
    light_.exposure_hue = tuning.hue;
    light_.exposure_toe = exposure_by_day_ > 0 && exposure_.met() ? tuning.toe_let_up(exposure_.stops(), exposure_.shade_stops()) * exposure_by_day_ : 0.0f;
    light_.exposure = follows && exposure_.met() ? std::exp2(exposure_.stops()) : light_.exposure_curve != 0 ? 1.0f : 0.0f;
}

void Drive::meter_light(render::ForwardRenderer& fr) {
    if (exposure_by_day_ + exposure_by_night_ <= 0) return;
    const light::ExposureTuning& e = light_levels_.exposure;
    const float black = std::exp2(std::lerp(std::log2(light::kBlack), std::log2(light::kNightBlack), night_));
    const bool ahead_known = gr::length(view_ahead_) > 0.5f, by_eyes = e.by_eyes && ahead_known;
    if (int side = 0; fr.take_meter(meter_texels_, side)) {
        const gr::Vec3 way = (e.by_head || by_eyes) && ahead_known ? view_ahead_ : has_car() ? car_heading() : gr::Vec3{0, 0, 1};
        float shade = 0;
        const float met = light::metered(meter_texels_, side, way, e.window, black, &shade);
        exposure_.meter(met, shade), metered_eyes_ = false;
    }
    if (render::ForwardRenderer::EyeMeter from; fr.take_eye_meter(meter_texels_, from)) {
        for (gr::Vec3& c : meter_texels_) c = light::unexposed(c, from.gain, from.curve, from.toe);
        float shade = 0;
        const float met = light::metered_eye(meter_texels_, fr.kEyeMeterSide, from.world_from_clip, from.eye, view_ahead_, e.window, black, &shade);
        exposure_.meter(met, shade), metered_eyes_ = true;
    }
    // (Some ten times a second: the exposure takes a second to follow. The eyes' picture where it can be read (in the headset,
    // with TAA), else the map the way the head looks.)
    if (++meter_frames_ >= 6 && (by_eyes && meter_frames_ < 30 ? fr.request_eye_meter() : fr.request_meter())) meter_frames_ = 0;
}

void Drive::shade_sun() {
    expose();
    // In a cloud's shadow the sun's light falls to a sixth of it at most (its light scattered through the cloud
    // stays), and its highlights with it.
    // (Each place by its own cloud where their shadows are mapped: forward.vert.)
    light_.cloud_shadows = light_.sky.procedural && look_.cloud_shade && cloud_options_.shadows && !cloud_shadows_.texels().empty() ? &cloud_shadows_ : nullptr;
    const float car_shade = light_.sky.procedural ? 0.15f + 0.85f * cloud_shade_ : 1.0f, shade = light_.cloud_shadows ? 1.0f : car_shade;
    render::Lighting clear = clear_light_;
    clear.sun_strength = sun_unshaded_ * shade, clear.highlight = highlight_unshaded_ * shade;
    // Under rain, greyer and dimmer (light/rain.h): the weather's light as it is without.
    light::copy_rain_light(light::rain_light(clear, look_.raining() ? rain_.intensity : 0.0f), light_);
    light_.cabin_bounce = look_.cabin_bounce && !moonlit_ ? light::cabin_bounce(light_, road_open_) * (car_shade / shade) : gr::Vec3{0, 0, 0};
    // The track as wet as the rain has left it (render/wet.h).
    const bool wet = look_.raining() && look_.wet;
    light_.wetness = wet ? rain_.wetness : 0.0f, light_.water = wet ? rain_.water : 0.0f;
    light_.puddles = wet && look_.puddles;
    light_.steady_reflections = look_.steady_reflections;
    light_.car_glints = look_.car_glints;
    light_.car_wetness = look_.raining() && look_.car_wet ? rain_.wetness : 0.0f;
    // What this drive's settings leave possible at all (render::ShaderSwitches): wet surfaces only with the rain on, the
    // haze towards the sun only with its switch; else the eyes' shaders are made without their code.
    light_.may_wet = look_.raining() && (look_.wet || look_.car_wet), light_.may_haze = weather_ && look_.sun_haze;
    // The rain landing on the road past the splashes drawn about the eyes (light/drops.h): inside 7 m they stand for it.
    const light::RainLanding g = light_.puddles && look_.ripples ? light::rain_landing(rain_.intensity) : light::RainLanding{};
    light_.landing.at_once = g.at_once, light_.landing.life = g.life, light_.landing.splash = g.splash, light_.landing.light = g.light;
    light_.landing.tilt = g.tilt, light_.landing.radius = g.radius, light_.landing.cell = g.cell;
    light_.landing.near = look_.splashes ? 7.0f : 0.0f;
    light_.landing.time = landing_clock_;
    // The spray behind the cars ahead: a closer, greyer haze (light/rain.h).
    if (look_.raining() && look_.spray && spray_ > 0) light::spray_fog(light_, spray_);
    // The falling drops lit by the rain's sky: its haze's light (the background through them, lighter).
    rain_drops_.color = light_.fog;
    light_.rain = rain_drops_.count > 0 || rain_drops_.splash.total > 0 ? &rain_drops_ : nullptr;
    windscreen_.sky = light_.fog;
    light_.windscreen = windscreen_.on ? &windscreen_ : nullptr;
    // Lightning (light/storm.h): the sky's flash and bolt as it is drawn, and the scene lit by the flash through the
    // ambient light and the haze (uniforms alone: the wet road and the puddles take it as they take the rest).
    light_.sky.flash = 1.2f * flash_, light_.sky.flash_dir = flash_dir_;
    light_.bolt = bolt_ ? &bolt_look_ : nullptr;
    if (flash_ > 0) {
        const gr::Vec3 white{0.8f, 0.85f, 1.0f};
        light_.ambient = light_.ambient + white * (0.6f * flash_);
        light_.fog = light_.fog + white * (0.25f * flash_);
    }
}

void Drive::update_storm(double seconds) {
    // Only while it rains, the Enhanced weather's (the clock stands still otherwise, its strikes none).
    const bool storming = has_wind_ && look_.raining() && rain_.intensity > 0.05f && storm_.strength() > 0;
    // A storm met already going: the thunder of its last minute's strikes (unseen) still on its way, so that a strong
    // one rolls from the start.
    if (storming && !storm_rolled_) {
        for (const light::Strike& k : storm_.step(60))
            if (k.thunder_at() > storm_.clock()) thunder_due_.push_back(k);
        storm_started_ = storm_.clock();
    }
    storm_rolled_ = storming;
    std::vector<light::Strike> struck = storming ? storm_.step(seconds) : std::vector<light::Strike>{};
    if (storming && storm_strike_ && storm_.clock() - storm_started_ >= (*storm_strike_)[2]) {
        light::Strike k;
        k.at = storm_.clock(), k.distance = (*storm_strike_)[0], k.bearing = (*storm_strike_)[1], k.ground = true;
        k.strokes = 3, k.stroke_at = {0, 0.05f, 0.11f, 0}, k.seed = 7;
        if ((*storm_strike_)[3] > 0) bolt_held_until_ = k.at + (*storm_strike_)[3];
        struck.push_back(k), storm_strike_.reset();
    }
    for (const light::Strike& k : struck) {
        flashing_.push_back(k), thunder_due_.push_back(k);
        if (!k.bolt() || (bolt_ && bolt_->distance < k.distance && storm_.clock() - bolt_->at < 0.5)) continue;
        // Its bolt (light/bolt.h): from the clouds' floor down to where it struck (its top a little aside of it), seen
        // from the car's eyes; its glows as wide as some tens and hundreds of metres there, at least a few pixels.
        bolt_ = k;
        const float a = k.bearing * 3.14159265f / 180;
        const gr::Vec3 eyes = car_position() + gr::Vec3{0, 1.2f, 0};
        const gr::Vec3 ground = car_position() + gr::Vec3{std::sin(a), 0, std::cos(a)} * k.distance;
        const float tall = std::max(cloud_sky_.weather.base, 400.0f), lean = float((k.seed * 2654435761u) >> 8) / float(1u << 24) * 6.2831853f;
        const gr::Vec3 top = ground + gr::Vec3{std::cos(lean) * 0.2f * tall, tall, std::sin(lean) * 0.2f * tall};
        const light::Bolt shape = light::make_bolt(top, ground, k.seed);
        bolt_look_.segments.clear();
        for (const auto* part : {&shape.main, &shape.branches})
            for (const light::BoltSegment& g : *part)
                if (bolt_look_.segments.size() < size_t(render::BoltLook::kMostSegments))
                    bolt_look_.segments.push_back({render::BoltLook::End{gr::normalize(g.a - eyes), g.light_a}, render::BoltLook::End{gr::normalize(g.b - eyes), g.light_b}});
        bolt_look_.main = int(shape.main.size());
        bolt_look_.top = gr::normalize(top - eyes);
        bolt_look_.glow = std::clamp(45.0f / k.distance, 0.004f, 0.03f);
        bolt_look_.top_glow = std::clamp(600.0f / k.distance, 0.05f, 0.35f);
    }
    // The light now: every strike still flashing, summed; the way the brightest struck (the clouds over it lit most).
    const double now = storm_.clock();
    flash_ = 0;
    float brightest = 0;
    for (const light::Strike& k : flashing_) {
        const float f = k.flash(now);
        flash_ += f;
        if (f > brightest) {
            const float a = k.bearing * 3.14159265f / 180;
            brightest = f, flash_dir_ = gr::normalize(gr::Vec3{std::sin(a), 0.35f, std::cos(a)});
        }
    }
    flash_ = std::min(flash_, 2.0f);
    flashing_.erase(std::remove_if(flashing_.begin(), flashing_.end(), [&](const light::Strike& k) { return now - k.at > 1.5; }), flashing_.end());
    // The bolt: its channel re-lit by each return stroke, the branches by the first alone, lingering faint after the
    // last (light::Strike::channel); fainter the farther. The clouds lit most about where it leaves them.
    bolt_look_.main_light = bolt_look_.branch_light = bolt_look_.top_light = 0;
    if (bolt_) {
        const float far = 1 - 0.5f * bolt_->distance / light::kBoltReach;
        bolt_look_.main_light = bolt_->channel(now) * far;
        bolt_look_.branch_light = bolt_->channel(now, true) * far;
        bolt_look_.top_light = std::min(1.0f, bolt_->flash(now) / std::max(light::flash_reach(bolt_->distance) * bolt_->energy, 1e-3f)) * far;
        if (bolt_->flash(now) >= brightest * 0.5f) flash_dir_ = bolt_look_.top;
        if (now < bolt_held_until_) bolt_look_.main_light = bolt_look_.branch_light = bolt_look_.top_light = 1;
        else if (now - bolt_->at > bolt_->channel_ends()) bolt_.reset();
    }
    // (a thunder not played within 5 s of its time, the sound off or not ready: let go)
    thunder_due_.erase(std::remove_if(thunder_due_.begin(), thunder_due_.end(), [&](const light::Strike& k) { return k.thunder_at() < now - 5; }), thunder_due_.end());
}

void Drive::set_wind(float kmh) {
    if (!has_wind_) return;
    wind_.speed = sim::ms_of(std::clamp(kmh, 0.0f, 200.0f));
    // The clouds' drift from now on (their weather otherwise as it was: no jump for the cloud cache to draw again), the
    // knobs set by hand still over it.
    weather_clouds_.wind = std::min(float(wind_.speed * sim::kWindAloft), 50.0f);
    cloud_options_.weather.apply(weather_clouds_);
    cloud_sky_.weather.wind = weather_clouds_.wind;
    blow();
}

void Drive::set_traffic_density(const std::string& density) {
    if (!traffic_) return;
    traffic_density_ = density;
    // (off: no car wanted anywhere, the last of them taken away as they get out of sight)
    traffic_->params().spacing = density == "off" ? 1e9f : traffic::density_spacing(density);
}

float Drive::fog_km() const {
    if (fog_km_) return *fog_km_;
    return weather_ ? std::clamp(weather_->fog_distance / 1000, light::kThickestFog, light::kClearestFog) : light::kClearestFog;
}

void Drive::set_made_rain(float intensity) {
    if (!made_from_) return;
    made_rain_ = std::clamp(intensity, 0.0f, 1.0f);
    look_.rain = look_.rain || made_rain_ > 0;
    remake_weather();
}

void Drive::set_made_cover(float cover) {
    if (!made_from_) return;
    made_cover_ = std::clamp(cover, 0.0f, 1.0f);
    remake_weather();
}

void Drive::set_fog_km(float km) {
    if (!made_from_) return;
    fog_km_ = std::clamp(km, light::kThickestFog, light::kClearestFog);
    remake_weather();
}

void Drive::remake_weather() {
    const float cover = light::cover_with_rain(made_cover_, made_rain_);
    weather_ = light::made_weather(made_from_->clear, made_from_->overcast, cover);
    if (fog_km_) light::set_fog(*weather_, *fog_km_);
    // The clouds at the cover, with the wind's drift and way (as the drive made them), the knobs set by hand over them
    // but the cover and the rain, which are these now; then made heavy enough to let the rain fall. The rain itself
    // (rain_) eases to it in update_rain. The same weather again (the fog changed alone) is no jump for the cloud cache.
    cloud_options_.weather.coverage.reset(), cloud_options_.weather.rain.reset();
    weather_clouds_ = light::made_clouds(cover, float(wind_.speed * sim::kWindAloft));
    weather_clouds_.wind_heading = float(wind_.heading);
    cloud_options_.weather.apply(weather_clouds_);
    cloud_sky_.weather = weather_clouds_;
    light::raining_clouds(cloud_sky_.weather, made_rain_);
    cloud_options_.weather.apply(cloud_sky_.weather);
    relight();
}

void Drive::blow() {
    // (the gusts by the player's car's clock: from 0 each time it is placed, so a session's are the same each time)
    air_ = has_wind_ ? wind_.at(sim_ ? sim_->state().time : 0.0) : sim::V3{};
    if (sim_) sim_->set_wind(air_);
    if (field_) field_->set_wind(air_);
}

void Drive::force_rain(const std::optional<light::RainState>& state) {
    cloud_sky_.weather = weather_clouds_;
    rain_forced_ = state.has_value();
    if (state) {
        rain_ = *state;
        light::raining_clouds(cloud_sky_.weather, state->intensity);
        cloud_options_.weather.apply(cloud_sky_.weather);
    }
    relight();
}

void Drive::update_rain(double seconds) {
    if (rain_options_.stop_after >= 0 && (rain_options_.stop_after -= seconds) < 0) {
        std::printf("rain: stopped (--rain-stop)\n");
        force_rain(std::nullopt);
    }
    if (!look_.raining()) {
        rain_ = {};
    } else {
        // The rain the clouds let fall over the car, where their cover is heavy.
        const gr::Vec3 at = car_position();
        const float cover = render::cloud_cover_at(cloud_sky_, double(at.x), double(at.z));
        light::step_rain(rain_, light::rain_from_clouds(cloud_sky_.weather.rain, cover), seconds);
    }
    // The tyres' grip on the road as wet as it is (given again when it changes).
    const float wet = rain_options_.grip ? rain_.wetness : 0.0f, water = rain_options_.grip ? rain_.water : 0.0f;
    if (sim_ && (wet != wet_given_[0] || water != wet_given_[1])) sim_->set_wet(wet, water), wet_given_[0] = wet, wet_given_[1] = water;
    if (field_) field_->set_wet(wet, water); // (the others' too; their pace made again as their grip changes)
    // The falling drops: as many as it rains, fewer the faster the eyes go; falling at the drops' speed, blown by the
    // wind near the ground (its gusts too), the streaks along their way relative to the car.
    render::RainDrops& d = rain_drops_;
    const sim::V3 v = sim_ ? sim_->state().velocity : sim::V3{};
    d.viewer = {float(v.x), float(v.y), float(v.z)};
    d.count = look_.raining() && look_.rain_drops ? render::rain_drop_count(rain_.intensity, gr::length(d.viewer)) : 0;
    d.fall = {float(air_.x), -render::rain_fall_speed(rain_.intensity), float(air_.z)};
    const float box[3] = {d.box.x, d.box.y, d.box.z}, fall[3] = {d.fall.x, d.fall.y, d.fall.z};
    for (int k = 0; k < 3; ++k) rain_fallen_[k] = std::fmod(rain_fallen_[k] + double(fall[k]) * seconds, double(box[k]));
    d.offset = {float(rain_fallen_[0]), float(rain_fallen_[1]), float(rain_fallen_[2])};
    // Where they land: as many as it rains out to the reach, fewer the faster the eyes go (the near ones most); on firm
    // ground near the eyes, as many ripples as there is standing water (all but a tenth of them from a water of 0.6 up;
    // ours), larger in heavier rain.
    d.splash_tuning = rain_options_.splash;
    d.splash = look_.raining() && look_.splashes ? render::splash_layout(rain_.intensity, gr::length(d.viewer), rain_options_.splash_reach, d.splash_tuning)
                                            : render::SplashLayout{};
    splash_clock_ = std::fmod(splash_clock_ + seconds, double(d.splash.ring[0].period) * 4096);
    d.lamp_light = rain_options_.lamp_light;
    landing_clock_ = std::fmod(landing_clock_ + seconds, 4096.0);
    d.splash_time = float(splash_clock_);
    d.ripples = 0.9f * std::clamp(rain_.water / 0.6f, 0.0f, 1.0f);
    d.splash_size = 0.7f + 0.6f * std::clamp(rain_.intensity / 0.6f, 0.0f, 1.0f);
    // None inside the car.
    if (car_ && car_item_ < items_.size() && items_[car_item_].box_lo.x < items_[car_item_].box_hi.x) {
        d.car_inverse = gr::inverse(car_at_);
        d.car_lo = items_[car_item_].box_lo, d.car_hi = items_[car_item_].box_hi;
    } else {
        d.car_lo = {1, 1, 1}, d.car_hi = {0, 0, 0};
    }
    update_spray(seconds);
    update_windscreen(seconds);
    update_cabin_glass(seconds);
    update_glass_past(seconds);
}

void Drive::fit_windscreen() {
    glass_.reset(), wiper_cells_.clear(), wiper_stroke_ = {}, cabin_glass_.clear(), swept_cells_.clear();
    for (int g = 0; g < render::Windscreen::kGlasses; ++g) glass_past_[g].reset(), glass_now_[g] = {};
    rain_cabin_ = sound::typical_cabin(eyes_);
    if (!car_) return;
    glass_ = render::find_windscreen(car_->model, eyes_);
    if (!glass_) {
        std::printf("windscreen: none found ahead of the eyes (an open car)\n");
        rain_cabin_.roofed = false;
        for (float& a : rain_cabin_.area) a = 0;
        return;
    }
    std::string names;
    for (const int m : glass_->meshes)
        if (size_t(m) < car_->surfaces.size()) {
            car_->surfaces[size_t(m)].windscreen = true;
            names += (names.empty() ? "" : ", ") + car_->model.meshes[size_t(m)].name;
        }
    std::vector<const gt3r::scene::Model*> parts;
    std::vector<std::vector<gr::Mat4>> frames(CarPart::kWipeFrames);
    for (const CarPart& p : car_->parts)
        if (p.kind == CarPart::Wiper && p.wipe.size() == frames.size()) {
            parts.push_back(&p.model);
            for (size_t f = 0; f < frames.size(); ++f) frames[f].push_back(p.wipe[f]);
        }
    if (!parts.empty()) wiper_cells_ = render::wiper_cells(*glass_, parts, frames), wiper_stroke_ = render::wiper_stroke(parts, frames);
    std::set<int> swept;
    for (const auto& c : wiper_cells_) swept.insert(c.begin(), c.end());
    swept_cells_.assign(swept.begin(), swept.end());
    std::printf("windscreen: %s, %.2f x %.2f m; %zu wiper parts sweeping %zu of its %d cells%s\n", names.c_str(),
                double(glass_->hi[0] - glass_->lo[0]), double(glass_->hi[1] - glass_->lo[1]), parts.size(), swept.size(),
                render::Windscreen::kCellsX * render::Windscreen::kCellsY, parts.empty() ? " (no wipers: the air alone clears it)" : "");
    if (!wiper_stroke_.out.empty()) {
        float path = 0, most = 0;
        for (const float m : wiper_stroke_.metres) path += m, most = std::max(most, m);
        std::printf("windscreen: the wipers turn back at %.2f of their cycle, their points moving %.2f m a cycle (at most %.2f m/s slow)\n",
                    wiper_stroke_.turn, double(path), double(most) * wiper_stroke_.metres.size() * 45 / 60);
    }
    // The other glass seen from the seat (side, rear and quarter windows, a glass roof): drawn by the same pass.
    cabin_glass_ = render::find_cabin_glass(car_->model, eyes_, glass_->meshes);
    names.clear();
    for (const int m : cabin_glass_)
        if (size_t(m) < car_->surfaces.size()) {
            car_->surfaces[size_t(m)].windscreen = true;
            names += (names.empty() ? "" : ", ") + car_->model.meshes[size_t(m)].name;
        }
    std::printf("other glass: %s\n", names.empty() ? "none apart from the windscreen's meshes" : names.c_str());
    {
        std::vector<int> all = glass_->meshes;
        all.insert(all.end(), cabin_glass_.begin(), cabin_glass_.end());
        render::glass_boxes(car_->model, *glass_, all, eyes_.z, windscreen_.box);
    }
    // Where the rain is heard on the glass: each panel found, its area held to what a car's has (a pane drawn from both
    // sides counts twice); no side window found, none (open, or a net); no rear glass found (often hidden from the seat
    // by the headrest), a typical car's under a roof. No roof over the eyes: an open car, no roof heard.
    const render::GlassPanels panels = render::glass_panels(car_->model, *glass_, cabin_glass_, eyes_);
    const render::GlassPanel* found[sound::kRainGlass] = {&panels.windscreen, &panels.left, &panels.right, &panels.rear};
    const float least[sound::kRainGlass] = {0.5f, 0.12f, 0.12f, 0.2f}, most[sound::kRainGlass] = {1.6f, 0.7f, 0.7f, 1.2f};
    static const char* const kNames[sound::kRainGlass] = {"windscreen", "left", "right", "rear"};
    std::string told;
    rain_cabin_.roofed = panels.roof;
    for (int g = 0; g < sound::kRainGlass; ++g) {
        if (found[g]->area < 0.5f * least[g]) { // (none, or a sliver: a mirror's, a corner's)
            if (g != sound::RearGlass || !panels.roof) rain_cabin_.area[g] = 0;
            continue;
        }
        rain_cabin_.glass[g] = found[g]->middle, rain_cabin_.facing[g] = found[g]->facing;
        rain_cabin_.area[g] = std::clamp(found[g]->area, least[g], most[g]);
        char line[96];
        std::snprintf(line, sizeof line, "%s%s %.2f m^2 at %.2f %.2f %.2f", told.empty() ? "" : ", ",
                      kNames[g], double(found[g]->area), double(found[g]->middle.x - eyes_.x),
                      double(found[g]->middle.y - eyes_.y), double(found[g]->middle.z - eyes_.z));
        told += line;
    }
    std::printf("rain sound: %s; the glass from the eyes: %s\n", panels.roof ? "a roof over the eyes" : "no roof (an open car)", told.c_str());
}

float Drive::windscreen_wet() const {
    const render::Windscreen& w = windscreen_;
    double sum = 0;
    for (const float wiped : w.wiped) sum += 1 - std::exp(-std::max(w.clock - wiped, 0.0f));
    const float drying = std::clamp(1 - w.dried[0][0] / w.life[0], 0.0f, 1.0f); // (drying as the rain stops)
    return float(sum / (render::Windscreen::kCellsX * render::Windscreen::kCellsY)) * drying;
}

void Drive::update_cabin_glass(double seconds) {
    render::Windscreen& w = windscreen_;
    w.others = w.on && look_.side_glass;
    if (!glass_ || !car_) return;
    using W = render::Windscreen;
    const float i = rain_.intensity, speed = sim_ ? float(sim_->speed()) : 0.0f;
    if (!cabin_started_ && look_.raining()) {
        w.since = rain_.wetness > 0.5f && i > 0 ? -1e30f : 0.0f; // (wet through at the start where the road is, as the windscreen)
        cabin_started_ = true;
    }
    // The forces on the drops in the car's frame: the air (its velocity), braking and turning (its acceleration),
    // gravity's way.
    gr::Vec3 velocity{0, 0, 0}, accel{0, 0, 0}, down{0, -1, 0};
    if (sim_ && seconds > 0) {
        const sim::CarState& s = sim_->state();
        const sim::M3 body = s.rotation.matrix(); // (its columns the car's axes in the world)
        const sim::V3 a = (s.velocity - cabin_velocity_was_) * (1.0 / seconds);
        cabin_velocity_was_ = s.velocity;
        const auto local = [&](const sim::V3& v) {
            return gr::Vec3{float(sim::dot(body.column(0), v)), float(sim::dot(body.column(1), v)), float(sim::dot(body.column(2), v))};
        };
        const float ease = std::exp(-float(seconds) / 0.5f); // (a moment's jolt throws none: as the windscreen's)
        gr::Vec3 la = local(a);
        if (const float g = gr::length(la); g > 30) la = la * (30 / g); // (a placing's jump: no fling)
        cabin_accel_ = cabin_accel_ * ease + la * (1 - ease);
        velocity = local(s.velocity), accel = cabin_accel_, down = local({0, -1, 0});
    }
    const render::GlassDrift drift = render::cabin_glass_drift(velocity, accel, down, i);
    const float keep = std::exp(-float(seconds) / 0.25f), wrap = W::kFlowSlots * w.slot;
    const auto smooth = [](float a, float b, float x) {
        const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    for (int k = 0; k < W::kKinds; ++k) {
        W::Other& g = w.other[k];
        float* d = cabin_drift_[k];
        render::GlassPast::State& now = glass_now_[1 + k];
        for (int a = 0; a < 2; ++a) {
            d[a] = d[a] * keep + drift.along[k][a] * (1 - keep);
            g.flow[a] = std::fmod(g.flow[a] + d[a] * float(seconds), wrap), now.run[a] += d[a] * seconds;
        }
        const float moving = std::hypot(d[0], d[1]);
        g.drift = moving > 0.005f ? std::atan2(d[0], d[1]) : 0.0f;
        // The running drops drawn out behind as they move: a short trail from 5 mm/s, longer as they go faster.
        g.streak = std::max(0.35f * smooth(0.005f, 0.02f, moving), smooth(0.02f, 0.5f, moving));
        // The clinging drops' slots creep the same way at their own pace.
        float& c = cabin_cling_[k];
        c = c * keep + drift.cling[k] * (1 - keep);
        if (moving > 1e-4f)
            for (int a = 0; a < 2; ++a) {
                const float step = d[a] / moving * c * float(seconds);
                g.cling[a] = std::fmod(g.cling[a] + step, wrap), now.cling[a] += step;
            }
        // How far each layer's slots have gone, to stick and slip by: a slip a slot (in the first layer's), so the
        // running drops only while slow (from 15 cm/s a slot's slip each tenth of a second would flicker: they run
        // smoothly, each lagging where it was).
        const float slots = W::kFlowSlots;
        g.travel[0] = std::fmod(g.travel[0] + moving * (1 - smooth(0.06f, 0.15f, moving)) * float(seconds) / w.slot, slots);
        g.travel[1] = std::fmod(g.travel[1] + c * float(seconds) / w.slot, slots);
        w.slipping[1 + k] = smooth(0, 0.002f, c);
        g.running = drift.running[k];
        if (!glass_sheltered_) g.clock += render::windscreen_drop_rate(i) * render::cabin_glass_rate(W::GlassKind(k), speed) * float(seconds);
        // Fewer and smaller on the side glass, fewer still as the air sweeps them off (the side glass sheltered from the
        // rain while moving: half as many from 35 m/s).
        // (More in a downpour, not larger: render::downpour.)
        const float pour = render::downpour(i);
        g.fill = (k == W::Side ? 0.42f * (1 - 0.5f * smooth(8, 35, speed)) : 0.55f * (1 - 0.5f * smooth(15, 50, speed))) * (1 + 1.1f * pour);
        g.fill = std::min(g.fill, 0.95f);
        g.size = (k == W::Side ? 0.8f : 1.0f) * (0.8f + 0.5f * std::clamp(i / 0.6f, 0.0f, 1.0f));
        // Its film (render::glass_film): as on the windscreen, a little less on the roof's glass; it gathers in a few
        // seconds and goes as the glass dries after the rain (half a minute).
        const float film = rain_options_.glass_film ? render::glass_film(i, speed) * (k == W::Roof ? 0.7f : 1.0f) : 0.0f;
        w.film[1 + k] += (film - w.film[1 + k]) * (1 - std::exp(-float(seconds) / (film > w.film[1 + k] ? 3.0f : 30.0f)));
    }
    // The eyes in the car's frame, along it (the glass facing ahead and the rear glass told apart).
    w.eyes_z = eyes_.z;
}

void Drive::update_glass_past(double seconds) {
    render::Windscreen& w = windscreen_;
    if (!glass_ || !car_) return;
    const float speed = sim_ ? float(sim_->speed()) : 0.0f;
    const double dry = render::glass_drying(rain_.intensity, speed) * std::max(seconds, 0.0);
    bool gone = true; // (every glass's newest drops dried away: nothing to draw)
    for (int g = 0; g < render::Windscreen::kGlasses; ++g) {
        render::GlassPast::State& now = glass_now_[g];
        now.clock = g == 0 ? w.clock : w.other[g - 1].clock, now.dry += dry;
        glass_past_[g].record(now);
        glass_past_[g].table(now, w.past[g], w.dried[g]);
        gone = gone && w.dried[g][0] > w.life[0] + w.life[1];
    }
    if (gone) w.on = w.others = false;
}

void Drive::update_windscreen(double seconds) {
    render::Windscreen& w = windscreen_;
    w.on = false;
    if (!glass_ || !car_) return;
    // The wipers: a cycle (out and back) 45 times a minute slow, 65 fast (as FMVSS 104 and EU 1008/2010 ask of the two
    // speeds: one of at least 45, the other at least 15 fewer); intermittent a cycle every 5 s. Switched off, they finish
    // their cycle and park.
    using W = light::RainOptions::Wipers;
    const float i = rain_.intensity;
    W mode = rain_options_.wipers;
    float pause = 0;
    if (mode == W::Auto) {
        mode = i <= 0.02f ? W::Off : i < 0.35f ? W::Slow : W::Fast;
        if (i > 0.02f && i < 0.12f) pause = 5;
        // The rain stopped with drops left where they sweep (a sixth of their cells' slots or more, not dried): a last
        // wipe or two, as a rain sensor sees them.
        if (mode == W::Off && !swept_cells_.empty() && windscreen_.dried[0][0] < 30) {
            double left = 0;
            for (const int c : swept_cells_) left += std::clamp(windscreen_.clock - windscreen_.wiped[c], 0.0f, 1.0f);
            if (left > swept_cells_.size() / 6.0) mode = W::Slow, pause = 1.5f;
        }
    }
    const double per_second = (mode == W::Fast ? 65.0 : 45.0) / 60.0;
    const double was = wiper_phase_;
    if (wiper_phase_ > 0 || (mode != W::Off && (wiper_wait_ -= float(seconds)) <= 0)) {
        wiper_phase_ += seconds * per_second;
        if (wiper_phase_ >= 1) wiper_phase_ = 0, wiper_wait_ = pause;
    }
    // The drops: given to the glass as it rains (none under a roof), blown up it at speed.
    bool sheltered = false;
    const render::RainDrops& d = rain_drops_;
    if (d.cell > 0 && rain_eyes_known_) {
        const int side = render::RainDrops::kCover;
        const int cx = int(std::floor((rain_eyes_.x - d.cover_x) / d.cell)), cz = int(std::floor((rain_eyes_.z - d.cover_z) / d.cell));
        if (cx >= 0 && cz >= 0 && cx < side && cz < side) sheltered = d.heights[cz * side + cx] > rain_eyes_.y + 0.5f;
    }
    if (!glass_started_ && look_.raining()) {
        // Wet through at the start where the road is (drops on all of it), else clear.
        std::fill(std::begin(w.wiped), std::end(w.wiped), rain_.wetness > 0.5f && i > 0 ? -1e30f : 0.0f);
        glass_started_ = true;
    }
    glass_sheltered_ = sheltered;
    if (!sheltered) w.clock += render::windscreen_drop_rate(i) * float(seconds);
    // Where the wipers passed since the last frame: their frames from where they were to where they are. For their
    // sound, the drops those cells took since a blade last passed (the water it met there).
    if (!wiper_cells_.empty() && (wiper_phase_ != was)) {
        const int n = int(wiper_cells_.size());
        const int from = int(was * n), to = wiper_phase_ > 0 ? int(wiper_phase_ * n) : n - 1; // (a cycle done: to its end)
        double drops = 0;
        int cells = 0;
        for (int f = from; f <= to && f < n; ++f)
            for (const int c : wiper_cells_[size_t(f)]) drops += std::clamp(w.clock - w.wiped[c], 0.0f, 10.0f), ++cells, w.wiped[c] = w.clock;
        if (cells > 0) wiper_heard_.water = sound::wiper_water(float(drops / cells), sheltered ? 0.0f : i);
    }
    // What the sound hears of them: where they are, how fast the blades go, the strokes begun.
    if (!wiper_stroke_.out.empty()) {
        sound::WiperHeard& h = wiper_heard_;
        const int n = int(wiper_stroke_.out.size());
        const double at = wiper_phase_ * n;
        const int f = std::min(int(at), n - 1), g = (f + 1) % n;
        const float t = float(at - f);
        h.moving = wiper_phase_ > 0, h.fast = mode == W::Fast;
        h.out = h.moving ? wiper_stroke_.out[size_t(f)] * (1 - t) + wiper_stroke_.out[size_t(g)] * t : 0.0f;
        h.speed = h.moving ? (wiper_stroke_.metres[size_t(f)] * (1 - t) + wiper_stroke_.metres[size_t(g)] * t) * float(n * per_second) : 0.0f;
        h.strokes += sound::wiper_strokes(was, wiper_phase_, wiper_stroke_.turn);
        h.cycle = float(1 / per_second), h.turn = float(wiper_stroke_.turn);
    }
    const float speed = sim_ ? float(sim_->speed()) : 0.0f;
    const float wrap = render::Windscreen::kFlowSlots * w.slot;
    // The drops' drift: blown up the glass by the air at speed; across it as the air meets the car at an angle (its
    // slide) and as a turn's force throws them to its outside (render::thrown_speed, the force eased over half a second).
    // In the car's frame, then on the glass.
    float up = render::windscreen_flow(speed), across_car = 0;
    // Gravity runs the larger drops down the glass as it leans when the air is slow (as on the other glass: 2 cm/s
    // down vertical glass, gone by 15 m/s; a raked windscreen about half of it).
    gr::Vec3 down{0, -1, 0};
    if (sim_ && seconds > 0) {
        const sim::CarState& s = sim_->state();
        const sim::M3 body = s.rotation.matrix(); // (its columns the car's axes in the world)
        const sim::V3 x = body.column(0), a = (s.velocity - drift_velocity_was_) * (1.0 / seconds);
        drift_velocity_was_ = s.velocity;
        const float slide = float(sim::dot(x, s.velocity)) / std::max(speed, 3.0f);
        const float ease = std::exp(-float(seconds) / 0.5f);
        drift_push_ = drift_push_ * ease - std::clamp(float(sim::dot(x, a)), -30.0f, 30.0f) * (1 - ease); // (a placing's jump: no fling)
        across_car = -1.5f * up * slide + std::copysign(render::thrown_speed(std::fabs(drift_push_)), drift_push_);
        const sim::V3 g{0, -1, 0};
        down = {float(sim::dot(body.column(0), g)), float(sim::dot(body.column(1), g)), float(sim::dot(body.column(2), g))};
    }
    const gr::Mat4& fc = glass_->from_car;
    const float run = 0.02f * (1 - std::clamp((speed - 4) / 11, 0.0f, 1.0f));
    const float across = across_car * fc.at(0, 0) + run * (fc.at(0, 0) * down.x + fc.at(0, 1) * down.y + fc.at(0, 2) * down.z);
    up += run * (fc.at(1, 0) * down.x + fc.at(1, 1) * down.y + fc.at(1, 2) * down.z);
    const float keep = std::exp(-float(seconds) / 0.25f);
    drift_[0] = drift_[0] * keep + across * (1 - keep), drift_[1] = drift_[1] * keep + up * (1 - keep);
    w.flow = std::fmod(w.flow + drift_[1] * float(seconds), wrap);
    w.flow_x = std::fmod(w.flow_x + drift_[0] * float(seconds), wrap);
    const float moving = std::hypot(drift_[0], drift_[1]);
    w.drift = moving > 0.005f ? std::atan2(drift_[0], drift_[1]) : 0.0f;
    const auto smooth = [](float a, float b, float x) {
        const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    // The running drops drawn out as they go (a short trail running down slowly), the clinging ones creeping the same
    // way at their own pace, sticking and slipping, as on the other glass.
    w.streak = std::max({smooth(12, 45, speed), smooth(0.03f, 0.25f, std::fabs(drift_[0])), 0.35f * smooth(0.005f, 0.02f, moving)});
    const render::ScreenCling cl = render::windscreen_cling(speed, i);
    screen_cling_ = screen_cling_ * keep + cl.speed * (1 - keep);
    w.running = cl.running;
    render::GlassPast::State& now = glass_now_[0];
    now.run[0] += drift_[0] * seconds, now.run[1] += drift_[1] * seconds;
    if (moving > 1e-4f)
        for (int a = 0; a < 2; ++a) {
            const float step = drift_[a] / moving * screen_cling_ * float(seconds);
            w.cling[a] = std::fmod(w.cling[a] + step, wrap), now.cling[a] += step;
        }
    w.travel[0] = std::fmod(w.travel[0] + moving * (1 - smooth(0.06f, 0.15f, moving)) * float(seconds) / w.slot, float(render::Windscreen::kFlowSlots));
    w.travel[1] = std::fmod(w.travel[1] + screen_cling_ * float(seconds) / w.slot, float(render::Windscreen::kFlowSlots));
    w.slipping[0] = smooth(0, 0.002f, screen_cling_); // (still: each in its own slot)
    // As many on the glass at speed as the air leaves: the running drops leave it past its top edge (GlassPast).
    // In a downpour more, not larger (render::downpour), with a film of water between them that the wipers clear and
    // that comes back over a drop's time (the shader by Windscreen::wiped); going as the glass dries after the rain.
    const float pour = render::downpour(i);
    w.fill = 0.55f + 0.4f * pour;
    w.size = 0.8f + 0.5f * std::clamp(i / 0.6f, 0.0f, 1.0f);
    const float film = rain_options_.glass_film ? render::glass_film(i, speed) : 0.0f;
    w.film[0] += (film - w.film[0]) * (1 - std::exp(-float(seconds) / (film > w.film[0] ? 3.0f : 30.0f)));
    w.to_glass = glass_->from_car;
    w.lo[0] = glass_->lo[0], w.lo[1] = glass_->lo[1], w.hi[0] = glass_->hi[0], w.hi[1] = glass_->hi[1];
    w.on = look_.raining() && look_.windscreen && w.clock > 0;
}

void Drive::update_spray(double seconds) {
    float spray = 0;
    // How much water the tyres throw up: some off a wet road, most off standing water.
    const float water = std::clamp(0.35f * rain_.wetness + 1.3f * rain_.water, 0.0f, 1.0f);
    const OtherCars* sets[2] = {others_.get(), traffic_cars_.get()};
    for (int s = 0; s < 2; ++s) {
        std::vector<gr::Vec3>& was = spray_was_[s];
        if (!sets[s]) {
            was.clear();
            continue;
        }
        const OtherCars& cars = *sets[s];
        was.resize(cars.size(), gr::Vec3{1e30f, 0, 0});
        for (size_t i = 0; i < cars.size(); ++i) {
            const gr::Mat4& m = cars.placement(i);
            const gr::Vec3 at = m.transform_point({0, 0, 0}), to = m.transform_point({0, 0, 1});
            const gr::Vec3 ahead{to.x - at.x, 0, to.z - at.z};
            const float speed = was[i].x > 1e29f || seconds <= 0 || cars.away(i) ? 0.0f : gr::length(at - was[i]) / float(seconds);
            was[i] = at;
            if (!look_.raining() || !look_.spray || water <= 0 || !rain_eyes_known_ || speed < 5) continue;
            // The eyes behind it, within its wake (widening as it trails), up to 70 m.
            const gr::Vec3 to_eyes = rain_eyes_ - at;
            const float flat = gr::length(ahead);
            if (flat < 1e-3f) continue;
            const gr::Vec3 forward = ahead * (1 / flat);
            const float behind = -(to_eyes.x * forward.x + to_eyes.z * forward.z);
            if (behind < 1 || behind > 70 || std::fabs(to_eyes.y) > 6) continue;
            const float side = std::fabs(to_eyes.x * forward.z - to_eyes.z * forward.x), wake = 1.6f + 0.12f * behind;
            if (side >= wake) continue;
            const float fast = std::clamp((speed - 8) / 27, 0.0f, 1.0f), near = 1 - behind / 70, across = side / wake;
            spray = std::max(spray, water * fast * fast * (3 - 2 * fast) * near * near * (1 - across * across));
        }
    }
    // Eased (about a quarter of a second): a car's wake drifts.
    spray_ += (spray - spray_) * float(1 - std::exp(-std::max(seconds, 0.0) / 0.25));
    if (spray_ < 1e-4f) spray_ = 0;
}

void Drive::cast_rain_cover(const gr::Vec3& eyes) {
    // The track's topmost surface over a grid about the eyes (render::RainDrops cover), cast down from 40 m over them a
    // few rows a frame, begun again once the eyes are 9 m from its middle.
    constexpr int kSide = render::RainDrops::kCover;
    constexpr float kCell = 3;
    render::RainDrops& d = rain_drops_;
    const sim::Ground* ground = road();
    const float half = kSide * kCell / 2;
    // Dry, for the cabins' light (light::open_road): the grid as drawn alone (draw_cover), no rays.
    const bool dry = d.count <= 0 && rain_options_.drawn_shelter;
    if (d.count <= 0 && !(look_.cabin_bounce && look_.linear && !moonlit_ && light_.sun_strength > 0 && has_car())) return;
    if (dry) {
        const bool far = !cover_dry_ || std::fabs(eyes.x - (cover_draw_x_ + half)) > 9 || std::fabs(eyes.z - (cover_draw_z_ + half)) > 9;
        if (far) cover_dry_ = cover_draw_wanted_ = true, cover_row_ = -1, cover_draw_x_ = eyes.x - half, cover_draw_z_ = eyes.z - half, cover_draw_y_ = eyes.y;
        return;
    }
    if (cover_dry_) cover_dry_ = false, d.cell = 0; // (the rain's: the collision's too)
    if (!ground) return;
    if (cover_row_ < 0) {
        const bool far = d.cell <= 0 || std::fabs(eyes.x - (d.cover_x + half)) > 9 || std::fabs(eyes.z - (d.cover_z + half)) > 9;
        if (!far) return;
        cover_next_x_ = eyes.x - half, cover_next_z_ = eyes.z - half, cover_row_ = 0;
        if (rain_options_.drawn_shelter) cover_draw_wanted_ = true, cover_draw_x_ = cover_next_x_, cover_draw_z_ = cover_next_z_, cover_draw_y_ = eyes.y;
    }
    for (int rows = 0; rows < 6 && cover_row_ < kSide; ++rows, ++cover_row_)
        for (int x = 0; x < kSide; ++x) {
            const double cx = cover_next_x_ + (x + 0.5) * kCell, cz = cover_next_z_ + (cover_row_ + 0.5) * kCell;
            const auto hit = ground->cast({cx, double(eyes.y) + 40, cz}, {0, -1, 0}, 140);
            cover_next_[cover_row_ * kSide + x] = hit ? float(hit->point.y) : -1e30f;
        }
    if (cover_row_ >= kSide) {
        std::copy(std::begin(cover_next_), std::end(cover_next_), d.heights);
        d.cover_x = cover_next_x_, d.cover_z = cover_next_z_, d.cell = kCell;
        cover_row_ = -1;
        merge_cover();
    }
}

void Drive::draw_cover(render::ForwardRenderer& fr) {
    meter_light(fr);
    // The same grid as the collision's rays (cast_rain_cover), its heights from 100 m under the eyes to 40 m over them.
    constexpr int kSide = render::RainDrops::kCover;
    constexpr float kCell = 3;
    if (cover_draw_wanted_ && fr.request_cover(items_, cover_draw_x_, cover_draw_z_, kCell, kSide, cover_draw_y_ - 100, cover_draw_y_ + 40))
        cover_draw_wanted_ = false;
    float x0 = 0, z0 = 0, cell = 0;
    int side = 0;
    if (fr.take_cover(cover_drawn_, x0, z0, cell, side) && side == kSide && cell == kCell)
        cover_drawn_x_ = x0, cover_drawn_z_ = z0, merge_cover();
}

void Drive::merge_cover() {
    render::RainDrops& d = rain_drops_;
    constexpr size_t kCells = size_t(render::RainDrops::kCover) * render::RainDrops::kCover;
    if (cover_dry_ && cover_drawn_.size() == kCells) {
        std::copy(cover_drawn_.begin(), cover_drawn_.end(), d.heights);
        d.cover_x = cover_drawn_x_, d.cover_z = cover_drawn_z_, d.cell = 3;
        return;
    }
    if (cover_drawn_.size() != kCells || d.cell <= 0 || d.cover_x != cover_drawn_x_ || d.cover_z != cover_drawn_z_) return;
    for (size_t k = 0; k < kCells; ++k) d.heights[k] = std::max(d.heights[k], cover_drawn_[k]);
}

void Drive::cast_splash_ground(const gr::Vec3& eyes) {
    // The ground where the drops land about the eyes (render::RainDrops ground), a grid for each of the splashes' rings
    // (1.5 m cells for the near square, then twice the size each ring): each cell's topmost surface at its middle, cast
    // down from 40 m over the eyes, its slopes from the surface's normal and its kind from its surface (firm: one of the
    // track's or the pit lane's; soft: any other but a wall), a few rows a frame, begun again once the eyes are two
    // cells from its middle (each ring, out to 9, 18, 36 m, inside its grid's 12, 24, 48 m).
    constexpr int kSide = render::RainDrops::kGround;
    render::RainDrops& d = rain_drops_;
    const sim::Ground* ground = road();
    if (!ground || d.splash.total <= 0) return;
    for (int g = 0; g < d.splash.rings; ++g) {
        const float cell_m = 1.5f * float(1 << g), half = kSide * cell_m / 2;
        int& row = ground_row_[g];
        if (row < 0) {
            const bool far = d.ground_cell[g] <= 0 || std::fabs(eyes.x - (d.ground_x[g] + half)) > 2 * cell_m ||
                             std::fabs(eyes.z - (d.ground_z[g] + half)) > 2 * cell_m;
            if (!far) continue;
            ground_next_x_[g] = eyes.x - half, ground_next_z_[g] = eyes.z - half, row = 0;
        }
        for (int rows = 0; rows < 4 && row < kSide; ++rows, ++row)
            for (int x = 0; x < kSide; ++x) {
                float* cell = ground_next_[g][row * kSide + x];
                const double cx = ground_next_x_[g] + (x + 0.5) * cell_m, cz = ground_next_z_[g] + (row + 0.5) * cell_m;
                const auto hit = ground->cast({cx, double(eyes.y) + 40, cz}, {0, -1, 0}, 140);
                cell[0] = cell[1] = cell[2] = cell[3] = 0;
                if (!hit || hit->normal.y < 0.5) continue; // (none, or too steep to stand water on)
                const sim::Surface* surface = hit->surface >= 0 ? &ground->surface(hit->surface) : nullptr;
                if (surface && surface->wall) continue;
                cell[0] = float(hit->point.y);
                cell[1] = float(-hit->normal.x / hit->normal.y), cell[2] = float(-hit->normal.z / hit->normal.y);
                cell[3] = surface && (surface->valid_track || surface->pitlane) ? 2.0f : 1.0f;
            }
        if (row >= kSide) {
            std::copy(&ground_next_[g][0][0], &ground_next_[g][0][0] + kSide * kSide * 4, &d.ground[g][0][0]);
            d.ground_x[g] = ground_next_x_[g], d.ground_z[g] = ground_next_z_[g], d.ground_cell[g] = cell_m;
            ++d.ground_version, row = -1;
        }
    }
}

bool Drive::upload(gr::GpuContext& gpu) {
    release_gpu();
    // A model with no meshes (a part that only carries others) has nothing to upload and is not a failure.
    auto add = [&](gt3r::scene::Model& m, const gr::Mat4& at, const std::vector<render::MeshSurface>* s, bool moves = false) {
        const bool empty = m.meshes.empty();
        gpu_models_.push_back(std::make_unique<gr::GpuModel>(gpu, m, gr::GpuModel::Layout::Joined));
        const gr::Vec3 lo{m.bounds_min[0], m.bounds_min[1], m.bounds_min[2]}, hi{m.bounds_max[0], m.bounds_max[1], m.bounds_max[2]};
        m = gt3r::scene::Model{}; // on the GPU now
        items_.push_back({gpu_models_.back().get(), at, s, moves, lo, hi});
        return empty || gpu_models_.back()->valid();
    };
    bool ok = true;
    for (auto& l : track_) ok = add(l->model, gr::translate({l->position[0], l->position[1], l->position[2]}), &l->surfaces) && ok;
    if (car_) {
        car_item_ = items_.size();
        const auto with_shadow = [](gt3r::scene::Model& m, gt3r::scene::Mesh& shadow) {
            if (!shadow.indices.empty()) m.meshes.push_back(std::move(shadow));
            shadow = {};
        };
        with_shadow(car_->model, car_->shadow);
        for (CarPart& p : car_->parts) with_shadow(p.model, p.shadow);
        ok = add(car_->model, car_at_, &car_->surfaces, true) && ok;
        car_->glow.assign(car_->lamps_of.size(), {});
        if (!car_->glow.empty()) items_.back().glow = &car_->glow;
        for (CarPart& p : car_->parts) {
            ok = add(p.model, car_at_, p.surfaces.empty() ? nullptr : &p.surfaces, true) && ok;
            p.glow.assign(p.lamps_of.size(), {});
            if (!p.glow.empty()) items_.back().glow = &p.glow;
            if (p.kind == CarPart::Readout) items_.back().shown = &p.shown;
            if (p.kind == CarPart::MirrorCabin) items_.back().mirrors_only = true;
        }
        // The ambient shadows: an item per picture, laid on the ground by place_parts().
        car_->shadow_item = items_.size();
        ok = car_->shadows.upload(gpu) && ok;
        car_->shadows.add_items(items_, car_at_, true);
        place_parts();
    }
    if (others_) ok = others_->upload(gpu, items_) && ok;
    for (Remote& r : remotes_)
        if (r.cars && !r.uploaded) {
            ok = r.cars->upload(gpu, items_) && ok, r.uploaded = true;
            if (!r.shown) r.cars->hide(0, items_);
        }
    if (traffic_cars_) {
        ok = traffic_cars_->upload(gpu, items_) && ok;
        for (size_t i = 0; i < traffic_cars_->size(); ++i) traffic_cars_->hide(i, items_);
        std::fill(traffic_slot_.begin(), traffic_slot_.end(), 0);
        traffic_drawn_ = true;
    }
    gpu_ = &gpu;
    // A streamed track's cells near the car drawn before the first picture, after every other item.
    if (stream_) {
        const Uint64 t0 = SDL_GetTicksNS();
        const sim::V3 at = sim_ ? sim_->state().position : sim::V3{start_pos_.x, start_pos_.y, start_pos_.z};
        stream_->settle(gpu, items_, at, {at});
        world_changed_ = false;
        const TrackStream::Stats st = stream_->stats();
        std::printf("streamed: %zu of %zu cells drawn, %zu pictures on the GPU (%.0f MB with the meshes) in %.1f s\n", st.drawn, st.cells,
                    st.pictures_held, st.gpu_mb, double(SDL_GetTicksNS() - t0) * 1e-9);
    }
    return ok;
}

float Drive::stream_pixel(float lod_scale) const {
    const int high = cell_levels_ > 0 ? cell_levels_ : view_height_;
    if (cell_levels_ == 0 || high <= 0) return 0;
    return lod_scale * 80.0f * 3.14159265f / 180.0f / float(high); // (lod_scale: the vertical FOV over 80 degrees)
}

void Drive::settle_at(const gr::Vec3& eyes, float lod_scale) {
    if (!stream_ || !gpu_) return;
    stream_->set_lod_scale(lod_scale);
    stream_->set_pixel(stream_pixel(lod_scale));
    const float near = stream_->near();
    stream_->set_near(1e9f);
    stream_->settle(*gpu_, items_, {eyes.x, eyes.y, eyes.z}, {{eyes.x, eyes.y, eyes.z}});
    stream_->set_near(near);
    world_changed_ = true;
}

void Drive::wait_for_ground() {
    if (stream_ && sim_) stream_->wait(sim_->state().position, {sim_->state().position});
}

std::string Drive::cars_shown() const {
    std::string out;
    if (traffic_cars_)
        if (const std::string t = traffic_cars_->shown_by_level(); !t.empty()) out = "traffic " + t;
    if (others_)
        if (const std::string o = others_->shown_by_level(); !o.empty()) out += (out.empty() ? "" : "; ") + ("race " + o);
    return out;
}

void Drive::look_from(const gr::Vec3& eyes, float lod_scale) {
    if (stream_) {
        stream_->set_lod_scale(lod_scale);
        stream_->set_pixel(stream_pixel(lod_scale));
        std::vector<sim::V3> cars;
        if (sim_) cars.push_back(sim_->state().position);
        if (field_)
            for (size_t i = 0; i < field_->size(); ++i) cars.push_back(field_->car(i).state().position);
        for (const Remote& r : remotes_)
            if (r.shown && r.body) cars.push_back(r.body->state().position);
        stream_->want({eyes.x, eyes.y, eyes.z}, cars);
        sim::V3 lo, hi;
        if (gpu_ && stream_->upload(*gpu_, items_, &lo, &hi)) {
            const gr::Vec3 a{float(lo.x), float(lo.y), float(lo.z)}, b{float(hi.x), float(hi.y), float(hi.z)};
            if (!world_changed_) change_lo_ = a, change_hi_ = b;
            change_lo_ = {std::min(change_lo_.x, a.x), std::min(change_lo_.y, a.y), std::min(change_lo_.z, a.z)};
            change_hi_ = {std::max(change_hi_.x, b.x), std::max(change_hi_.y, b.y), std::max(change_hi_.z, b.z)};
            world_changed_ = true;
        }
    }
    if (others_) others_->set_scale(grid_scale(others_->size(), full_grid_)), others_->look_from(eyes, items_);
    for (Remote& r : remotes_)
        if (r.uploaded) r.cars->look_from(eyes, items_);
    if (traffic_cars_) traffic_cars_->look_from(eyes, items_);
    // The CSP config's lights around the eyes as they shine now.
    const Uint64 lights_t0 = SDL_GetTicksNS();
    lights_.clear();
    if (csp_ && look_.csp_configs) {
        csp_->add_lights(csp_->fixed_lamps(), {}, eyes, lights_);
        for (const auto& l : track_)
            if (!l->lamps.empty()) csp_->add_lights(l->lamps, {l->position[0], l->position[1], l->position[2]}, eyes, lights_);
        if (stream_) {
            std::vector<std::pair<const std::vector<light::CspTrack::Lamp>*, sim::V3>> cells;
            stream_->lamps(cells);
            for (const auto& [lamps, at] : cells) csp_->add_lights(*lamps, {float(at.x), float(at.y), float(at.z)}, eyes, lights_);
        }
    }
    // Each lamp's floor: the ground under it, cast once and kept by where it stands (the grid lists a light only
    // where it lights something: render::LightTiles). Where the ground is not there (a streamed track's is only near
    // the cars) it is cast again each second while within 200 m of the eyes.
    ++floor_frame_;
    if (const sim::Ground* g = road())
        for (render::Light& l : lights_) {
            const int32_t q[3] = {int32_t(std::lround(l.position.x * 100)), int32_t(std::lround(l.position.y * 100)),
                                  int32_t(std::lround(l.position.z * 100))};
            uint64_t key = 1469598103934665603ull;
            for (const int32_t v : q) key = (key ^ uint32_t(v)) * 1099511628211ull;
            auto [it, fresh] = floors_.try_emplace(key, Floor{});
            Floor& f = it->second;
            const bool near = std::fabs(l.position.x - eyes.x) < 200 && std::fabs(l.position.z - eyes.z) < 200;
            if (!f.found && near && (fresh || floor_frame_ - f.tried >= 60)) {
                f.tried = floor_frame_;
                if (const auto hit = g->cast({l.position.x, l.position.y - 0.1, l.position.z}, {0, -1, 0}, 200))
                    f.found = true, f.y = float(hit->point.y) - 0.2f;
            }
            l.floor = f.y;
        }
    // The cars' headlamps, with their lights on (the road ahead may fall away a little: their floor 6 m down).
    const size_t lamps_end = lights_.size();
    if (look_.headlamps != light::Look::Headlamps::Off) {
        if (car_ && sim_ && own_lights_on()) {
            light::add_headlamp_beams(car_->headlamps, car_at_, false, lights_, look_.headlamps == light::Look::Headlamps::High);
            for (size_t i = lamps_end; i < lights_.size(); ++i) lights_[i].kept = true;
        }
        if (lights_on_) {
            if (others_) others_->add_headlamps(eyes, lights_);
            for (Remote& r : remotes_)
                if (r.uploaded && r.shown) r.cars->add_headlamps(eyes, lights_);
            if (traffic_cars_) traffic_cars_->add_headlamps(eyes, lights_);
        }
        for (size_t i = lamps_end; i < lights_.size(); ++i) lights_[i].floor = lights_[i].position.y - 6;
    }
    light_.lights = lights_.empty() ? nullptr : &lights_;
    // The road under the eyes: the plane a wet road mirrors the lamps in (render/wet_lamps.h).
    light_.road_below = 0;
    if (const sim::Ground* g = road(); g && (light_.wetness > 0 || light_.water > 0))
        if (const auto hit = g->cast({eyes.x, eyes.y, eyes.z}, {0, -1, 0}, 30)) light_.road_below = eyes.y - float(hit->point.y);
    lights_ms_ = double(SDL_GetTicksNS() - lights_t0) * 1e-6;
    // The falling rain about these eyes: under the track's cover, lit by the player's headlamps.
    rain_eyes_ = eyes, rain_eyes_known_ = true;
    cast_rain_cover(eyes);
    cast_splash_ground(eyes);
    rain_drops_.lamp_count = 0;
    for (size_t i = lamps_end; i < lights_.size() && rain_drops_.lamp_count < render::RainDrops::kLamps; ++i) {
        const render::Light& l = lights_[i];
        if (!l.kept || l.spot <= 0) continue;
        render::RainDrops::Lamp& lamp = rain_drops_.lamps[rain_drops_.lamp_count++];
        lamp.position = l.position, lamp.direction = l.direction, lamp.color = l.color * 0.5f;
        lamp.range = std::min(l.range, 40.0f), lamp.cos_half = std::cos(l.spot * 0.5f * 3.14159265f / 180);
    }
}

bool Drive::take_world_change(gr::Vec3& lo, gr::Vec3& hi) {
    if (!world_changed_) return false;
    lo = change_lo_, hi = change_hi_, world_changed_ = false;
    return true;
}

void Drive::release_gpu() {
    if (stream_) stream_->release_gpu();
    gpu_ = nullptr;
    items_.clear();
    if (others_) others_->release_gpu();
    for (Remote& r : remotes_)
        if (r.cars) r.cars->release_gpu(), r.uploaded = false;
    if (traffic_cars_) traffic_cars_->release_gpu(), traffic_drawn_ = false;
    if (car_) car_->shadows.release_gpu();
    gpu_models_.clear();
}

void Drive::reset() {
    if (net_race_ && race_) return; // (a race together is not begun again)
    keep_race(false);
    recording_.reset();
    ++resets_;
    sim_time_ = 0, steer_input_ = 0, max_rpm_ = 0, held_ = false;
    pad_steering_.reset();
    fade_ = 0, race_told_ = false;
    if (sim_ && road()) {
        const gr::Vec3 p = start_pos_;
        if (stream_) stream_->wait({p.x, p.y, p.z}, {{p.x, p.y, p.z}}); // (its ground there)
        const auto hit = sim::ground_under(*road(), {p.x, p.y, p.z});
        sim_->place(hit ? hit->point : sim::V3{p.x, p.y, p.z}, {start_fwd_.x, start_fwd_.y, start_fwd_.z}, race_ || net_race_ ? 1 : 0); // (a race: in first)
        car_at_ = gr::Mat4::from(sim_->model_matrix());
        if (driver_) driver_->placed(*sim_);
    }
    if (field_) {
        if (race_) race_->restart(race_seed_), race_along_.assign(race_->size(), -1), race_went_ = false, race_place_ = 0, race_change_ = 0, race_beside_ = 0, player_along_ = -1;
        field_->reset(race_ || net_race_ ? 1e9 : kGridHold, race_seed_++);
        place_field();
    }
    wheel_off_ = {};
    if (timer_) timer_->restart();
    place_parts();
}

void Drive::set_fades(float opening, const gr::Vec3& color, float tint, float closing) {
    if (opening <= 0 && closing <= 0 && opening_ <= 0 && closing_ <= 0) return;
    opening_ = std::clamp(opening, 0.0f, 1.0f), opening_color_ = color, opening_tint_ = std::clamp(tint, 0.0f, 1.0f), closing_ = std::clamp(closing, 0.0f, 1.0f);
    apply_fades();
}

void Drive::apply_fades() {
    fade_ = std::max(race_fade(), closing_);
    const float closed = std::max(fade_, opening_);
    if (closed <= 0) return;
    if (fade_sky_gaps()) {
        // The weather's fog closing in as the light goes, the sky going to black sooner than it: gaps of dark sky.
        const float keep = 1 - fade_, far = light_.fog_blend > 0 ? std::max(light_.fog_distance, 1.0f) : 20000.0f;
        faded_ = light_;
        faded_.sun_strength *= keep, faded_.highlight *= keep, faded_.ambient = faded_.ambient * keep;
        faded_.cabin_bounce = faded_.cabin_bounce * keep;
        faded_.fog = light_.fog * keep, faded_.fog_blend = light_.fog_blend + (1 - light_.fog_blend) * fade_;
        faded_.fog_distance = std::pow(far, keep);
        render::Lighting::Sky& sky = faded_.sky;
        sky.horizon = sky.horizon * keep, sky.overhead = sky.overhead * keep, sky.sun = sky.sun * keep, sky.ambient = sky.ambient * keep;
        sky.cloud_color *= keep, sky.fog += (1 - sky.fog) * fade_;
        sky.cloud_light = sky.cloud_light * keep;
        sky.moon_color = sky.moon_color * keep, sky.stars *= keep;
        return;
    }
    // The fog's face between the eyes (closed) and the weather's own distance (or out of sight), going by the same factor
    // each moment. The sky is hidden by it while the face is nearer than the land's horizon, in the fog's own color, so
    // that what the fog has taken does not stand out against it.
    constexpr float kNearest = 0.5f; // m
    const float keep = 1 - fade_, far = light_.fog_blend > 0 ? std::max(light_.fog_distance, 1.0f) : 20000.0f;
    const auto hidden_at = [](float by) {
        const float t = std::clamp(by / 0.35f, 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    };
    const float hidden = hidden_at(closed), power = light_.linear ? 2.2f : 1.0f;
    const auto to = [](const gr::Vec3& c, float p) { return gr::Vec3{std::pow(std::max(c.x, 0.0f), p), std::pow(std::max(c.y, 0.0f), p), std::pow(std::max(c.z, 0.0f), p)}; };
    gr::Vec3 color = to(light_.fog, 1 / power); // (display space)
    if (opening_ > 0) color = color + (opening_color_ - color) * opening_tint_;
    color = color * keep;
    faded_ = light_;
    faded_.sun_strength *= keep, faded_.highlight *= keep, faded_.ambient = faded_.ambient * keep;
    faded_.cabin_bounce = faded_.cabin_bounce * keep;
    faded_.fog = to(color, power);
    faded_.fog_blend = light_.fog_blend + (1 - light_.fog_blend) * hidden;
    faded_.fog_distance = kNearest * std::pow(far / kNearest, 1 - closed);
    render::Lighting::Sky& sky = faded_.sky;
    sky.ambient = sky.ambient + (color * (1 / 0.76f) - sky.ambient) * hidden; // (shaders/sky.glsl)
    sky.fog += (1 - sky.fog) * hidden;
    sky.sun = sky.sun * (1 - hidden), sky.moon_color = sky.moon_color * (1 - hidden), sky.stars *= 1 - hidden;
}

float Drive::race_fade() const {
    if (!race_ || !race_->car(0).finished) return 0;
    return float(std::clamp((race_->time() - race_done() - kFadeAfter) / kFadeTime, 0.0, 1.0));
}

bool Drive::race_over() const { return race_ && race_->car(0).finished && race_->time() - race_done() >= kFadeAfter + kFadeTime; }

double Drive::race_done() const {
    if (!race_ || !race_->car(0).finished) return 1e9;
    double t = race_->car(0).finish;
    if (!net_race_ || !net_ || net_ended_) return t;
    // Racing together: driving on until every other player still here is in (so that the results are theirs, not
    // estimated, and the host's end, which ends the others' drives, cuts no one short), or at most kWaitOthers s after
    // the winner.
    constexpr double kWaitOthers = 90;
    double first = t;
    bool all = true;
    for (size_t i = 0; i < race_cars_.size(); ++i) {
        const race::Car& c = race_->car(i + 1);
        if (c.finished) first = std::min(first, c.finish);
        const int id = race_cars_[i].remote;
        if (id < 0 || id >= kAiId || std::none_of(remotes_.begin(), remotes_.end(), [&](const Remote& r) { return r.id == id; })) continue;
        if (!c.finished) all = false;
        else t = std::max(t, c.finish);
    }
    return all ? t : std::max(t, first + kWaitOthers);
}

race::Result Drive::race_result() const { return race_ ? race_->result(race_names_, 0) : race::Result{}; }

race::Result Drive::race_final() const {
    if (!race_) return {};
    race::Race done = *race_;
    done.finish_rest();
    return done.result(race_names_, 0);
}

void Drive::new_session() {
    reset();
    if (timer_) timer_->new_session();
}

void Drive::keep_best() {
    const hud::TracedLap* best = timer_ ? timer_->best() : nullptr;
    if (best_file_.empty() || !best || (best_kept_ > 0 && best->lap.time >= best_kept_)) return;
    if (best_writing_.valid() && best_writing_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return; // (next time)
    best_kept_ = best->lap.time;
    // (a long lap's file takes some milliseconds: not in a frame's time)
    best_writing_ = std::async(std::launch::async, [file = best_file_, lap = *best] {
        const bool ok = hud::write_best_lap(file, lap);
        if (!ok) std::fprintf(stderr, "the best lap cannot be written to %s\n", file.c_str());
        return ok;
    });
}

void Drive::record_race() {
    if (races_.empty() || !record_races_ || !race_->started()) return;
    const double now = race_->time();
    if (!recording_) {
        recording_ = std::make_unique<race::Recording>(), recording_next_ = now, recording_kept_ = 0, recording_told_ = false;
        race::Recording& r = *recording_;
        r.track = race_track_, r.layout = session_.layout, r.length = racing_line_->length(), r.laps = race_->laps();
        r.seed = net_race_ ? 0 : race_seed_ - 1, r.strength = race_strength_; // (reset() went on to the next start's)
        r.cars.push_back({race_car_, race_names_[0], "player"});
        for (size_t i = 0; i < race_cars_.size(); ++i) {
            const int k = race_cars_[i].field;
            r.cars.push_back({k >= 0 && size_t(k) < field_ids_.size() ? field_ids_[size_t(k)] : "", k >= 0 && i + 1 < race_names_.size() ? race_names_[i + 1] : "",
                              k >= 0 ? "ai" : "other"}); // (another player's name is not kept)
        }
        char name[64];
        const std::time_t t = std::time(nullptr);
        std::strftime(name, sizeof name, "%Y%m%d-%H%M%S", std::localtime(&t));
        recording_name_ = std::string(name) + " " + race_track_ + ".race";
    }
    if (now >= recording_next_) {
        recording_next_ = std::max(recording_next_ + 1 / race::Recording::kRate, now - 1 / race::Recording::kRate);
        std::vector<race::RecordedCar> cars(race_cars_.size() + 1);
        for (size_t i = 0; i < cars.size(); ++i) {
            race::RecordedCar& c = cars[i];
            c.distance = float(race_->car(i).distance);
            const sim::CarState* s = nullptr;
            double along = player_along_;
            if (i == 0) {
                s = &sim_->state();
                c.throttle = float(throttle_), c.brake = float(brake_), c.steer = float(steer_input_);
            } else if (const RaceCar& other = race_cars_[i - 1]; other.field >= 0) {
                const sim::Driver& driver = field_->driver(size_t(other.field));
                s = &field_->car(size_t(other.field)).state(), along = driver.along();
                c.throttle = float(driver.controls().throttle), c.brake = float(driver.controls().brake), c.steer = float(driver.controls().steer);
                c.side = driver.passing(), c.follows = driver.follows();
            } else {
                along = other.along;
                for (const Remote& r : remotes_)
                    if (r.id == other.remote && r.shown && r.body) s = &r.body->state();
            }
            c.seen = s != nullptr;
            if (!s) continue;
            const sim::V3 nose = s->rotation.matrix().column(2);
            c.x = float(s->position.x), c.y = float(s->position.y), c.z = float(s->position.z), c.heading = float(std::atan2(nose.x, nose.z));
            c.speed = float(sim::dot(s->velocity, nose)), c.gear = s->gear;
            c.left = float(racing_line_->left_of(s->position, along));
        }
        recording_->add(now, cars);
    }
    if (race_->car(0).finished && !recording_told_) recording_told_ = true, keep_race(false);
}

void Drive::keep_race(bool wait) {
    if (!recording_ || recording_->size() <= recording_kept_ || recording_->size() < size_t(5 * race::Recording::kRate)) return;
    recording_kept_ = recording_->size();
    for (size_t i = 0; i < recording_->cars.size() && i < race_->size(); ++i) {
        const race::Car& c = race_->car(i);
        recording_->cars[i].position = c.position, recording_->cars[i].finish = c.finished ? c.finish : 0, recording_->cars[i].best = c.best;
    }
    if (recording_writing_.valid()) recording_writing_.wait();
    // (megabytes for a long race with a full grid: not in a frame's time)
    recording_writing_ = std::async(std::launch::async, [folder = races_, name = recording_name_, bytes = recording_->write()] {
        const bool ok = race::keep_recording(folder, name, bytes, kRacesKept);
        if (ok) std::printf("race: recorded in %s/%s (%zu KB)\n", folder.c_str(), name.c_str(), bytes.size() / 1024);
        else std::fprintf(stderr, "the race cannot be recorded in %s\n", folder.c_str());
        return ok;
    });
    if (wait) recording_writing_.wait();
}

void Drive::update_csp(double seconds) {
    light_.lights = lights_.empty() ? nullptr : &lights_; // (look_from() fills them)
    if (!csp_) return;
    csp_clock_ += seconds;
    const float h = float(hours_);
    csp_->update({90 - light::sun_elevation(sun_path_, h), float(light::day_hours(h) * 3600), csp_clock_}, float(seconds));
    light_.glow_adjust = look_.csp_configs ? &csp_->glow() : nullptr;
}

void Drive::set_look(const light::Look& look) {
    look_ = look;
    relight();
}

void Drive::make_changes(double seconds) {
    changes_clock_ += seconds;
    while (!changes_.empty() && changes_clock_ >= double(changes_.front().first)) {
        const std::string what = changes_.front().second;
        changes_.erase(changes_.begin());
        std::printf("change at %.1f s: %s\n", changes_clock_, what.c_str());
        light::Look to = look();
        if (what == "vanilla" || what == "enhanced") to.set_lighting(what == "enhanced"), set_look(to);
        else if (what == "filmic" || what == "neutral") to.filmic = what == "filmic", set_look(to);
        else if (what == "rain" || what == "dry") set_made_rain(what == "rain" ? 0.6f : 0.0f);
    }
}

light::Look::Headlamps Drive::switch_headlamps() {
    const light::DriverLamps now = light::next({own_lights_on(), look_.headlamps});
    own_lights_ = now.lit;
    look_.headlamps = now.beams; // (read by look_from alone: nothing to light again)
    place_parts();               // (the lamps' glow)
    return light::shown(now);
}

void Drive::advance(const sim::Controls& input, double seconds, bool pad) {
    update_csp(seconds);
    blow();
    // The procedural clouds carried by the wind, and their shadow on the car (eased over a fifth of a second, as a
    // cloud's edge is soft).
    // (at the wind's own pace whatever the clock's: before 2026-12-14 with the clock's, a day run 600 times as fast had its
    // clouds race across, the cache's bands breaking apart at its faces' edges as they followed)
    cloud_sky_.step(seconds);
    if (light_.sky.procedural) {
        float through = 1;
        if (cloud_options_.shadows) {
            const gr::Vec3 at = car_position(), to = gr::normalize(light_.sky.cloud_light_dir);
            through = to.y > 0 ? render::cloud_light_through(cloud_sky_, double(at.x), double(at.z), to) : 1.0f;
            if (look_.cloud_shade && to.y > 0) cloud_shadows_.update(cloud_sky_, at, to);
        }
        cloud_shade_ += (through - cloud_shade_) * float(std::min(1.0, seconds / 0.2));
    }
    if (!changes_.empty()) make_changes(seconds);
    update_rain(seconds);
    update_storm(seconds);
    if (look_.cabin_bounce && has_car()) {
        const float open = light::open_road(rain_drops_, car_position(), car_heading());
        road_open_ += (open - road_open_) * float(1 - std::exp(-std::max(seconds, 0.0) / 0.25));
    }
    if (const bool first = exposure_.met() && !exposure_said_; exposure_.step(seconds, light_levels_.exposure, exposure_by_day_, exposure_by_night_), first) {
        exposure_said_ = true;
        std::printf("exposure: the light %s %.2f (a logarithm, base 2), %+.2f stops\n", metered_eyes_ ? "the eyes see" : "ahead", double(exposure_.light()), double(exposure_.stops()));
    }
    if (light_.sky.procedural || look_.raining() || look_.cabin_bounce) shade_sun();
    else expose();
    if (!sim_) return;
    sim::Controls c = input;
    if (pad && held_) pad_steering_.release(steer_input_); // the hands let go of the motion wheel
    held_ = !pad;
    c.steer = pad ? pad_steering_.update(input.steer, seconds, *sim_, input.brake) : input.steer;
    throttle_ = std::clamp(input.throttle, 0.0, 1.0), brake_ = std::clamp(input.brake, 0.0, 1.0), horn_ = input.horn;
    if (time_speed_ > 0) set_hours(hours_ + seconds * time_speed_ / 3600);
    if (!driver_ && line_ && road()) {
        along_ += glide_ * float(seconds);
        std::array<float, 3> f{};
        const auto p = line_->at(along_, &f);
        const auto hit = road()->cast({p[0], p[1] + 3, p[2]}, {0, -1, 0}, 10);
        sim_->place(hit ? hit->point : sim::V3{p[0], p[1], p[2]}, {f[0], 0, f[2]});
        car_at_ = gr::Mat4::from(sim_->model_matrix());
        steer_input_ = c.steer; // (the steering wheel still turns)
        glide_time_ += seconds;
        if (timer_) timer_->step(glide_time_, p[0], p[2], 0);
        place_parts();
        return;
    }
    steer_input_ = c.steer;
    sim_time_ += seconds;
    // The other cars meanwhile, on their own threads, by as many steps.
    if (field_) {
        int steps = 0;
        for (double t = sim_time_; t >= sim::CarSim::kStep; t -= sim::CarSim::kStep) ++steps;
        if (net_race_ && net_ && !net_ended_) { // (the other players' cars seen by the AI's drivers)
            std::vector<sim::Field::Seeing> also;
            const double now = net_->session_ms();
            for (Remote& r : remotes_)
                if (r.id >= 0 && r.id < kAiId && r.remote.known()) {
                    const sim::CarState s = r.remote.at(now);
                    also.push_back({s.position, s.velocity, s.rotation.matrix().column(2)});
                }
            field_->see_also(std::move(also));
        }
        field_->start(steps, sim_.get());
        if (driver_) driver_->see(field_->player_sees());
    }
    const double net_now = net_ ? net_->session_ms() : 0;
    while (sim_time_ >= sim::CarSim::kStep) {
        if (driver_) {
            const bool horn = c.horn;
            if (held()) c = driver_->wait(*sim_, race_ && race_->phase() == race::Phase::Lights); // with the others
            else c = driver_->step(*sim_);
            c.horn = horn;
            steer_input_ = c.steer, throttle_ = c.throttle, brake_ = c.brake;
        }
        if ((race_ || net_race_) && held()) { // (the engine may be revved: the automatic clutch stays down until the start)
            c.brake = 1, c.reverse = false;
            if (c.auto_clutch) c.clutch = 1;
        }
        sim_->step(c);
        keep_sane();
        ++physics_steps_;
        if (traffic_) step_loose_traffic(net_ ? net_now - (sim_time_ - sim::CarSim::kStep) * 1000 : 0), touch_traffic(seconds - sim_time_ + sim::CarSim::kStep);
        if (net_) net_controls_ = c, touch_players(net_now - (sim_time_ - sim::CarSim::kStep) * 1000);
        if (field_) field_->beside();
        sim_time_ -= sim::CarSim::kStep;
        if (timer_) {
            const sim::CarState& s = sim_->state();
            int off = 0;
            for (size_t i = 0; i < 4; ++i) {
                const sim::WheelState& w = s.wheels[i];
                if (w.contact && w.surface >= 0 && road()) wheel_off_[i] = !road()->surface(w.surface).valid_track;
                off += wheel_off_[i];
            }
            timer_->step(s.time, s.position.x, s.position.z, off);
        }
        if (const sim::CarState& s = sim_->state(); s.impact > 0) {
            if (s.impact > sound_hit_.speed) sound_hit_ = {s.impact, s.impact_angle, s.impact_point, s.impact_by_car};
            if (keep_steps_ && s.impact > feel_hit_.speed) feel_hit_ = {s.impact, side_of(s.impact_point)};
            sim_->clear_impact();
        }
        if (keep_steps_) {
            feel::WheelStep w;
            for (int i = 0; i < 2; ++i)
                w.travel_speed[i] = float(sim_->state().wheels[size_t(i)].travel_speed), w.contact[i] = sim_->state().wheels[size_t(i)].contact;
            w.abs_release = sim_->abs_releasing();
            if (wheel_steps_.size() >= size_t(1 / sim::CarSim::kStep)) wheel_steps_.erase(wheel_steps_.begin());
            wheel_steps_.push_back(w);
        }
    }
    keep_best();
    car_at_ = gr::Mat4::from(sim_->model_matrix());
    place_parts();
    if (traffic_) {
        const sim::CarState& s = sim_->state();
        traffic::Focus f;
        f.position = {float(s.position.x), float(s.position.y), float(s.position.z)};
        f.velocity = {float(s.velocity.x), float(s.velocity.y), float(s.velocity.z)};
        for (size_t i = 0; i < traffic_slot_.size(); ++i) // the wrecks: gone round, queued behind
            if (wreck(traffic_slot_[i]) && traffic_bodies_[i]) {
                const sim::CarState& w = traffic_bodies_[i]->state();
                f.others.push_back({{float(w.position.x), float(w.position.y), float(w.position.z)},
                                    {float(w.velocity.x), float(w.velocity.y), float(w.velocity.z)}});
            }
        // Driving together: the others' cars (kept behind; none put on near them), and none of ours put on in the first
        // moments, while the others' come.
        if (net_ && !net_ended_ && traffic_shared_)
            for (const Remote& r : remotes_)
                if (r.id >= 0 && r.remote.known()) {
                    const net::CarSnapshot& s = r.remote.newest();
                    f.players.push_back({r.id, {float(s.position.x), float(s.position.y), float(s.position.z)},
                                         {float(s.velocity.x), float(s.velocity.y), float(s.velocity.z)}});
                }
        const bool settling = net_ && traffic_shared_ && double(physics_steps_) * sim::CarSim::kStep < 1.5;
        traffic_->step(seconds, settling ? nullptr : &f);
        place_traffic(seconds);
        tell_traffic(seconds);
    }
    if (field_) {
        const Uint64 t0 = SDL_GetTicksNS();
        field_->finish();
        field_times_.waited += double(SDL_GetTicksNS() - t0) * 1e-6, field_times_.work += field_->work() * 1e3, ++field_times_.frames;
        place_field();
        if (race_ && !net_race_) step_race(seconds);
    }
    step_players(seconds);
    // Racing together: the referee by the session clock (the lights at the same moment on every machine).
    if (net_race_ && net_) {
        if (!net_ended_) step_net_race(seconds);
        if (const double t = (net_->session_ms() - net_race_go_) / 1000; race_ && racing_line_ && t > net_race_clock_)
            step_race(t - net_race_clock_), net_race_clock_ = t;
    }
}

static_assert(MultiplayerOptions{}.port == net::kDefaultPort);

std::vector<Drive::OnlinePlayer> Drive::online_players() const {
    std::vector<OnlinePlayer> out;
    if (!net_ || net_ended_) return out;
    out.push_back({net_->me().name, session_.car, true, net_->host(), false, -1});
    for (const Remote& r : remotes_) {
        if (r.id < 0 || r.id >= kAiId) continue; // (a race's AI cars are no players)
        OnlinePlayer p{r.name, r.car_name, false, r.id == 0, r.stand_in, -1};
        // The round trip we know: the host's to each guest; a guest's to the host.
        if (const auto info = net_->link(r.id); info && (net_->host() || r.id == 0)) p.ping_ms = int(std::lround(info->rtt_ms));
        out.push_back(std::move(p));
    }
    std::stable_sort(out.begin(), out.end(), [](const OnlinePlayer& a, const OnlinePlayer& b) { return a.host > b.host; });
    return out;
}

std::string Drive::lobby_code() const { return net_ ? net_->code() : std::string(); }

sim::V3 Drive::race_car_position(const RaceCar& c, bool& known) const {
    known = false;
    if (c.field >= 0 && field_ && size_t(c.field) < field_->size()) return known = true, field_->car(size_t(c.field)).state().position;
    for (const Remote& r : remotes_)
        if (r.id == c.remote && c.remote >= 0 && r.shown && r.body) return known = true, r.body->state().position;
    return {};
}

void Drive::step_net_race(double seconds) {
    if (!net_->host()) return;
    const double now = net_->session_ms();
    // The AI cars named to the others at once (theirs read while the grid fills), then their states 20 times a second.
    if (!race_ai_named_) {
        race_ai_named_ = true;
        for (const net::race_wire::Ai& a : race_ai_) net_->send_message(net::race_wire::ai(a), true);
    }
    if (field_ && !net_->others().empty()) {
        net_race_send_ -= seconds;
        if (net_race_send_ <= 0) {
            net_race_send_ = std::max(net_race_send_ + 1.0 / 20, 0.0);
            std::vector<std::pair<int, net::CarSnapshot>> cars;
            for (size_t i = 0; i < field_->size(); ++i)
                cars.push_back({int(i), net::snapshot(field_->car(i), field_->driver(i).controls(), lights_on_, now)});
            for (const gt3r::Bytes& b : net::race_wire::cars(cars)) net_->send_message(b, false);
        }
    }
    if (race_) return;
    // The start: once every player's car is here (its states come) and a moment more, or after a minute without some.
    net_race_wait_ += seconds;
    bool all = true;
    for (const Remote& r : remotes_)
        if (r.id >= 0 && r.id < kAiId && !r.remote.known()) all = false;
    if (!(all && net_race_wait_ >= 2) && net_race_wait_ < 60) return;
    const net::race_wire::Start s{net_race_laps_, race_seed_, now + 3000, int(race_ai_.size())};
    net_->send_message(net::race_wire::start(s), true);
    begin_net_race(s);
}

void Drive::begin_net_race(const net::race_wire::Start& s) {
    if (race_ || !racing_line_) return;
    // The referee's cars: ours, the players' by their ids, the AI cars by their numbers (the field's on the host).
    std::vector<RaceCar> cars;
    std::vector<std::string> names{net_->me().name};
    std::vector<const Remote*> players;
    for (const Remote& r : remotes_)
        if (r.id >= 0 && r.id < kAiId) players.push_back(&r);
    std::sort(players.begin(), players.end(), [](const Remote* a, const Remote* b) { return a->id < b->id; });
    for (const Remote* r : players) cars.push_back({-1, r->id}), names.push_back(r->name);
    if (field_)
        for (size_t i = 0; i < field_->size(); ++i) cars.push_back({int(i), -1}), names.push_back(i < race_ai_.size() ? race_ai_[i].name : "");
    else
        for (int i = 0; i < s.ai; ++i) {
            cars.push_back({-1, kAiId + i});
            const auto r = std::find_if(remotes_.begin(), remotes_.end(), [&](const Remote& x) { return x.id == kAiId + i; });
            names.push_back(r != remotes_.end() ? r->car_name : "");
        }
    race_cars_ = std::move(cars), race_names_ = std::move(names);
    race_ = std::make_unique<race::Race>(race::Options{s.laps, race_cars_.size() + 1, racing_line_->length(), 1.0});
    race_->restart(s.seed);
    race_along_.assign(race_->size(), -1), race_went_ = false, race_place_ = 0, race_change_ = 0, race_beside_ = 0, player_along_ = -1;
    net_race_go_ = s.time, net_race_clock_ = 0, race_me_told_ = false;
    std::printf("race: %d laps, %zu cars (%zu players), the lights in %.1f s\n", s.laps, race_->size(), players.size() + 1,
                (s.time - net_->session_ms()) / 1000 + 1.0);
}

void Drive::hear_race_message(int from, gt3r::ByteSpan body) {
    namespace wire = net::race_wire;
    const double now = net_->session_ms();
    const bool host_said = from == 0 && !net_->host();
    switch (body[0]) {
    case wire::kRaceAi:
        if (const auto a = wire::read_ai(body); a && host_said)
            if (std::none_of(remotes_.begin(), remotes_.end(), [&](const Remote& r) { return r.id == kAiId + a->index; }))
                add_player(net::Player{kAiId + a->index, a->name, a->car, a->skin});
        return;
    case wire::kRaceStart:
        if (const auto s = wire::read_start(body, now); s && host_said) begin_net_race(*s);
        return;
    case wire::kRaceCars:
        if (!host_said) return;
        for (const auto& [i, s] : wire::read_cars(body))
            for (Remote& r : remotes_)
                if (r.id == kAiId + i) r.remote.receive(s, now);
        return;
    case wire::kRaceFinish:
        if (const auto f = wire::read_finish(body); f && race_ && (!f->ai || from == 0)) {
            const int id = f->ai ? kAiId + f->who : f->who;
            for (size_t i = 0; i < race_cars_.size(); ++i)
                if (race_cars_[i].remote == id) {
                    race_->told_finish(i + 1, f->time, f->line, f->best);
                    std::printf("race: %s finished, %.3f s from the start (told), P%d here\n", race_names_[i + 1].c_str(), f->time, race_->car(i + 1).position);
                }
        }
        return;
    default: return;
    }
}

void Drive::add_player(const net::Player& p) {
    // The host's traffic to each newcomer: its lanes (theirs must be the same) and density ("off": none).
    if (net_->host()) send_traffic(net::traffic_wire::setup(traffic_ ? traffic_->signature() : 0, traffic_ ? traffic_density_ : "off"), true);
    conditions_told_.reset(); // (the host's conditions to it with the next step)
    OtherCar c{net_car_, net_skin_};
    // (looked for as the host's files are: on the Quest our cars' folder is a document tree's, content://..., which
    // std::filesystem can't see into)
    const std::string theirs = net_car_.substr(0, net_car_.find_last_of('/') + 1) + p.car;
    if (!p.car.empty() && net_car_.find('/') != std::string::npos && gt3r::host_is_directory(theirs)) {
        c.car = theirs;
        c.skin = !p.skin.empty() && gt3r::host_is_directory(theirs + "/skins/" + p.skin) ? p.skin : "";
    } else {
        std::printf("multiplayer: warning: %s drives %s, which isn't among our cars: ours stands in for it\n", p.name.c_str(),
                    p.car.c_str());
    }
    Remote r;
    r.id = p.id, r.name = p.name, r.car = p.car, r.stand_in = c.car == net_car_ && p.car != base_name(net_car_);
    if (const auto bytes = gt3r::read_host_file(c.car + "/ui/ui_car.json"))
        r.car_name = ac::ui_json_name(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (r.stand_in || r.car_name.empty()) r.car_name = p.car;
    sound::Mixer* mixer = sound_ ? mixer_.get() : nullptr;
    r.coming = std::async(std::launch::async, [c, o = net_cars_, mixer, game = game_folder_] {
        Remote::Arrival a;
        a.cars = OtherCars::load({c}, o);
        if (a.cars && mixer) a.sound = sound::CarSound::load(c.car, *mixer, game, true);
        return a;
    });
    remotes_.push_back(std::move(r));
}

void Drive::arrive_players() {
    for (Remote& r : remotes_) {
        if (!r.coming.valid() || r.coming.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        Remote::Arrival a = r.coming.get();
        if (r.id < 0 || !a.cars || !road()) continue; // (gone meanwhile, or its car couldn't be read)
        a.cars->place(0, *road(), start_pos_, start_fwd_);
        if (a.cars->size() == 0) continue;
        r.cars = std::move(a.cars);
        texture_bytes_ += r.cars->texture_bytes();
        if (const auto spec = r.cars->spec(0)) r.body = std::make_unique<sim::CarSim>(*spec, *road());
        if (sound_ && a.sound) r.sound = std::move(a.sound);
        if (gpu_) {
            // (before a streamed track's items, which take theirs out by moving the last into their places)
            const auto add = [&] { r.cars->upload(*gpu_, items_), r.uploaded = true, r.cars->hide(0, items_); };
            if (stream_) stream_->add_before(items_, add);
            else add();
        }
    }
}

void Drive::touch_players(double ms) {
    const sim::V3 ours = sim_->state().position;
    for (Remote& r : remotes_) {
        if (!r.shown || !r.body) continue;
        const sim::V3 d = r.remote.newest().position - ours;
        if (d.x * d.x + d.z * d.z > 40.0 * 40.0) continue; // (not near: not moved each step)
        r.body->set_state(r.remote.at(ms));
        const bool hit = physics_steps_ - r.touched >= long(0.5 / sim::CarSim::kStep);
        if (const double approach = net::touch_remote(*sim_, *r.body, r.remote, ms, hit); approach >= 0) {
            if (hit && approach > 0.5) std::printf("multiplayer: touched %s at %.1f m/s\n", r.name.c_str(), approach);
            r.touched = physics_steps_;
        }
    }
}

void Drive::step_players(double seconds) {
    if (!net_ || net_ended_) return;
    const double now = net_->session_ms();
    const auto remote_of = [&](int id) -> Remote* {
        for (Remote& r : remotes_)
            if (r.id == id) return &r;
        return nullptr;
    };
    const auto gone = [&](Remote& r) {
        if (r.uploaded) r.cars->hide(0, items_);
        if (r.sound) r.sound->silence(), r.heard = false;
        r.shown = false, r.id = -1;
    };
    net_->poll(
        [&](int id, const net::CarSnapshot& s) {
            if (Remote* r = remote_of(id)) r->remote.receive(s, now);
        },
        [&](int id) {
            if (Remote* r = remote_of(id)) {
                std::printf("multiplayer: %s left\n", r->name.c_str());
                gone(*r);
            }
            if (traffic_) traffic_->adopt(id); // (their traffic ours, not gone from before us)
        },
        [&](const net::Player& p) { add_player(p); }, [&](int from, gt3r::ByteSpan body) { hear_traffic_message(from, body); });
    arrive_players();
    if (net_->over()) {
        std::printf("multiplayer: %s; %s\n", net_->over_reason().c_str(), net_back_ ? "back to the lobby" : "driving on alone");
        for (Remote& r : remotes_) {
            if (traffic_ && r.id >= 0) traffic_->adopt(r.id);
            gone(r);
        }
        if (traffic_) traffic_->adopt(0);
        net_ended_ = true;
        return;
    }
    share_conditions(seconds);
    // Ours to the others, 30 times a second.
    net_send_wait_ -= seconds;
    if (net_send_wait_ <= 0) {
        net_->send_state(net::snapshot(*sim_, net_controls_, own_lights_on(), now));
        net_send_wait_ = std::max(net_send_wait_ + 1.0 / 30, 0.0);
    }
    // Theirs drawn where they are now.
    for (Remote& r : remotes_) {
        if (r.id < 0 || !r.body || !r.uploaded || !r.remote.known()) continue;
        r.body->set_state(r.remote.at(now));
        r.cars->move(0, *r.body, r.remote.newest().brake > kBrakeLit, r.remote.newest().lights, road(), items_);
        r.shown = true;
    }
    clear_start();
    net_report_wait_ -= seconds;
    if (net_report_wait_ <= 0) {
        net_report_wait_ = 2;
        // Each car's newest state's age by the session clock, and the link it comes over (the host's, to a guest).
        std::string line;
        char one[160];
        for (const Remote& r : remotes_) {
            if (r.id < 0 || r.id >= kAiId) continue;
            if (r.remote.known()) std::snprintf(one, sizeof one, "%s%s %.0f ms old", line.empty() ? "" : ", ", r.name.c_str(), now - r.remote.newest().time);
            else std::snprintf(one, sizeof one, "%s%s not heard yet", line.empty() ? "" : ", ", r.name.c_str());
            line += one;
            if (const auto info = net_->link(r.id); info && net_->host())
                std::snprintf(one, sizeof one, " (%.0f ms round trip, %.1f%% lost)", info->rtt_ms, info->loss * 100), line += one;
        }
        if (const auto info = net_->link(0); info && !net_->host())
            std::snprintf(one, sizeof one, "; to the host %.0f ms round trip, %.1f%% lost", info->rtt_ms, info->loss * 100), line += one;
        // The traffic: ours and the others' (docs/MULTIPLAYER.md "Traffic").
        if (traffic_ && traffic_shared_) {
            int ours = 0, theirs = 0, wrecks = 0;
            for (const traffic::Car& c : traffic_->cars()) (c.owner < 0 ? ours : theirs)++;
            for (const uint32_t s : traffic_slot_) wrecks += s == kTheirWreck;
            std::snprintf(one, sizeof one, "; traffic %d ours, %d theirs%s", ours, theirs, wrecks ? (", " + std::to_string(wrecks) + " of their wrecks").c_str() : "");
            line += one;
        }
        if (!line.empty()) std::printf("multiplayer: %s\n", line.c_str());
    }
}

// Ours where another player's car is, as we come in (its place the same as ours: two who start in the same pit box, a
// track without places): ours moved to the first of the track's places no one is near, else back along where it faces,
// a car's length and more at a time. Once, when every player's state has come, and only while ours stands where it began.
void Drive::clear_start() {
    if (start_cleared_ || !sim_ || net_race_) return;
    const sim::V3 at = sim_->state().position;
    const auto flat = [](sim::V3 a, gr::Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); };
    if (sim_time_ > 30 || flat(at, start_pos_) > 2) { // (driven off: nothing to clear)
        start_cleared_ = true;
        return;
    }
    std::vector<sim::V3> theirs;
    for (Remote& r : remotes_) {
        if (r.id < 0 || r.id >= kAiId) continue;
        if (!r.remote.known()) return; // (not all here yet)
        theirs.push_back(r.remote.newest().position);
    }
    if (theirs.empty() && sim_time_ < 5) return; // (the others' cars on their way)
    start_cleared_ = true;
    const auto free = [&](gr::Vec3 p) {
        return std::all_of(theirs.begin(), theirs.end(), [&](sim::V3 t) { return std::hypot(t.x - p.x, t.z - p.z) > 3.5; }); // (closer: the cars overlap; pit boxes are 4.6 m apart)
    };
    if (free(start_pos_)) return;
    std::optional<StartPlace> to;
    for (const StartPlace& s : start_places_)
        if (!to && free(s.position)) to = s;
    // (ground there as where we began has it: within 5 m over it; none asked where we began without any)
    const auto ground_at = [&](gr::Vec3 p) { return road() && sim::ground_under(*road(), {p.x, p.y + 5, p.z}).has_value(); };
    const bool ground_here = ground_at(start_pos_);
    for (int k = 1; !to && k <= 8; ++k) {
        const gr::Vec3 back = start_pos_ - start_fwd_ * (8.0f * float(k));
        if (free(back) && (!ground_here || ground_at(back))) to = StartPlace{back, start_fwd_, std::to_string(k * 8) + " m back"};
    }
    if (!to) return;
    std::printf("multiplayer: another player is where we start: ours moved to %s\n", to->name.c_str());
    start_pos_ = to->position, start_fwd_ = to->forward;
    reset();
}

bool Drive::held() const {
    if (net_race_ && !race_) return true; // (until the host says when the lights are)
    if (race_) return !race_->started();
    return field_ && sim_ && sim_->state().time < kGridHold;
}

void Drive::step_race(double seconds) {
    const double length = racing_line_->length(), start = race_start_;
    const auto round = [&](double along) { return std::fmod(std::fmod(along - start, length) + length, length); };
    const sim::V3 me = sim_->state().position;
    std::vector<double> along(race_->size());
    // (the player's place on the line kept from frame to frame, as a driver's is)
    player_along_ = player_along_ < 0 ? racing_line_->find(me) : racing_line_->near(me, player_along_);
    along[0] = round(player_along_);
    for (size_t i = 0; i < race_cars_.size() && i + 1 < along.size(); ++i) {
        RaceCar& c = race_cars_[i];
        if (c.field >= 0) {
            along[i + 1] = round(field_->driver(size_t(c.field)).along());
            continue;
        }
        bool known = false;
        const sim::V3 p = race_car_position(c, known);
        if (!known) {
            along[i + 1] = -1; // (not counted until seen)
            continue;
        }
        c.along = c.along < 0 ? racing_line_->find(p) : racing_line_->near(p, c.along);
        along[i + 1] = round(c.along);
    }
    race_along_ = along;
    race_->step(seconds, along);
    record_race();
    if (field_ && race_->phase() == race::Phase::Lights) field_->ready();
    if (race_->started() && !race_went_) {
        if (field_) field_->go();
        race_went_ = true;
    }
    // Racing together: each finish said by the car's owner (ours; the host its AI cars').
    if (net_race_ && net_ && !net_ended_) {
        const auto tell = [&](size_t k, bool ai, int who) {
            const race::Car& c = race_->car(k);
            net_->send_message(net::race_wire::finish({ai, who, c.finish, int(std::lround(c.distance / length)), c.best}), true);
        };
        if (race_->car(0).finished && !race_me_told_) race_me_told_ = true, tell(0, false, net_->me().id);
        if (net_->host())
            for (size_t i = 0; i < race_cars_.size(); ++i)
                if (RaceCar& c = race_cars_[i]; c.field >= 0 && !c.told && race_->car(i + 1).finished && !race_->car(i + 1).estimated)
                    c.told = true, tell(i + 1, true, c.field);
    }
    // Past the flag the player drives on a while, then all fades to black: the light and the sky going to none, and a
    // black fog closing in from the distance.
    if (race_->car(0).finished && !race_told_)
        race_told_ = true, std::printf("race: the player finished P%d, %.3f s from the start, %.1f s of the drive\n", race_->car(0).position,
                                       race_->car(0).finish, sim_->state().time);
    apply_fades();
    // Places gained or lost, shown a while.
    const int place = race_->car(0).position;
    if (race_->started() && race_place_ > 0 && place != race_place_) race_change_ += race_place_ - place, race_change_until_ = race_->time() + 4;
    if (race_->time() > race_change_until_) race_change_ = 0;
    race_place_ = place;
    // A car beside the player: the nearest whose side overlaps the player's.
    race_beside_ = 0;
    double nearest = 1e9;
    const sim::M3 R = sim_->state().rotation.matrix();
    for (const RaceCar& c : race_cars_) {
        bool known = false;
        const sim::V3 at = race_car_position(c, known);
        if (!known) continue;
        const sim::V3 d = at - me;
        const double x = sim::dot(d, R.column(0)), z = sim::dot(d, R.column(2));
        if (std::fabs(z) < 4.2 && std::fabs(x) > 1.0 && std::fabs(x) < 4.0 && std::fabs(d.y) < 2 && std::fabs(x) < nearest)
            nearest = std::fabs(x), race_beside_ = x > 0 ? -1 : 1;
    }
}

// The traffic as heard (docs/TRAFFIC.md): the nearest few within reach, each from its kind's recordings as a race's other
// car is, its engine's speed from its own speed through its gears (moved without physics, it has no engine of its own):
// up a gear past a shift point that rises with how hard it pulls away, down below one, its throttle from its pull.
void Drive::hear_players(const sound::Listener& listener, double dt) {
    constexpr float kReach = 150; // m
    for (Remote& r : remotes_) {
        if (!r.sound) continue;
        const sim::V3& p = r.body ? r.body->state().position : sim::V3{};
        if (!r.shown || !r.body || gr::length(gr::Vec3{float(p.x), float(p.y), float(p.z)} - listener.position) > kReach) {
            if (r.heard) r.sound->silence(), r.heard = false;
            continue;
        }
        const gr::Mat4 at = gr::Mat4::from(r.body->model_matrix());
        const net::CarSnapshot& s = r.remote.newest();
        sound::CarSoundState o = sound_state(*r.body, s.throttle, s.brake, gr::normalize(at.transform_point({0, 0, 1}) - at.transform_point({0, 0, 0})), nullptr);
        r.sound->update(o, listener, dt), r.heard = true;
    }
}

void Drive::hear_traffic(const sound::Listener& listener, double dt) {
    if (traffic_sounds_.empty() || !traffic_) return;
    constexpr float kReach = 120; // m
    const auto& cars = traffic_->cars();
    std::unordered_map<uint32_t, size_t> car_of;
    for (size_t k = 0; k < cars.size(); ++k) car_of[cars[k].id] = k;
    auto v3 = [](const sim::V3& p) { return gr::Vec3{float(p.x), float(p.y), float(p.z)}; };
    std::vector<std::pair<float, size_t>> near;
    for (size_t i = 0; i < traffic_sounds_.size() && i < traffic_slot_.size(); ++i) {
        if (!traffic_sounds_[i] || !traffic_slot_[i]) continue;
        if (wreck(traffic_slot_[i])) {
            if (!traffic_bodies_[i]) continue;
            if (const float d = gr::length(v3(traffic_bodies_[i]->state().position) - listener.position); d < kReach) near.push_back({d, i});
            continue;
        }
        if (!car_of.count(traffic_slot_[i])) continue;
        const auto& p = cars[car_of[traffic_slot_[i]]].position;
        if (const float d = gr::length(gr::Vec3{p[0], p[1], p[2]} - listener.position); d < kReach) near.push_back({d, i});
    }
    std::sort(near.begin(), near.end());
    near.resize(std::min(near.size(), heard_));
    std::vector<char> heard(traffic_sounds_.size(), 0);
    for (const auto& n : near) heard[n.second] = 1;
    for (size_t i = 0; i < traffic_sounds_.size(); ++i) {
        if (!traffic_sounds_[i]) continue;
        if (!heard[i]) {
            if (traffic_heard_[i]) traffic_sounds_[i]->silence(), traffic_heard_[i] = 0;
            continue;
        }
        if (wreck(traffic_slot_[i])) { // a wreck, by its physics (or as its machine sends it)
            const sim::CarSim& car = *traffic_bodies_[i];
            const gr::Mat4 at = gr::Mat4::from(car.model_matrix());
            const double brake = double(physics_steps_ - traffic_loose_at_[i]) * sim::CarSim::kStep > 0.6 ? 0.8 : 0.0;
            sound::CarSoundState o = sound_state(car, 0, brake, gr::normalize(at.transform_point({0, 0, 1}) - at.transform_point({0, 0, 0})), nullptr);
            traffic_sounds_[i]->update(o, listener, dt), traffic_heard_[i] = 1;
            continue;
        }
        const traffic::Car& c = cars[car_of[traffic_slot_[i]]];
        const auto spec = traffic_cars_->spec(i);
        if (!spec || spec->gears.empty()) continue;
        const sim::CarSpec& sp = *spec;
        const double radius = std::max(0.2f, sp.rear.tyre.radius);
        const double wheel_rpm = c.speed / radius * 60 / 6.283185307179586;
        const double pull = std::clamp(double(c.accel) / 2.5, 0.0, 1.0);
        const double idle = sp.idle_rpm, top = sp.limiter_rpm > idle ? sp.limiter_rpm : idle + 6000;
        const double up = idle + (top - idle) * (0.4 + 0.45 * pull), down = idle + (top - idle) * 0.18;
        int& gear = traffic_gear_[i];
        gear = std::clamp(gear, 1, int(sp.gears.size()));
        auto rpm_in = [&](int g) { return wheel_rpm * sp.gears[size_t(g - 1)] * sp.final_drive; };
        if (gear < int(sp.gears.size()) && rpm_in(gear) > up) ++gear;
        else if (gear > 1 && rpm_in(gear) < down) --gear;
        sound::CarSoundState o;
        o.rpm = std::clamp(rpm_in(gear), idle, top);
        o.gear = c.speed > 0.3f ? gear : 0;
        o.throttle = c.braking ? 0.0 : 0.18 + 0.8 * pull;
        o.brake = c.braking ? std::clamp(-double(c.accel) / 8.5, 0.0, 1.0) : 0.0;
        o.limiter_rpm = sp.limiter_rpm;
        o.speed_kmh = c.speed * 3.6, o.drivetrain_kmh = o.speed_kmh;
        const gr::Vec3 at{c.position[0], c.position[1], c.position[2]}, fwd{c.forward[0], c.forward[1], c.forward[2]};
        o.velocity = fwd * c.speed, o.forward = fwd;
        o.center = at, o.front_axle = at + fwd * 1.3f, o.rear_axle = at - fwd * 1.3f;
        for (size_t w = 0; w < 4; ++w) {
            sound::WheelSoundState& ws = o.wheels[w];
            ws.hub = w < 2 ? o.front_axle : o.rear_axle, ws.contact = true, ws.load_share = 1, ws.rolling_kmh = o.speed_kmh;
        }
        traffic_sounds_[i]->update(o, listener, dt), traffic_heard_[i] = 1;
    }
}

void Drive::place_traffic(double seconds) {
    if (!traffic_cars_) return;
    const auto& cars = traffic_->cars();
    // Slots whose car is gone are free; a car without one takes the first free one (none free: not drawn).
    std::unordered_map<uint32_t, size_t> car_of;
    for (size_t k = 0; k < cars.size(); ++k) car_of[cars[k].id] = k;
    std::vector<char> drawn(cars.size(), 0);
    for (size_t i = 0; i < traffic_slot_.size(); ++i) {
        uint32_t& id = traffic_slot_[i];
        if (id == kLoose) { // a wreck: cleared 300 m behind the player
            const sim::V3 d = traffic_bodies_[i]->state().position - sim_->state().position;
            if (d.x * d.x + d.z * d.z > 300.0 * 300.0) {
                id = 0;
                if (net_ && traffic_shared_) send_traffic(net::traffic_wire::id(net::traffic_wire::kWreckGone, traffic_wreck_id_[i]), true);
            }
            continue;
        }
        if (id == kTheirWreck) { // another's: cleared when they say, or not heard from a while
            if (!net_ || net_->session_ms() - traffic_wreck_heard_[i] > traffic::Traffic::kHeardFor * 1000) id = 0;
            continue;
        }
        if (id) {
            if (const auto it = car_of.find(id); it != car_of.end()) drawn[it->second] = 1;
            else id = 0;
        }
    }
    // Its look: a free slot (its kind) and the skin it wears, the look least seen among the cars round it (each within
    // 250 m counted by its nearness; one of the same kind in another skin a quarter of that).
    std::vector<size_t>& kind_of = traffic_kind_;
    if (kind_of.size() != traffic_slot_.size()) { // (once)
        std::map<std::string, size_t> kinds;
        kind_of.resize(traffic_slot_.size());
        for (size_t i = 0; i < kind_of.size(); ++i) kind_of[i] = kinds.emplace(traffic_cars_->folder(i), kinds.size()).first->second;
    }
    const auto slot_at = [&](size_t i) -> std::array<float, 3> {
        if (wreck(traffic_slot_[i])) {
            if (!traffic_bodies_[i]) return {1e9f, 0, 1e9f};
            const sim::V3 p = traffic_bodies_[i]->state().position;
            return {float(p.x), float(p.y), float(p.z)};
        }
        return cars[car_of[traffic_slot_[i]]].position;
    };
    for (size_t k = 0; k < cars.size(); ++k) {
        if (drawn[k]) continue;
        // Driving together: its look by its number, the same everywhere (when a slot of its kind is free).
        if (net_ && traffic_shared_ && slot_for(cars[k].id) < traffic_slot_.size()) continue;
        struct Near {
            size_t look, kind;
            float weight;
        };
        std::vector<Near> round;
        for (size_t i = 0; i < traffic_slot_.size(); ++i) {
            if (!traffic_slot_[i]) continue;
            const std::array<float, 3> p = slot_at(i);
            const float d = std::hypot(p[0] - cars[k].position[0], p[2] - cars[k].position[2]);
            if (d < 250) round.push_back({traffic_cars_->look(i), kind_of[i], 1 - d / 250});
        }
        size_t best_slot = traffic_slot_.size(), best_look = 0;
        float best = 0;
        std::vector<char> kind_tried(traffic_slot_.size(), 0);
        for (size_t i = 0; i < traffic_slot_.size(); ++i) {
            if (traffic_slot_[i] || kind_tried[kind_of[i]]) continue; // (a free slot of each kind)
            kind_tried[kind_of[i]] = 1;
            for (const size_t look : traffic_cars_->looks(i)) {
                float seen = 0;
                for (const Near& n : round) seen += n.look == look ? n.weight : n.kind == kind_of[i] ? n.weight * 0.25f : 0;
                // Ties (none round) broken by the seed, the car and the look.
                const unsigned h = (traffic_seed_ * 2654435761u) ^ (cars[k].id * 2246822519u) ^ (unsigned(look) * 3266489917u);
                seen += float((h ^ (h >> 15)) % 1024) * 1e-6f;
                if (best_slot == traffic_slot_.size() || seen < best) best_slot = i, best_look = look, best = seen;
            }
        }
        if (best_slot == traffic_slot_.size()) break; // none free
        traffic_slot_[best_slot] = cars[k].id, traffic_turn_[best_slot] = 0;
        traffic_cars_->wear(best_slot, best_look, items_);
    }
    if (!traffic_drawn_) return; // (the slots taken all the same: heard and touched without a picture)
    const sim::Ground* ground = road();
    for (size_t i = 0; i < traffic_slot_.size(); ++i) {
        if (!traffic_slot_[i]) {
            traffic_cars_->hide(i, items_);
            continue;
        }
        if (wreck(traffic_slot_[i])) {
            if (traffic_bodies_[i] && (traffic_slot_[i] == kLoose || traffic_wreck_remote_[i].known()))
                traffic_cars_->move(i, *traffic_bodies_[i], true, lights_on_, ground, items_);
            else
                traffic_cars_->hide(i, items_);
            continue;
        }
        const traffic::Car& c = cars[car_of[traffic_slot_[i]]];
        // Its wheels on the road under the lane (a lane runs about half a metre up; where the road isn't loaded, that).
        const sim::V3 at{c.position[0], c.position[1], c.position[2]};
        sim::V3 forward{c.forward[0], c.forward[1], c.forward[2]};
        float camber = c.camber;
        const auto hit = ground ? ground->cast(at + sim::V3{0, 1.5, 0}, {0, -1, 0}, 4) : std::nullopt;
        sim::V3 on = hit ? hit->point : at - sim::V3{0, 0.5, 0};
        // Near enough to be seen as it sits: on the road under each of its four wheels, the plane through them its
        // lean and pitch (the lane's camber and slope are the recording's, not the road's: on a crowned road or over a
        // crest a wheel sank into it).
        const auto& wheels = traffic_cars_->wheels(i);
        const sim::V3 d = at - sim_->state().position;
        if (hit && wheels[0].z != 0 && d.x * d.x + d.z * d.z < 150.0 * 150.0) {
            const sim::V3 z = sim::normalize(sim::V3{forward.x, 0, forward.z}), x{z.z, 0, -z.x};
            std::array<sim::V3, 4> under;
            int found = 0;
            for (size_t w = 0; w < 4; ++w) {
                const sim::V3 spot = on + x * double(wheels[w].x) + z * double(wheels[w].z);
                if (const auto h = ground->cast(spot + sim::V3{0, 1.5, 0}, {0, -1, 0}, 3)) under[w] = h->point, ++found;
            }
            if (found == 4) {
                sim::V3 n = sim::cross(under[1] - under[2], under[0] - under[3]); // RF - LR across LF - RR
                if (n.y < 0) n = n * -1.0;
                if (const double nl = sim::length(n); nl > 1e-6 && n.y / nl > 0.7) {
                    n = n * (1 / nl);
                    const sim::V3 mid = (under[0] + under[1] + under[2] + under[3]) * 0.25;
                    on.y = mid.y - (n.x * (on.x - mid.x) + n.z * (on.z - mid.z)) / n.y; // the plane, under its middle
                    forward = sim::normalize(forward - n * sim::dot(forward, n));
                    const sim::V3 fz = sim::normalize(sim::V3{forward.x, 0, forward.z}), fx{fz.z, 0, -fz.x};
                    const sim::V3 fy = sim::cross(forward, sim::normalize(fx));
                    camber = float(std::atan2(-sim::dot(n, fx), sim::dot(n, fy)));
                }
            }
        }
        traffic_turn_[i] = std::fmod(traffic_turn_[i] + c.speed * float(seconds) / 0.31f, 6.2831853f);
        traffic_cars_->move_to(i, on, forward, camber, traffic_turn_[i], c.braking, lights_on_, ground, items_);
    }
}

bool Drive::sane(const sim::CarState& s) {
    const double v = sim::length(s.velocity), w = sim::length(s.angular_velocity);
    return std::isfinite(s.position.x + s.position.y + s.position.z + v + w) && v < 120 && w < 50;
}

void Drive::keep_sane() {
    const sim::CarState& s = sim_->state();
    if (sane(s)) {
        bool on = false;
        for (const sim::WheelState& w : s.wheels) on = on || w.contact;
        if (on && physics_steps_ % 50 == 0) good_place_ = s.position, good_forward_ = s.rotation.matrix() * sim::V3{0, 0, 1}, have_good_place_ = true;
        return;
    }
    // Gone wild (not a number, or flung faster than any car goes): the drive would show nothing but the sky, or throw
    // the car about. Put back where it last was on its wheels, at rest.
    SDL_Log("physics: the car went wild at (%.1f, %.1f, %.1f); put back", s.position.x, s.position.y, s.position.z);
    const sim::V3 at = have_good_place_ ? good_place_ : sim::V3{start_pos_.x, start_pos_.y, start_pos_.z};
    const sim::V3 fwd = have_good_place_ ? good_forward_ : sim::V3{start_fwd_.x, start_fwd_.y, start_fwd_.z};
    if (stream_) stream_->wait(at, {at});
    sim_->place(at, fwd);
}

void Drive::step_loose_traffic(double ms) {
    for (size_t i = 0; i < traffic_slot_.size(); ++i) {
        if (traffic_slot_[i] == kTheirWreck && traffic_bodies_[i] && traffic_wreck_remote_[i].known()) {
            traffic_bodies_[i]->set_state(traffic_wreck_remote_[i].at(ms)); // (where its machine has it)
            continue;
        }
        if (traffic_slot_[i] != kLoose || !traffic_bodies_[i]) continue;
        // Its driver, shaken: off the throttle at once, on the brakes after a moment.
        sim::Controls c;
        c.brake = double(physics_steps_ - traffic_loose_at_[i]) * sim::CarSim::kStep > 0.6 ? 0.8 : 0.0;
        traffic_bodies_[i]->step(c);
        if (!sane(traffic_bodies_[i]->state())) { // (a wreck gone wild: gone)
            SDL_Log("traffic: a wreck's physics went wild; cleared");
            traffic_slot_[i] = 0;
        }
    }
}

void Drive::touch_traffic(double since) {
    if (!traffic_cars_ || !road()) return;
    const auto& cars = traffic_->cars();
    // What moves by its own physics: the player's car and the loose ones (npos: the player's).
    constexpr size_t kPlayer = ~size_t(0);
    struct Body {
        sim::CarSim* sim;
        size_t slot;
        bool loose;
        uint32_t id = 0; // a traffic car's
        sim::V3 forward;
        float speed = 0;
    };
    std::vector<Body> bodies{{sim_.get(), kPlayer, true}};
    for (size_t i = 0; i < traffic_slot_.size(); ++i)
        if (wreck(traffic_slot_[i]) && traffic_bodies_[i] && (traffic_slot_[i] == kLoose || traffic_wreck_remote_[i].known()))
            bodies.push_back({traffic_bodies_[i].get(), i, true});
    const size_t moving = bodies.size();
    // The traffic's cars near any of those: each a body of its kind's physics stood where the traffic has it.
    for (size_t i = 0; i < traffic_slot_.size(); ++i) {
        if (!traffic_slot_[i] || wreck(traffic_slot_[i])) continue;
        const auto it = std::find_if(cars.begin(), cars.end(), [&](const traffic::Car& c) { return c.id == traffic_slot_[i]; });
        if (it == cars.end()) continue;
        const traffic::Car& c = *it;
        // Where it is now: on along its way since the traffic's step.
        const sim::V3 fwd{c.forward[0], c.forward[1], c.forward[2]};
        const sim::V3 at = sim::V3{c.position[0], c.position[1], c.position[2]} + fwd * (double(c.speed) * since);
        bool near = false;
        for (size_t k = 0; k < moving && !near; ++k) {
            const sim::V3 d = at - bodies[k].sim->state().position;
            near = d.x * d.x + d.z * d.z < 12.0 * 12.0 && std::fabs(d.y) < 4;
        }
        if (!near) continue;
        const auto spec = traffic_cars_->spec(i);
        if (!spec) continue;
        if (!traffic_bodies_[i]) traffic_bodies_[i] = std::make_unique<sim::CarSim>(*spec, *road());
        sim::CarSim& body = *traffic_bodies_[i];
        body.place(at - sim::V3{0, 0.5, 0}, fwd);
        body.set_motion(fwd * double(c.speed), {});
        bodies.push_back({&body, i, false, c.id, fwd, c.speed});
    }
    if (bodies.size() < 2) return;
    std::vector<sim::Footprint> prints(bodies.size());
    for (size_t k = 0; k < bodies.size(); ++k) sim::footprint(*bodies[k].sim, prints[k]);
    // Each pair with one of them moving by its physics (the traffic's own keep apart by the traffic).
    std::vector<sim::Contact> contacts;
    std::vector<std::pair<size_t, size_t>> who;
    for (size_t x = 0; x < moving; ++x)
        for (size_t y = x + 1; y < bodies.size(); ++y) {
            const sim::V3 d = bodies[y].sim->state().position - bodies[x].sim->state().position;
            if (d.x * d.x + d.z * d.z > 9.0 * 9.0) continue;
            const sim::Touch t = sim::touch(prints[x], prints[y], (bodies[x].sim->state().position.y + bodies[y].sim->state().position.y) / 2);
            if (t.count > 0) contacts.push_back({bodies[x].sim, bodies[y].sim, t}), who.push_back({x, y});
        }
    if (contacts.empty()) return;
    sim::solve(contacts);
    std::vector<size_t> released;
    for (size_t n = 0; n < contacts.size(); ++n) {
        const sim::Contact& k = contacts[n];
        // A hit: a touch after half a second without one, of either car's slot.
        bool hit = k.approach > 0;
        for (const size_t b : {who[n].first, who[n].second})
            if (const size_t slot = bodies[b].slot; slot != kPlayer) {
                hit = hit && physics_steps_ - traffic_touched_[slot] >= 50;
                traffic_touched_[slot] = physics_steps_;
            }
        for (const size_t b : {who[n].first, who[n].second}) {
            const Body& body = bodies[b];
            if (body.loose) {
                body.sim->touched(k.touch.points[0], k.touch.normal, k.approach, k.slide, hit);
                continue;
            }
            // A traffic car hit at 1 m/s or more is the traffic's no more: from here on its own physics has it (a wreck
            // the traffic goes round), from where the touch leaves it. A lighter touch gives its speed along its way back.
            const float after = float(sim::dot(body.sim->state().velocity, body.forward));
            if (hit && k.approach >= 1.0) {
                SDL_Log("traffic: hit at %.0f km/h, the traffic car (%.0f km/h) loose", k.approach * 3.6, body.speed * 3.6);
                body.sim->touched(k.touch.points[0], k.touch.normal, k.approach, k.slide, hit);
                released.push_back(b);
            } else {
                traffic_->bump(body.id, after, false);
                // (another's: its owner told, whose it is to drive on)
                if (const traffic::Car* c = traffic_->car(body.id); c && c->owner >= 0 && net_ && traffic_shared_)
                    send_traffic(net::traffic_wire::bump(body.id, after, false), true);
            }
        }
    }
    for (const size_t b : released) {
        const Body& body = bodies[b];
        if (wreck(traffic_slot_[body.slot])) continue;
        traffic_->forget(body.id);
        traffic_slot_[body.slot] = kLoose, traffic_loose_at_[body.slot] = physics_steps_, traffic_wreck_id_[body.slot] = body.id;
        // Driving together: ours from here on, a wreck the others are sent as a player's car.
        if (net_ && traffic_shared_) send_traffic(net::traffic_wire::id(net::traffic_wire::kLoose, body.id), true);
    }
}

void Drive::send_traffic(const gt3r::Bytes& body, bool reliable) {
    if (net_ && !net_ended_) net_->send_message(body, reliable);
}

size_t Drive::slot_for(uint32_t id) {
    const size_t none = traffic_slot_.size();
    if (traffic_kind_.size() != traffic_slot_.size() || traffic_kind_folders_.empty()) return none;
    uint32_t h = id * 2654435761u;
    h ^= h >> 15, h *= 2246822519u, h ^= h >> 13;
    const size_t want = h % traffic_kind_folders_.size();
    for (size_t i = 0; i < traffic_slot_.size(); ++i) {
        if (traffic_slot_[i] || traffic_kind_[i] != want) continue;
        const std::vector<size_t> looks = traffic_cars_->looks(i);
        if (looks.empty()) return none;
        traffic_slot_[i] = id, traffic_turn_[i] = 0;
        traffic_cars_->wear(i, looks[(h >> 16) % looks.size()], items_);
        return i;
    }
    return none;
}

void Drive::tell_traffic(double seconds) {
    if (!net_ || net_ended_ || !traffic_ || !traffic_shared_) return;
    namespace wire = net::traffic_wire;
    const double now = net_->session_ms();
    for (const auto& [to, told] : traffic_->given()) send_traffic(wire::give(to, told, now), true);
    if (std::vector<uint32_t> gone = traffic_->gone(); !gone.empty())
        for (size_t at = 0; at < gone.size(); at += 250)
            send_traffic(wire::ids({gone.begin() + std::ptrdiff_t(at), gone.begin() + std::ptrdiff_t(std::min(at + 250, gone.size()))}), true);
    // Ours: all twice a second, those with news at once (each tenth of a second at most).
    traffic_tell_wait_ -= seconds, traffic_news_wait_ -= seconds;
    const bool all = traffic_tell_wait_ <= 0;
    if (all || traffic_news_wait_ <= 0) {
        if (all) traffic_tell_wait_ = 0.5;
        traffic_news_wait_ = 0.1;
        for (const gt3r::Bytes& b : wire::cars(traffic_->to_tell(all), now)) send_traffic(b, false);
    }
    // Our wrecks, as a player's car, 15 times a second.
    traffic_wreck_wait_ -= seconds;
    if (traffic_wreck_wait_ <= 0) {
        traffic_wreck_wait_ = 1.0 / 15;
        for (size_t i = 0; i < traffic_slot_.size(); ++i)
            if (traffic_slot_[i] == kLoose && traffic_bodies_[i]) {
                sim::Controls c;
                c.brake = double(physics_steps_ - traffic_loose_at_[i]) * sim::CarSim::kStep > 0.6 ? 0.8 : 0.0;
                send_traffic(wire::wreck(traffic_wreck_id_[i], net::snapshot(*traffic_bodies_[i], c, lights_on_, now)), false);
            }
    }
}

net::conditions_wire::Conditions Drive::conditions_now() const {
    net::conditions_wire::Conditions c;
    c.made = has_made_weather(), c.rain = made_rain_, c.cover = made_cover_, c.fog_km = fog_km(), c.wind = wind(), c.storm = storm();
    c.hours = hours_, c.time = net_->session_ms(), c.time_speed = float(time_speed_);
    c.wetness = rain_.wetness, c.water = rain_.water;
    if (traffic_) c.density = traffic_density_;
    return c;
}

void Drive::share_conditions(double seconds) {
    if (!net_->host()) return;
    namespace wire = net::conditions_wire;
    const wire::Conditions now = conditions_now();
    // Sent when the host changes them (the time of day moved by more than its clock does), and every 10 s.
    bool changed = !conditions_told_;
    if (const auto& t = conditions_told_) {
        const double drift = std::abs(wire::hours_at(*t, now.time) - now.hours);
        changed = t->made != now.made || t->rain != now.rain || t->cover != now.cover || t->fog_km != now.fog_km || t->wind != now.wind ||
                  t->storm != now.storm || t->time_speed != now.time_speed || t->density != now.density || std::min(drift, 24 - drift) > 0.01;
    }
    conditions_wait_ -= seconds;
    if (!changed && conditions_wait_ > 0) return;
    if (!net_->others().empty() && !net_->send_message(wire::pack(now), true)) return;
    conditions_told_ = now, conditions_wait_ = 10;
}

void Drive::take_conditions(const net::conditions_wire::Conditions& c) {
    namespace wire = net::conditions_wire;
    const auto differs = [](float a, float b) { return std::abs(a - b) > 1e-4f; };
    if (c.made && has_made_weather()) {
        if (differs(made_rain_, c.rain)) set_made_rain(c.rain);
        if (differs(made_cover_, c.cover)) set_made_cover(c.cover);
        if (differs(fog_km(), c.fog_km)) set_fog_km(c.fog_km);
        if (differs(wind(), c.wind)) set_wind(c.wind);
        if (differs(storm(), c.storm)) set_storm(c.storm);
    }
    const double h = wire::hours_at(c, net_->session_ms()), off = std::abs(h - hours_);
    if (std::min(off, 24 - off) > 0.01) set_hours(h); // (more than half a minute off)
    set_time_speed(c.time_speed);
    // What builds up, kept with the host's.
    if (std::abs(rain_.wetness - c.wetness) > 0.05f) rain_.wetness = c.wetness;
    if (std::abs(rain_.water - c.water) > 0.05f) rain_.water = c.water;
    if (traffic_ && traffic_shared_ && !c.density.empty() && c.density != traffic_density_) set_traffic_density(c.density);
    if (!conditions_shared_) std::printf("multiplayer: the host's conditions taken\n"), std::fflush(stdout);
    conditions_shared_ = true;
}

void Drive::hear_traffic_message(int from, gt3r::ByteSpan body) {
    namespace wire = net::traffic_wire;
    if (body.empty()) return;
    const double now = net_->session_ms();
    if (body[0] >= net::race_wire::kRaceAi && body[0] <= net::race_wire::kRaceFinish) return hear_race_message(from, body);
    if (body[0] == net::conditions_wire::kConditions) { // (the host's alone; not traffic)
        if (const auto c = net::conditions_wire::read(body, now); c && from == 0 && !net_->host()) take_conditions(*c);
        return;
    }
    if (body[0] == wire::kSetup) {
        const auto s = wire::read_setup(body);
        if (!s || !traffic_ || from != 0) return;
        if (s->density == "off" || s->signature != traffic_->signature()) {
            if (traffic_shared_)
                std::printf("multiplayer: %s; our traffic alone\n", s->density == "off" ? "the host drives without traffic"
                                                                                         : "the host's traffic lanes are not ours");
            traffic_shared_ = false;
            return;
        }
        if (s->density != traffic_density_) set_traffic_density(s->density);
        return;
    }
    if (!traffic_ || !traffic_shared_) return;
    switch (body[0]) {
    case wire::kCars:
        if (const auto c = wire::read_cars(body, now))
            for (const traffic::Told& t : c->told) traffic_->hear(t, from, std::max(now - c->time, 0.0) / 1000);
        break;
    case wire::kGive:
        if (const auto g = wire::read_give(body, now))
            traffic_->hear(g->told, g->to == net_->me().id ? -1 : g->to, std::max(now - g->time, 0.0) / 1000);
        break;
    case wire::kGone:
        for (const uint32_t id : wire::read_ids(body))
            if (const traffic::Car* c = traffic_->car(id); c && c->owner >= 0) traffic_->forget(id);
        break;
    case wire::kBump:
        if (const auto b = wire::read_bump(body))
            if (const traffic::Car* c = traffic_->car(b->id); c && c->owner < 0) traffic_->bump(b->id, b->speed, b->stop);
        break;
    case wire::kLoose:
        if (const auto id = wire::read_id(body)) {
            // Theirs now, a wreck: the slot that showed it shows it on, as they send it.
            for (size_t i = 0; i < traffic_slot_.size(); ++i)
                if (traffic_slot_[i] == *id) {
                    traffic_slot_[i] = kTheirWreck, traffic_wreck_id_[i] = *id, traffic_wreck_remote_[i] = {};
                    traffic_wreck_heard_[i] = now;
                }
            traffic_->forget(*id);
        }
        break;
    case wire::kWreck:
        if (const auto w = wire::read_wreck(body)) {
            size_t slot = traffic_slot_.size();
            for (size_t i = 0; i < traffic_slot_.size(); ++i)
                if (traffic_slot_[i] == kTheirWreck && traffic_wreck_id_[i] == w->first) slot = i;
            if (slot == traffic_slot_.size()) { // (one we didn't show: in its look, if a slot is free)
                const sim::V3 d = w->second.position - sim_->state().position;
                if (d.x * d.x + d.z * d.z > 600.0 * 600.0 || (slot = slot_for(w->first)) == traffic_slot_.size()) break;
                traffic_slot_[slot] = kTheirWreck, traffic_wreck_id_[slot] = w->first, traffic_wreck_remote_[slot] = {};
            }
            if (!traffic_bodies_[slot] && road())
                if (const auto spec = traffic_cars_->spec(slot)) traffic_bodies_[slot] = std::make_unique<sim::CarSim>(*spec, *road());
            traffic_wreck_remote_[slot].receive(w->second, now), traffic_wreck_heard_[slot] = now;
            if (traffic_bodies_[slot]) traffic_bodies_[slot]->set_state(traffic_wreck_remote_[slot].at(now));
        }
        break;
    case wire::kWreckGone:
        if (const auto id = wire::read_id(body))
            for (size_t i = 0; i < traffic_slot_.size(); ++i)
                if (traffic_slot_[i] == kTheirWreck && traffic_wreck_id_[i] == *id) traffic_slot_[i] = 0;
        break;
    default:
        break;
    }
}

void Drive::place_field() {
    for (size_t i = 0; i < field_cars_.size(); ++i)
        others_->move(field_cars_[i], field_->car(i), field_->driver(i).controls().brake > kBrakeLit, lights_on_, road(), items_);
}

Drive::FieldTimes Drive::take_field_times() {
    FieldTimes t = std::exchange(field_times_, {});
    if (t.frames) t.work /= t.frames, t.waited /= t.frames;
    return t;
}

float Drive::side_of(const sim::V3& point) const {
    if (!sim_) return 0;
    const sim::CarState& s = sim_->state();
    const sim::V3 body = s.rotation.matrix().transposed() * (point - s.position);
    const double half = std::max(double(sim_->spec().inertia_box[0]) / 2, 0.1);
    return float(std::clamp(body.x / half, -1.0, 1.0)); // (the body's x: to its left)
}

// What an instrument shows: rpm, speed_kmh, speed_mph, boost_bar, fuel_l, water_c, gear; none (a needle kept for later)
// its least.
double Drive::gauge_value(const std::string& input) const {
    if (!sim_) return 0;
    const sim::CarState& s = sim_->state();
    if (input == "rpm") return s.rpm();
    if (input == "speed_kmh") return std::fabs(sim_->forward_speed()) * 3.6;
    if (input == "speed_mph") return std::fabs(sim_->forward_speed()) * 3.6 / 1.609344;
    if (input == "boost_bar") return s.boost;
    if (input == "fuel_l") return fuel_l_;
    if (input == "water_c") return kWaterC;
    if (input == "gear") return s.gear;
    return -1e9;
}

void Drive::place_parts() {
    if (!car_ || items_.size() < car_item_ + 1 + car_->parts.size()) return;
    items_[car_item_].placement = car_at_;
    const bool hands = held_ || pad_steering_.hands_off();
    const float lock = hands && wheel_lock_ > 0 ? wheel_lock_ : sim_ ? sim_->spec().steer_lock : 0.0f;
    const float wheel_turn = float(steer_input_) * lock * kPi / 180;
    // The steering wheel's turn (about its column, through its pivot), for it and what sits on it.
    gr::Mat4 wheel = car_at_;
    for (const CarPart& p : car_->parts)
        if (p.kind == CarPart::SteeringWheel) {
            // A right turn (input +) turns the wheel's top to the driver's right.
            const float h = wheel_turn * 0.5f, s = std::sin(h);
            wheel = car_at_ * gr::translate(p.pivot) * gr::rotate_quat(std::cos(h), p.axis.x * s, p.axis.y * s, p.axis.z * s) *
                    gr::translate(-p.pivot);
            break;
        }
    if (sim_) max_rpm_ = std::max(max_rpm_, sim_->state().rpm());
    // The lamps: the brake lamps lit while the brake pedal is pressed, the lights with the sun low (or as the driver
    // switched them).
    const bool braking = sim_ && brake_ > kBrakeLit, lit = own_lights_on();
    if (!car_->lamps_of.empty()) ac::lamp_glow(car_->gauges.lamps, car_->lamps_of, braking, lit, car_->glow);
    for (CarPart& p : car_->parts)
        if (!p.lamps_of.empty()) ac::lamp_glow(car_->gauges.lamps, p.lamps_of, braking, lit, p.glow);
    for (size_t i = 0; i < car_->parts.size(); ++i) {
        CarPart& p = car_->parts[i];
        render::ForwardRenderer::Item& item = items_[car_item_ + 1 + i];
        gr::Mat4& at = item.placement;
        const gr::Mat4& base = p.on_wheel ? wheel : car_at_;
        if (p.kind == CarPart::SteeringWheel) {
            at = wheel;
            continue;
        }
        if (p.kind == CarPart::Needle || p.kind == CarPart::NeedleMax) {
            // About its own z axis by the instrument's angle: + turns it clockwise seen from behind it.
            const ac::Needle& n = car_->gauges.needles[size_t(p.gauge)];
            const double v = p.kind == CarPart::NeedleMax ? max_rpm_ : gauge_value(n.input);
            const float a = (v < -1e8 ? n.angle(n.min_value) : n.angle(float(v))) * kPi / 180, h = a * 0.5f, s = std::sin(h);
            at = base * gr::translate(p.pivot) * gr::rotate_quat(std::cos(h), p.axis.x * s, p.axis.y * s, p.axis.z * s) *
                 gr::translate(-p.pivot);
            continue;
        }
        if (p.kind == CarPart::Lamp) {
            at = base;
            const ac::Instrument& in = car_->gauges.instruments[size_t(p.gauge)];
            const double v = gauge_value(in.input);
            // Lit from its value on; an [LED_n]'s blinking (half of each period lit) from its blink value on.
            const bool blinking = in.blink_hz > 0 && v >= in.blink_from && std::fmod(sim_time_ * in.blink_hz, 1.0) >= 0.5;
            item.hidden = !sim_ || v < p.lamp_from || blinking;
            continue;
        }
        if (p.kind == CarPart::MirrorCabin) {
            at = car_at_;
            continue;
        }
        if (p.kind == CarPart::Wiper) {
            // (Parked: as the model has it, not as the animation's first frame.)
            at = p.wipe.empty() || wiper_phase_ <= 0 ? car_at_ : car_at_ * p.wipe[size_t(wiper_phase_ * double(p.wipe.size())) % p.wipe.size()];
            continue;
        }
        if (p.kind == CarPart::Readout) {
            at = base;
            const ac::Instrument& in = car_->gauges.instruments[size_t(p.gauge)];
            const std::string text = sim_ || in.input.empty() ? ac::readout_text(in, gauge_value(in.input)) : std::string();
            ac::readout_show(in, p.readout_first, text, p.shown);
            continue;
        }
        if (!sim_) {
            at = car_at_;
            continue;
        }
        const sim::WheelState& w = sim_->state().wheels[size_t(p.corner)];
        const bool spins = p.kind != CarPart::Suspension, rises = p.kind != CarPart::Disc;
        const gr::Vec3 hub = p.pivot + gr::Vec3{0, rises ? float(w.travel) : 0.0f, 0};
        item.spins = spins;
        item.spin = gr::translate(p.pivot) * gr::rotate_x(spins ? float(w.turn) : 0.0f) * gr::translate(-p.pivot);
        at = car_at_ * gr::translate(hub) * gr::rotate_y(float(w.steer)) * gr::translate(-p.pivot) * item.spin;
    }
    car_->shadows.place(items_, car_->shadow_item, car_at_, sim_.get(), road());
}

gr::Vec3 Drive::car_position() const { return car_at_.transform_point({0, 0, 0}); }

gr::Vec3 Drive::car_heading() const {
    const gr::Vec3 f = car_at_.transform_point({0, 0, 1}) - car_position();
    const gr::Vec3 level = gr::normalize({f.x, 0, f.z});
    return gr::length(level) > 0.5f ? level : start_fwd_;
}

std::string Drive::lap_line() const {
    if (!timer_) return {};
    const hud::LapState& s = timer_->state();
    std::string out = s.out_lap() ? "out lap" : "lap " + std::to_string(s.lap) + "  " + hud::lap_time_text(s.time) + (s.valid ? "" : " x");
    if (s.delta) {
        char d[24];
        std::snprintf(d, sizeof d, "  %+.3f", *s.delta);
        out += d;
    }
    if (s.best) out += "  best " + hud::lap_time_text(s.best->time);
    if (s.last) out += "  last " + hud::lap_time_text(s.last->time) + (s.last->valid ? "" : " x");
    return out;
}

hud::Snapshot Drive::hud_values() const {
    hud::Snapshot v;
    v.session = session_;
    if (timer_) hud::fill_timing(v, timer_->state(), timer_->now());
    v.track.map = map_, v.track.mapped = map_ != nullptr;
    if (map_ && map_->area()) {
        const gr::Vec3 p = car_position(), f = car_heading();
        v.track.here = {p.x, p.z}, v.track.heading = {f.x, f.z};
        if (traffic_)
            for (const traffic::Car& c : traffic_->cars())
                if (std::hypot(c.position[0] - p.x, c.position[2] - p.z) < map_->radius * 1.1f) v.track.nearby.push_back({c.position[0], c.position[2]});
    }
    if (race_ && !race_along_.empty()) {
        hud::RaceValues& r = v.race;
        const race::Car& me = race_->car(0);
        const auto& order = race_->order();
        r.active = true;
        r.phase = me.finished ? "finished" : race_->started() ? "racing" : race_->phase() == race::Phase::Lights ? "lights" : "grid";
        r.lights = race_->lights(), r.position = me.position, r.cars = int(race_->size());
        r.lap = me.lap, r.laps = race_->laps(), r.final_lap = race_->started() && !me.finished && me.lap == r.laps;
        r.change = race_change_, r.finished = me.finished, r.finish_shown = me.finished && race_->time() - me.finish < 8;
        if (order[0] != 0) r.winner_gap = race_->gap(0, order[0], r.winner_laps);
        r.alongside = race_beside_;
        const int mine = me.position - 1;
        for (size_t p = 0; p < order.size(); ++p) {
            hud::StandingValues st;
            const size_t i = order[p];
            st.position = int(p) + 1, st.car = i < race_names_.size() ? race_names_[i] : "";
            if (p > 0) st.interval = race_->gap(i, order[p - 1], st.laps_down);
            st.me = i == 0, st.finished = race_->car(i).finished, st.lap = race_->car(i).lap;
            st.near = p == 0 || std::abs(int(p) - mine) <= 2;
            st.gap_before = st.near && p > 0 && !(p == 1 || std::abs(int(p) - 1 - mine) <= 2);
            r.standings.push_back(std::move(st));
        }
        const double length = racing_line_->length();
        for (size_t i = 1; i < race_along_.size(); ++i) v.track.others.push_back(race_along_[i] / length);
        v.track.leader = order[0] == 0 ? -1 : int(order[0]) - 1;
    }
    if (!sim_) return v;
    const sim::CarState& s = sim_->state();
    const sim::CarSpec& spec = sim_->spec();
    v.car.speed = line_ && glide_ > 0 ? double(glide_) : sim_->forward_speed(); // (gliding, the car is carried)
    v.car.gear = s.gear;
    v.car.rpm = s.rpm();
    v.car.limit_rpm = spec.limiter_rpm;
    v.car.shift_rpm = spec.shift_up_rpm > 0 ? spec.shift_up_rpm : 0.95 * spec.limiter_rpm; // (as the sim's own shifts)
    const double from = 0.85 * v.car.shift_rpm;
    v.car.shift_lights = v.car.shift_rpm > from ? std::clamp((v.car.rpm - from) / (v.car.shift_rpm - from), 0.0, 1.0) : 0;
    v.car.limiter = v.car.rpm >= spec.limiter_rpm - 50;
    v.inputs.throttle = throttle_, v.inputs.brake = brake_, v.inputs.clutch = std::clamp(1 - s.clutch, 0.0, 1.0);
    v.inputs.steer = std::clamp(steer_input_, -1.0, 1.0);
    if (std::abs(v.car.speed) > 3)
        for (const sim::WheelState& w : s.wheels) {
            if (!w.contact) continue;
            v.inputs.lock = v.inputs.lock || w.peak_x < -1;
            v.inputs.spin = v.inputs.spin || w.peak_x > 1;
        }
    return v;
}

std::string Drive::status_line() const {
    if (!sim_) return {};
    const sim::CarState& s = sim_->state();
    char line[160];
    std::snprintf(line, sizeof line, "%6.1f km/h  gear %s  %5.0f rpm  clutch %.2f", sim_->forward_speed() * 3.6,
                  s.gear < 0 ? "R" : s.gear == 0 ? "N" : std::to_string(s.gear).c_str(), s.rpm(), s.clutch);
    return line;
}

} // namespace openac::app
