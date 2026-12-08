#include "openac/launcher/settings.h"

#include "openac/base/json.h"

#include "base/file.h"

namespace openac::launcher {

namespace {

using Mirrors = PlayerSettings::Mirrors;
using Antialiasing = PlayerSettings::Antialiasing;

constexpr Mirrors kMirrors[] = {Mirrors::Off, Mirrors::Basic, Mirrors::Perspective};
constexpr Antialiasing kAntialiasing[] = {Antialiasing::Off, Antialiasing::Msaa2, Antialiasing::Msaa4, Antialiasing::Msaa8, Antialiasing::Taa};

template <class T, size_t N> bool find_name(const std::string& name, const T (&all)[N], T& to) {
    for (const T v : all)
        if (name == name_of(v)) return to = v, true;
    return false;
}

} // namespace

const char* name_of(Mirrors m) { return m == Mirrors::Off ? "off" : m == Mirrors::Basic ? "basic" : "perspective"; }

const char* name_of(Antialiasing a) {
    switch (a) {
    case Antialiasing::Off: return "off";
    case Antialiasing::Msaa2: return "2x";
    case Antialiasing::Msaa4: return "4x";
    case Antialiasing::Msaa8: return "8x";
    case Antialiasing::Taa: return "taa";
    }
    return "";
}

bool from_name(const std::string& name, Mirrors& to) { return find_name(name, kMirrors, to); }
bool from_name(const std::string& name, Antialiasing& to) { return find_name(name, kAntialiasing, to); }

PlayerSettings read_settings(const std::string& file, const PlayerSettings& fallback) {
    PlayerSettings s = fallback;
    const auto bytes = gt3r::read_host_file(file);
    if (!bytes) return s;
    const auto v = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!v) return s;
    const std::string& camera = (*v)["camera"].as_string();
    if (camera == "car" || camera == "behind") s.in_car = camera == "car";
    s.hud = (*v)["hud"].as_bool(s.hud);
    from_name((*v)["mirrors"].as_string(), s.mirrors), from_name((*v)["antialiasing"].as_string(), s.antialiasing);
    return s;
}

bool write_settings(const std::string& file, const PlayerSettings& s) {
    json::Value v;
    v.set("camera", s.in_car ? "car" : "behind"), v.set("hud", s.hud), v.set("mirrors", name_of(s.mirrors));
    v.set("antialiasing", name_of(s.antialiasing));
    const std::string text = v.write(2) + "\n";
    return gt3r::write_host_file(file, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size()));
}

} // namespace openac::launcher
