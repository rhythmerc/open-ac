#include "drive.h"

#include "openac/sound/car_sound.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/instruments.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/formats/ac/picture.h"
#include "openac/formats/ac/track.h"
#include "openac/formats/ac/weather.h"
#include "openac/render/sky_visibility.h"
#include "openac/sim/car_spec.h"

#include "base/file.h"
#include "render/gpu_context.h"
#include "render/gpu_model.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <future>
#include <map>
#include <cstdlib>
#include <optional>

namespace gt3r::font_data { // (the engine's UI fonts, embedded: revisited::ui_fonts)
extern const unsigned char kBody[];
extern const std::size_t kBody_size;
} // namespace gt3r::font_data

namespace openac::app {

namespace gr = gt3r::render;

namespace {

constexpr float kPi = 3.14159265358979f;

std::string base_name(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

// A car folder's model: <folder>/<folder name>.kn5, else its first .kn5 that is not a lower detail level.
std::string car_model_file(const std::string& folder) {
    const std::string own = folder + "/" + base_name(folder) + ".kn5";
    if (gt3r::host_path_exists(own)) return own;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(folder))
        if (!e.dir && e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".kn5") == 0 && e.name.find("_lod") == std::string::npos &&
            e.name != "collider.kn5")
            return folder + "/" + e.name;
    return {};
}

// A skin folder's pictures by lower-case file name.
std::map<std::string, gt3r::Bytes> skin_pictures(const std::string& car, std::string skin, std::string& chosen) {
    std::map<std::string, gt3r::Bytes> out;
    const std::string dir = car + "/skins";
    if (skin.empty()) {
        std::vector<std::string> names;
        for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir))
            if (e.dir) names.push_back(e.name);
        std::sort(names.begin(), names.end());
        if (!names.empty()) skin = names.front();
    }
    chosen = skin;
    if (skin.empty()) return out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir + "/" + skin)) {
        if (e.dir) continue;
        std::string low = e.name;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (auto bytes = gt3r::read_host_file(dir + "/" + skin + "/" + e.name)) out[low] = std::move(*bytes);
    }
    return out;
}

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
};

struct Drive::CarPart {
    enum Kind { Wheel, Disc, Suspension, SteeringWheel, Needle, NeedleMax, Lamp, Readout };
    gt3r::scene::Model model;
    std::vector<render::MeshSurface> surfaces;
    gr::Vec3 pivot;
    gr::Vec3 axis{0, 0, 1}; // a steering wheel's column, pointing ahead
    int corner = 0;         // 0 LF, 1 RF, 2 LR, 3 RR
    Kind kind = Wheel;
    int gauge = -1;          // a needle's (Loaded::gauges.needles), a lamp's or readout's (gauges.instruments)
    float lamp_from = 0;     // a lamp: lit from this value on
    bool on_wheel = false;   // under the steering wheel (STEER_HR): turns with it
    std::vector<char> shown; // a readout: its glyphs drawn now (one per mesh)
    std::vector<std::vector<int>> readout_first; // a readout's first mesh per layout and place (ac::Readout::first)
};

struct Drive::Loaded {
    std::string name;
    std::vector<CarPart> parts;
    CarGauges gauges;
    gt3r::scene::Model model;
    std::vector<render::MeshSurface> surfaces;
    std::vector<ac::TrackPlace> places;
    std::array<float, 3> position{};
    std::vector<std::string> notes;
    std::string error;
    std::unique_ptr<sim::TrackCollision> collision; // its physical meshes (a track model's)
};

namespace {

std::unique_ptr<Drive::Loaded> load_kn5(const std::string& path, std::array<float, 3> position, const std::map<std::string, gt3r::Bytes>* replace,
                                        const std::vector<sim::Surface>* surfaces, bool car_parts, int max_picture,
                                        CarGauges gauges) {
    auto l = std::make_unique<Drive::Loaded>();
    l->name = base_name(path);
    l->position = position;
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) {
        l->error = "cannot be read";
        return l;
    }
    try {
        const ac::Kn5 kn5 = ac::Kn5::parse(*bytes);
        l->places = ac::track_places(kn5);
        ac::Kn5ModelOptions opt;
        opt.max_picture = max_picture;
        opt.replace = replace;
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
                if (const int root = kn5.find(name); root >= 0) split(root, Part::SteeringWheel, 0);
        }
        opt.take = &body;
        l->model = ac::kn5_model(kn5, opt, l->notes, &l->surfaces);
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

} // namespace

