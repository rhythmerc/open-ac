#include "openac/launcher/session.h"

#include "openac/base/json.h"
#include "openac/base/user_data.h"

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
    if (s.mode != "race" && s.mode != "freeroam") s.mode = "hotlap";
    s.traffic = std::clamp(s.traffic / Session::kTrafficStep * Session::kTrafficStep, 0, Session::kMostTraffic);
    if (s.traffic_fill != "chosen") s.traffic_fill = "default";
    if (s.traffic_density != "light" && s.traffic_density != "heavy") s.traffic_density = "normal";
    s.traffic_cars.erase(std::remove_if(s.traffic_cars.begin(), s.traffic_cars.end(), [&](const std::string& c) { return !library.car(c); }),
                         s.traffic_cars.end());
    if (s.fill != "car" && s.fill != "chosen") s.fill = "class";
    s.laps = std::clamp(s.laps, 1, Session::kMostLaps);
    s.opponents = std::max(s.opponents, 0), s.place = std::max(s.place, 1);
    s.strength = std::clamp(s.strength, Session::kWeakest, Session::kStrongest);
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
    text("fill", s.fill), text("traffic_fill", s.traffic_fill), text("traffic_density", s.traffic_density);
    const auto count = [&](const char* key, int& to) { to = int(std::clamp((*v)[key].as_number(to), 0.0, 999.0)); };
    count("laps", s.laps), count("opponents", s.opponents), count("place", s.place), count("strength", s.strength);
    count("traffic", s.traffic);
    if ((*v)["traffic_cars"].is_array())
        for (const json::Value& c : (*v)["traffic_cars"].as_array())
            if (c.is_string()) s.traffic_cars.push_back(c.as_string());
    if ((*v)["chosen"].is_array())
        for (const json::Value& c : (*v)["chosen"].as_array())
            if (c.is_string()) s.chosen.push_back(c.as_string());
    s.time = int(std::clamp((*v)["time"].as_number(s.time), 0.0, 24.0 * 60));
    return s;
}

bool write_session(const std::string& path, const Session& s) {
    json::Value v;
    v.set("folder", s.folder), v.set("car", s.car), v.set("skin", s.skin), v.set("track", s.track), v.set("layout", s.layout);
    v.set("mode", s.mode), v.set("weather", s.weather), v.set("time", s.time), v.set("start", s.start);
    v.set("laps", s.laps), v.set("opponents", s.opponents), v.set("place", s.place), v.set("strength", s.strength), v.set("fill", s.fill);
    json::Value chosen{json::Value::Array{}};
    for (const std::string& c : s.chosen) chosen.push(c);
    v.set("chosen", chosen);
    v.set("traffic", s.traffic), v.set("traffic_fill", s.traffic_fill), v.set("traffic_density", s.traffic_density);
    json::Value traffic_cars{json::Value::Array{}};
    for (const std::string& c : s.traffic_cars) traffic_cars.push(c);
    v.set("traffic_cars", traffic_cars);
    const std::string text = v.write(2) + "\n";
    return replace_user_file(path, text);
}

} // namespace openac::launcher
