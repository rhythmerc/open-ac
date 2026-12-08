#include "openac/launcher/session.h"

#include "openac/base/json.h"

#include "base/file.h"

#include <algorithm>
#include <cstdio>

namespace openac::launcher {

std::string start_place(const std::string& start) {
    return start == "pits" ? "AC_PIT_0" : start == "grid" ? "AC_START_0" : "AC_HOTLAP_START_0";
}

std::string clock(int minutes) {
    char out[16];
    std::snprintf(out, sizeof out, "%d:%02d", minutes / 60, minutes % 60);
    return out;
}

void settle(Session& s, const Library& library) {
    const auto has = [](const auto& list, const std::string& id) {
        return std::any_of(list.begin(), list.end(), [&](const auto& e) { return e.id == id; });
    };
    if (!library.car(s.car)) s.car = library.cars.empty() ? "" : library.cars.front().id, s.skin.clear();
    const std::vector<Skin> skins = s.car.empty() ? std::vector<Skin>() : car_skins(library.car_folder(s.car));
    if (!has(skins, s.skin)) s.skin = skins.empty() ? "" : skins.front().id;
    if (!library.track(s.track)) {
        s.track = library.track("magione") ? "magione" : library.tracks.empty() ? "" : library.tracks.front().id;
        s.layout.clear();
    }
    if (const Track* t = library.track(s.track); t && !has(t->layouts, s.layout)) s.layout = t->layouts.front().id;
    if (!has(library.weathers, s.weather))
        s.weather = has(library.weathers, "3_clear") ? "3_clear" : library.weathers.empty() ? "" : library.weathers.front().id;
    s.time = std::clamp((s.time + Session::kStep / 2) / Session::kStep * Session::kStep, Session::kEarliest, Session::kLatest);
    if (s.start != "pits" && s.start != "grid") s.start = "hotlap";
    s.mode = "hotlap"; // the one there is
}

Session read_session(const std::string& path) {
    Session s;
    const auto bytes = gt3r::read_host_file(path);
    if (!bytes) return s;
    const auto v = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!v) return s;
    const auto text = [&](const char* key, std::string& to) {
        if ((*v)[key].is_string()) to = (*v)[key].as_string();
    };
    text("folder", s.folder), text("car", s.car), text("skin", s.skin), text("track", s.track), text("layout", s.layout);
    text("mode", s.mode), text("weather", s.weather), text("start", s.start);
    s.time = int(std::clamp((*v)["time"].as_number(s.time), 0.0, 24.0 * 60));
    return s;
}

bool write_session(const std::string& path, const Session& s) {
    json::Value v;
    v.set("folder", s.folder), v.set("car", s.car), v.set("skin", s.skin), v.set("track", s.track), v.set("layout", s.layout);
    v.set("mode", s.mode), v.set("weather", s.weather), v.set("time", s.time), v.set("start", s.start);
    const std::string text = v.write(2) + "\n";
    return gt3r::write_host_file(path, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size()));
}

} // namespace openac::launcher