Drive::~Drive() { release_gpu(); }

bool Drive::start_sound() {
    if (!sim_ || car_folder_.empty()) return false;
    if (!mixer_) mixer_ = std::make_unique<sound::Mixer>(48000);
    if (!sound_) sound_ = sound::CarSound::load(car_folder_, *mixer_);
    if (sound_ && !output_) output_ = sound::AudioOutput::open(*mixer_);
    return sound_ && output_;
}

void Drive::stop_sound() {
    if (sound_) std::printf("sound: started %s\n", sound_->report().c_str());
    sound_.reset();
    output_.reset();
}

void Drive::update_sound(const sound::Listener& listener, bool inside) {
    if (!sound_ || !sim_) return;
    const sim::CarState& s = sim_->state();
    auto v = [](const sim::V3& p) { return gr::Vec3{float(p.x), float(p.y), float(p.z)}; };
    // Real time since the last call (the sound runs at the listener's pace, whatever the physics did).
    const auto now = std::chrono::steady_clock::now();
    const double dt = sound_clock_set_ ? std::chrono::duration<double>(now - sound_clock_).count() : 0.0;
    sound_clock_ = now, sound_clock_set_ = true;
    sound::CarSoundState st;
    st.rpm = s.rpm();
    st.throttle = throttle_, st.brake = brake_, st.horn = horn_;
    st.gear = s.gear, st.boost = s.boost;
    st.speed_kmh = sim_->speed() * 3.6;
    st.velocity = v(s.velocity);
    // The driven wheels' rims: the faster axle's (either may be the driven one).
    const sim::CarSpec& spec = sim_->spec();
    const double front = (std::fabs(s.wheels[0].omega) + std::fabs(s.wheels[1].omega)) / 2 * spec.front.tyre.radius;
    const double rear = (std::fabs(s.wheels[2].omega) + std::fabs(s.wheels[3].omega)) / 2 * spec.rear.tyre.radius;
    st.drivetrain_kmh = std::max(front, rear) * 3.6;
    st.center = v(s.position);
    st.front_axle = (v(s.wheels[0].hub) + v(s.wheels[1].hub)) * 0.5f;
    st.rear_axle = (v(s.wheels[2].hub) + v(s.wheels[3].hub)) * 0.5f;
    st.forward = gr::normalize(car_at_.transform_point({0, 0, 1}) - car_at_.transform_point({0, 0, 0}));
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
        o.surface = ground_ && w.contact && w.surface >= 0 ? ground_->surface(w.surface).sound : std::string();
        st.suspension_speed = std::max(st.suspension_speed, std::fabs(w.travel_speed));
    }
    st.body_touching = s.body_touching, st.body_point = v(s.body_point), st.body_slide_kmh = s.body_slide * 3.6;
    st.impact_kmh = s.impact * 3.6, st.impact_angle = s.impact_angle, st.impact_point = v(s.impact_point);
    sim_->clear_impact();
    st.inside = inside;
    sound_->update(st, listener, std::min(dt, 0.25));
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

