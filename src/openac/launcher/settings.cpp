#include "openac/launcher/settings.h"

#include "openac/base/json.h"
#include "openac/base/user_data.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace openac::launcher {

namespace {

using Mirrors = PlayerSettings::Mirrors;
using Msaa = PlayerSettings::Msaa;
using Reflections = PlayerSettings::Reflections;

constexpr Mirrors kMirrors[] = {Mirrors::Off, Mirrors::Basic, Mirrors::Perspective};
constexpr Msaa kMsaa[] = {Msaa::Off, Msaa::X2, Msaa::X4, Msaa::X8};
constexpr Reflections kReflections[] = {Reflections::Sky, Reflections::Low, Reflections::Medium, Reflections::High};

template <class T, size_t N> bool find_name(const std::string& name, const T (&all)[N], T& to) {
    for (const T v : all)
        if (name == name_of(v)) return to = v, true;
    return false;
}

} // namespace

const char* name_of(Mirrors m) { return m == Mirrors::Off ? "off" : m == Mirrors::Basic ? "basic" : "perspective"; }
const char* name_of(Msaa m) { return m == Msaa::X8 ? "8x" : m == Msaa::X4 ? "4x" : m == Msaa::X2 ? "2x" : "off"; }
const char* name_of(Reflections r) {
    return r == Reflections::High ? "high" : r == Reflections::Medium ? "medium" : r == Reflections::Low ? "low" : "sky";
}

bool from_name(const std::string& name, Mirrors& to) { return find_name(name, kMirrors, to); }
bool from_name(const std::string& name, Msaa& to) { return find_name(name, kMsaa, to); }
bool from_name(const std::string& name, Reflections& to) { return find_name(name, kReflections, to); }

bool set_setting(PlayerSettings& s, const std::string& key, const std::string& value) {
    const PlayerSettings before = s;
    if (key == "reset_assists") apply_assists(s, {});
    else if (key == "reset_view") { s.in_car = false; s.hud = true; s.mirrors = Mirrors::Basic; s.tutorial = false; s.enhanced_lighting = s.filmic = true; }
    else if (key == "reset_picture") { s.grass = s.sharpen = s.dynamic_resolution = s.space_warp = true; s.min_resolution = 50; s.enhanced_lighting = s.filmic = true; }
    else if (key == "reset_wheel") { const PlayerSettings d; s.wheel_degrees = d.wheel_degrees; s.motion_haptics = d.motion_haptics; s.stick_haptics = d.stick_haptics; }
    else if (key == "camera") s.in_car = value == "car";
    else if (key == "hud") s.hud = value == "on";
    else if (key == "tutorial") s.tutorial = value == "on";
    else if (key == "mirrors") from_name(value, s.mirrors);
    else if (key == "msaa") from_name(value, s.msaa);
    else if (key == "taa") { // (sharpening is for TAA's softness: on with it, off without)
        if (value == "off" || !s.taa) s.sharpen = value != "off";
        s.taa = value != "off";
    }
    else if (key == "reflections") from_name(value, s.reflections);
    else if (key == "grass") s.grass = value == "on";
    else if (key == "lighting" && (value == "vanilla" || value == "enhanced")) s.enhanced_lighting = value == "enhanced";
    else if (key == "tonemapping" && s.enhanced_lighting && (value == "filmic" || value == "neutral")) s.filmic = value == "filmic";
    else if (key == "sharpen") s.sharpen = value == "on";
    else if (key == "dynamic") s.dynamic_resolution = value == "on";
    else if (key == "least") s.min_resolution = std::clamp(std::atoi(value.c_str()), 50, 100);
    else if (key == "warp") s.space_warp = value == "on";
    else if (key == "transmission") s.manual = value == "manual";
    else if (key == "stick") s.stick_assist = std::clamp(std::atoi(value.c_str()), 0, 100);
    else if (key == "tc_level") s.aids.tc_level = std::clamp(std::atoi(value.c_str()), 0, 7);
    else if (key == "stability") s.aids.stability = std::clamp(std::atoi(value.c_str()), 0, 100);
    else if (key == "abs" || key == "tc") {
        if (const auto aid = sim::aid_named(value)) (key == "abs" ? s.aids.abs : s.aids.traction_control) = *aid;
    }
    return !(s == before);
}

