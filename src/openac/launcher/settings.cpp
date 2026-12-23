#include "openac/launcher/settings.h"

#include "openac/base/json.h"
#include "openac/base/user_data.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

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
    if (key == "camera") s.in_car = value == "car";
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
    if ((*v)["stick_assist"].is_number()) s.stick_assist = std::clamp(int(std::lround((*v)["stick_assist"].as_number())), 0, 100);
    return s;
}

bool write_settings(const std::string& file, const PlayerSettings& s) {
    json::Value v;
    v.set("camera", s.in_car ? "car" : "behind"), v.set("hud", s.hud), v.set("mirrors", name_of(s.mirrors));
    v.set("msaa", name_of(s.msaa)), v.set("taa", s.taa), v.set("reflections", name_of(s.reflections)), v.set("grass", s.grass);
    v.set("lighting", s.enhanced_lighting ? "enhanced" : "vanilla"), v.set("tonemapping", s.filmic ? "filmic" : "neutral");
    v.set("transmission", s.manual ? "manual" : "auto"), v.set("abs", sim::aid_name(s.aids.abs)), v.set("tc", sim::aid_name(s.aids.traction_control));
    v.set("stick_assist", double(s.stick_assist));
    const std::string text = v.write(2) + "\n";
    return replace_user_file(file, text);
}

} // namespace openac::launcher