std::unique_ptr<Drive> Drive::load(const DriveOptions& opt) {
    std::unique_ptr<Drive> d(new Drive);
    const Uint64 t0 = SDL_GetTicksNS();
    std::optional<ac::TrackLayout> layout;
    if (!opt.track.empty()) {
        layout = ac::track_layout(opt.track, opt.layout);
        if (!layout) {
            std::fprintf(stderr, "no track models in %s\n", opt.track.c_str());
            return nullptr;
        }
        std::printf("track %s%s%s: %zu models\n", base_name(opt.track).c_str(), layout->layout.empty() ? "" : " / ",
                    layout->layout.c_str(), layout->models.size());
    }
    // The surfaces: the game's own (system/data/surfaces.ini, three folders above a track's), then the track's.
    std::vector<sim::Surface> surfaces;
    std::vector<std::future<std::unique_ptr<Loaded>>> jobs;
    if (layout) {
        for (const std::string& f : {opt.track + "/../../../system/data/surfaces.ini", layout->data_dir() + "/surfaces.ini"})
            if (const auto text = gt3r::read_host_file(f)) sim::read_surfaces(std::string(text->begin(), text->end()), surfaces);
        std::printf("%zu surfaces\n", surfaces.size());
        for (const ac::TrackLayout::Model& m : layout->models)
            jobs.push_back(std::async(std::launch::async, load_kn5, layout->root + "/" + m.file, m.position,
                                      static_cast<const std::map<std::string, gt3r::Bytes>*>(nullptr), &surfaces, false, opt.max_picture,
                                      CarGauges{}));
    }
    const std::string car_file = opt.car.empty() ? std::string() : car_model_file(opt.car);
    if (!opt.car.empty() && car_file.empty()) {
        std::fprintf(stderr, "no car model in %s\n", opt.car.c_str());
        return nullptr;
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
            // The readouts' fonts: content/fonts/<FONT>.txt and its picture, beside the cars' folder; the UI's own font for
            // one the game does not have.
            gauges.fonts[""] = ac::readout_font_from_ttf(gt3r::ByteSpan(gt3r::font_data::kBody, gt3r::font_data::kBody_size));
            const std::string fonts = (std::filesystem::path(opt.car) / ".." / ".." / "fonts").lexically_normal().string();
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
                             static_cast<const std::vector<sim::Surface>*>(nullptr), true, opt.max_picture, std::move(gauges));
    }
    for (auto& j : jobs) d->track_.push_back(j.get());
    if (car_job) d->car_ = car_job->get();
    if (d->car_) {
        // The sky the car's body, cabin and parts (at rest) see past the car itself.
        const Uint64 t0 = SDL_GetTicksNS();
        std::vector<gt3r::scene::Model*> parts{&d->car_->model};
        for (CarPart& p : d->car_->parts) parts.push_back(&p.model);
        const size_t n = render::bake_sky_visibility(parts);
        std::printf("car's sky visibility: %zu vertices in %.2f s\n", n, double(SDL_GetTicksNS() - t0) * 1e-9);
    }
    size_t triangles = 0, textures = 0;
    for (const auto& l : d->track_) {
        if (!l->error.empty()) std::fprintf(stderr, "%s: %s\n", l->name.c_str(), l->error.c_str());
        for (const std::string& n : l->notes) std::printf("note: %s: %s\n", l->name.c_str(), n.c_str());
        const gr::ModelStats st = gr::model_stats(l->model);
        triangles += st.triangles, textures += st.textures;
        d->texture_bytes_ += picture_bytes(l->model);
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

    // What the car touches, and the car's physics.
    if (layout) {
        d->ground_ = std::make_unique<sim::TrackCollision>(surfaces);
        for (auto& l : d->track_)
            if (l->collision) d->ground_->merge(*l->collision), l->collision.reset();
        d->ground_->build();
        std::printf("collision: %zu triangles\n", d->ground_->triangles());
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
                std::printf("mirrors: %d meshes of the %zu mirrors.ini names\n", found, names.size());
            }
            if (const auto it = files->find("car.ini"); it != files->end()) {
                const ac::AcIni ini = ac::AcIni::parse(it->second);
                if (const auto e = ini.vec3("GRAPHICS", "DRIVEREYES")) d->eyes_ = {(*e)[0], (*e)[1], (*e)[2]};
                d->onboard_pitch_ = ini.number("GRAPHICS", "ON_BOARD_PITCH_ANGLE", 0) * kPi / 180;
            }
            if (d->ground_) {
                sim::CarSpec spec = sim::read_car_spec(*files, base_name(opt.car));
                for (const std::string& n : spec.notes) std::printf("note: physics: %s\n", n.c_str());
                d->sim_ = std::make_unique<sim::CarSim>(std::move(spec), *d->ground_);
                d->car_folder_ = opt.car;
            }
        } else {
            std::printf("note: %s has no data.acd or data folder: the car stands still\n", opt.car.c_str());
        }
    }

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
    const ac::TrackPlace* found = on_line ? &*on_line : nullptr;
    for (const auto& l : d->track_)
        for (const ac::TrackPlace& p : l->places)
            if (!found && p.name == opt.place) found = &p;
    for (const char* fallback : {"AC_START_0", "AC_PIT_0", "AC_HOTLAP_START_0"})
        for (const auto& l : d->track_)
            for (const ac::TrackPlace& p : l->places)
                if (!found && p.name == fallback) found = &p;
    d->start_fwd_ = {0, 0, 1};
    if (found) {
        const auto pos = found->position(), fwd = found->forward();
        d->start_pos_ = {pos[0], pos[1], pos[2]};
        d->start_fwd_ = gr::normalize({fwd[0], 0, fwd[2]});
        d->car_at_ = gr::Mat4::from(found->matrix); // row vectors (p x M) read column-major: the same placement
        std::printf("car at %s: (%.1f, %.1f, %.1f) facing (%.2f, %.2f, %.2f)\n", found->name.c_str(), double(pos[0]), double(pos[1]),
                    double(pos[2]), double(fwd[0]), double(fwd[1]), double(fwd[2]));
    } else if (!d->track_.empty()) {
        std::printf("no grid spot or pit box: the car at the origin\n");
    }
    // The mirrors' view: the game's settings (system/cfg/assetto_corsa.ini [MIRRORS], three folders above a car's).
    if (!opt.car.empty())
        if (const auto text = gt3r::read_host_file(opt.car + "/../../../system/cfg/assetto_corsa.ini")) {
            const ac::AcIni ini = ac::AcIni::parse(std::string(text->begin(), text->end()));
            d->mirror_.fov = ini.number("MIRRORS", "FOV", d->mirror_.fov);
            d->mirror_.far = ini.number("MIRRORS", "FAR_PLANE", d->mirror_.far);
        }
    // Without physics the model's lowest point on the place.
    if (d->car_) d->car_at_ = d->car_at_ * gr::translate({0, -d->car_->model.bounds_min[1], 0});
    d->reset();

    d->light_.sun_strength = 2.2f;
    d->light_.ambient = {0.55f, 0.62f, 0.72f};
    if (const auto sun = layout ? ac::track_sun(*layout, opt.sun_angle) : std::nullopt) d->light_.sun = {(*sun)[0], (*sun)[1], (*sun)[2]};
    if (!opt.weather.empty() && !opt.track.empty()) {
        std::filesystem::path track = std::filesystem::path(opt.track).lexically_normal();
        if (track.filename().empty()) track = track.parent_path();
        const std::string folder = (track.parent_path().parent_path() / "weather" / opt.weather).string();
        if (const auto w = ac::read_weather(folder)) {
            const float elevation = std::asin(std::clamp(gr::normalize(d->light_.sun).y, -1.0f, 1.0f)) * 57.2957795f;
            const ac::WeatherLight l = ac::weather_light(*w, elevation);
            auto vec = [](const std::array<float, 3>& a) { return gr::Vec3{a[0], a[1], a[2]}; };
            render::Lighting& lt = d->light_;
            lt.sun_strength = 1, lt.sun_color = vec(l.sun), lt.ambient = vec(l.ambient);
            lt.sky = {vec(l.horizon), vec(l.sky), vec(l.sun), vec(l.ambient), l.sky_fog};
            lt.fog = vec(l.fog);
            lt.fog_blend = l.fog_blend, lt.fog_distance = l.fog_distance;
            lt.sky.cloud_cover = w->clouds.cover, lt.sky.cloud_cutoff = w->clouds.cutoff, lt.sky.cloud_color = w->clouds.color;
            if (w->clouds.number > 0 && w->clouds.cover > 0)
                d->clouds_ = load_clouds(*w, (track.parent_path().parent_path() / "texture" / "clouds").string(),
                                         opt.cloud_seed ? opt.cloud_seed : unsigned(SDL_GetTicksNS() ^ (SDL_GetTicksNS() >> 32)) | 1u);
            std::printf("weather %s, the sun %.0f degrees up, %zu clouds\n", opt.weather.c_str(), double(elevation),
                        d->clouds_.quads.size());
        } else {
            std::printf("no weather %s: a plain sky\n", folder.c_str());
        }
    }
    if (opt.linear_lighting) {
        // The weather's colours are AC's, for lighting in display space. In linear light the fog's is decoded (the sky
        // is drawn from the display-space colours and decoded after), and the sun and the ambient light rebalanced:
        // scaled so the result comes closest to AC's picture (fitted on the Nordschleife's grid,
        // docs/formats/assetto_corsa.md "Light").
        constexpr float kSun = 1.56f, kAmbient = 0.15f;
        render::Lighting& lt = d->light_;
        auto decode = [](gr::Vec3 c) { return gr::Vec3{std::pow(c.x, 2.2f), std::pow(c.y, 2.2f), std::pow(c.z, 2.2f)}; };
        lt.linear = true;
        lt.sun_strength *= kSun, lt.ambient = lt.ambient * kAmbient;
        lt.fog = decode(lt.fog);
    }
    return d;
}