PlayerSettings read_settings(const std::string& file, const PlayerSettings& fallback) {
    PlayerSettings s = fallback;
    const auto bytes = gt3r::read_host_file(file);
    if (!bytes) return s;
    const auto v = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!v) return s;
    const std::string& camera = (*v)["camera"].as_string();
    if (camera == "car" || camera == "behind") s.in_car = camera == "car";
    s.hud = (*v)["hud"].as_bool(s.hud);
    from_name((*v)["mirrors"].as_string(), s.mirrors);
    if (const std::string& old = (*v)["antialiasing"].as_string(); old == "taa") s.taa = true, s.msaa = Msaa::X2;
    else if (from_name(old, s.msaa)) s.taa = false;
    from_name((*v)["msaa"].as_string(), s.msaa);
    s.taa = (*v)["taa"].as_bool(s.taa);
    from_name((*v)["reflections"].as_string(), s.reflections);
    s.grass = (*v)["grass"].as_bool(s.grass);
    if (const std::string& l = (*v)["lighting"].as_string(); l == "vanilla" || l == "enhanced") s.enhanced_lighting = l == "enhanced";
    if (const std::string& t = (*v)["tonemapping"].as_string(); t == "filmic" || t == "neutral") s.filmic = t == "filmic";
    if (const std::string& t = (*v)["transmission"].as_string(); t == "auto" || t == "manual") s.manual = t == "manual";
    if (const auto aid = sim::aid_named((*v)["abs"].as_string())) s.aids.abs = *aid;
    if (const auto aid = sim::aid_named((*v)["tc"].as_string())) s.aids.traction_control = *aid;
    if ((*v)["tc_level"].is_number()) s.aids.tc_level = std::clamp(int((*v)["tc_level"].as_number()), 0, 7);
    if ((*v)["stability"].is_number()) s.aids.stability = std::clamp(int((*v)["stability"].as_number()), 0, 100);
    if ((*v)["stick_assist"].is_number()) s.stick_assist = std::clamp(int(std::lround((*v)["stick_assist"].as_number())), 0, 100);
    return s;
}

bool write_settings(const std::string& file, const PlayerSettings& s) {
    json::Value v;
    v.set("camera", s.in_car ? "car" : "behind"), v.set("hud", s.hud), v.set("mirrors", name_of(s.mirrors));
    v.set("msaa", name_of(s.msaa)), v.set("taa", s.taa), v.set("reflections", name_of(s.reflections)), v.set("grass", s.grass);
    v.set("lighting", s.enhanced_lighting ? "enhanced" : "vanilla"), v.set("tonemapping", s.filmic ? "filmic" : "neutral");
    v.set("transmission", s.manual ? "manual" : "auto"), v.set("abs", sim::aid_name(s.aids.abs)), v.set("tc", sim::aid_name(s.aids.traction_control));
    v.set("tc_level", double(s.aids.tc_level)), v.set("stability", double(s.aids.stability));
    v.set("stick_assist", double(s.stick_assist));
    const std::string text = v.write(2) + "\n";
    return replace_user_file(file, text);
}

SavedPreferences read_preferences(const std::string& file) {
    SavedPreferences p;
    const auto bytes = gt3r::read_host_file(file);
    if (!bytes) return p;
    const auto v = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!v || !v->is_object()) return p;
    p.downloaded_only = (*v)["downloaded_only"].as_bool();
    for (const auto& [id, c] : (*v)["cars"].as_object()) {
        if (id.empty() || !c.is_object()) continue;
        CarAssists a;
        if (const auto x = sim::aid_named(c["tc"].as_string())) a.tc = *x;
        a.tc_level = int(std::clamp(c["tc_level"].as_number(), 0.0, 7.0));
        a.stability = int(std::clamp(c["stability"].as_number(), 0.0, 100.0));
        if (const auto x = sim::aid_named(c["abs"].as_string())) a.abs = *x;
        a.manual = c["manual"].as_bool(false);
        a.stick_assist = int(std::clamp(c["stick_assist"].as_number(50), 0.0, 100.0));
        p.cars.emplace(id, a);
    }
    for (const auto& [id, value] : (*v)["pad_by_car"].as_object()) if (value.is_string()) p.pad_by_car[id] = value.as_string();
    return p;
}
bool write_preferences(const std::string& file, const SavedPreferences& p) {
    json::Value v, cars(json::Value::Object{});
    v.set("downloaded_only", p.downloaded_only);
    for (const auto& [id, a] : p.cars) {
        json::Value c;
        c.set("tc", sim::aid_name(a.tc));
        c.set("tc_level", a.tc_level);
        c.set("stability", a.stability);
        c.set("abs", sim::aid_name(a.abs));
        c.set("manual", a.manual);
        c.set("stick_assist", a.stick_assist);
        cars.set(id, std::move(c));
    }
    v.set("cars", std::move(cars));
    json::Value pad(json::Value::Object{});
    for (const auto& [id, value] : p.pad_by_car) pad.set(id, value);
    v.set("pad_by_car", std::move(pad));
    return replace_user_file(file, v.write(2) + "\n");
}
CarAssists car_assists(const SavedPreferences& p, const std::string& car) {
    const auto it = p.cars.find(car);
    return it == p.cars.end() ? CarAssists{} : it->second;
}
std::string preferences_file() { return user_data_folder() + "/custom-preferences.json"; }
void remember_car_assists(const std::string& car, const CarAssists& aids) {
    if (car.empty()) return;
    const auto file = preferences_file();
    auto p = read_preferences(file);
    const auto it = p.cars.find(car);
    if (it != p.cars.end() && it->second == aids) return;
    p.cars[car] = aids;
    if (!write_preferences(file, p)) std::fprintf(stderr, "Cannot write custom car preferences\n");
}

} // namespace openac::launcher