bool Drive::upload(gr::GpuContext& gpu) {
    release_gpu();
    // A model with no meshes (a part that only carries others) has nothing to upload and is not a failure.
    auto add = [&](gt3r::scene::Model& m, const gr::Mat4& at, const std::vector<render::MeshSurface>* s, bool moves = false) {
        const bool empty = m.meshes.empty();
        gpu_models_.push_back(std::make_unique<gr::GpuModel>(gpu, m));
        const gr::Vec3 lo{m.bounds_min[0], m.bounds_min[1], m.bounds_min[2]}, hi{m.bounds_max[0], m.bounds_max[1], m.bounds_max[2]};
        m = gt3r::scene::Model{}; // on the GPU now
        items_.push_back({gpu_models_.back().get(), at, s, moves, lo, hi});
        return empty || gpu_models_.back()->valid();
    };
    bool ok = true;
    for (auto& l : track_) ok = add(l->model, gr::translate({l->position[0], l->position[1], l->position[2]}), &l->surfaces) && ok;
    if (car_) {
        car_item_ = items_.size();
        ok = add(car_->model, car_at_, &car_->surfaces, true) && ok;
        for (CarPart& p : car_->parts) {
            ok = add(p.model, car_at_, p.surfaces.empty() ? nullptr : &p.surfaces, true) && ok;
            if (p.kind == CarPart::Readout) items_.back().shown = &p.shown;
        }
        place_parts();
    }
    return ok;
}

void Drive::release_gpu() {
    items_.clear();
    gpu_models_.clear();
}

void Drive::reset() {
    sim_time_ = 0, steer_input_ = 0, max_rpm_ = 0, held_ = false;
    pad_steering_.reset();
    if (sim_ && ground_) {
        const gr::Vec3 p = start_pos_;
        const auto hit = ground_->cast({p.x, p.y + 3, p.z}, {0, -1, 0}, 10);
        sim_->place(hit ? hit->point : sim::V3{p.x, p.y, p.z}, {start_fwd_.x, start_fwd_.y, start_fwd_.z});
        car_at_ = gr::Mat4::from(sim_->model_matrix());
    }
    place_parts();
}

void Drive::advance(const sim::Controls& input, double seconds, bool pad) {
    if (!sim_) return;
    sim::Controls c = input;
    if (pad && held_) pad_steering_.release(steer_input_); // the hands let go of the motion wheel
    held_ = !pad;
    c.steer = pad ? pad_steering_.update(input.steer, seconds, *sim_) : input.steer;
    throttle_ = std::clamp(input.throttle, 0.0, 1.0), brake_ = std::clamp(input.brake, 0.0, 1.0), horn_ = input.horn;
    if (line_ && ground_) {
        along_ += glide_ * float(seconds);
        std::array<float, 3> f{};
        const auto p = line_->at(along_, &f);
        const auto hit = ground_->cast({p[0], p[1] + 3, p[2]}, {0, -1, 0}, 10);
        sim_->place(hit ? hit->point : sim::V3{p[0], p[1], p[2]}, {f[0], 0, f[2]});
        car_at_ = gr::Mat4::from(sim_->model_matrix());
        place_parts();
        return;
    }
    steer_input_ = c.steer;
    sim_time_ += seconds;
    while (sim_time_ >= sim::CarSim::kStep) {
        sim_->step(c);
        sim_time_ -= sim::CarSim::kStep;
    }
    car_at_ = gr::Mat4::from(sim_->model_matrix());
    place_parts();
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
        at = car_at_ * gr::translate(hub) * gr::rotate_y(float(w.steer)) * gr::rotate_x(spins ? float(w.turn) : 0.0f) * gr::translate(-p.pivot);
    }
}

gr::Vec3 Drive::car_position() const { return car_at_.transform_point({0, 0, 0}); }

gr::Vec3 Drive::car_heading() const {
    const gr::Vec3 f = car_at_.transform_point({0, 0, 1}) - car_position();
    const gr::Vec3 level = gr::normalize({f.x, 0, f.z});
    return gr::length(level) > 0.5f ? level : start_fwd_;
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
