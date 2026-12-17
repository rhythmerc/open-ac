#include "openac/launcher/online.h"

#include "openac_version.h"

#include <algorithm>
#include <cmath>

namespace openac::launcher {

namespace {

// The summary's integers: the session's fractions in thousandths, kilometres in tenths.
int thousandths(float v) { return int(std::lround(v * 1000)); }
int tenths(float v) { return int(std::lround(v * 10)); }

} // namespace

std::string lobby_mode(const std::string& session_mode) { return session_mode == "race" ? "race" : "free_roam"; }
std::string session_mode(const std::string& lobby_mode) { return lobby_mode == "race" ? "race" : "freeroam"; }

bool lobby_waits(const net::LobbySettings& settings) { return settings.extra["ready"].as_bool(); }

net::LobbySettings lobby_settings_of(const Session& s, int seats, const std::string& name, bool wait) {
    net::LobbySettings l;
    l.seats = std::clamp(seats, 2, 8), l.mode = lobby_mode(s.mode), l.track = s.track, l.layout = s.layout, l.name = name;
    json::Value e{json::Value::Object{}};
    e.set("look", s.weather_look), e.set("weather", s.weather);
    e.set("rain", json::Value(thousandths(s.rain))), e.set("clouds", json::Value(thousandths(s.clouds)));
    e.set("fog", json::Value(tenths(s.fog_km))), e.set("wind", json::Value(tenths(s.wind))), e.set("storm", json::Value(thousandths(s.storm)));
    e.set("time", json::Value(s.time)), e.set("pace", json::Value(s.time_speed));
    if (wait) e.set("ready", json::Value(true));
    if (s.mode == "race") e.set("laps", json::Value(s.laps)), e.set("ai", json::Value(s.opponents));
    else {
        e.set("traffic", s.traffic_density);
        // The traffic's cars, when chosen and their ids fit the summary's 64 characters (else the guests' own).
        std::string cars;
        for (const std::string& c : s.traffic_cars) cars += (cars.empty() ? "" : ",") + c;
        if (s.traffic_fill == "chosen" && !cars.empty() && cars.size() <= 64) e.set("tcars", cars);
    }
    // The host's open-ac: a guest on another version does not join (docs/UPDATES.md "Lobbies").
    e.set("ver", OPENAC_VERSION);
    l.extra = std::move(e);
    return l;
}

void take_lobby_settings(Session& s, const net::LobbySettings& l) {
    s.mode = session_mode(l.mode);
    if (!l.track.empty()) s.track = l.track, s.layout = l.layout;
    const json::Value& e = l.extra;
    const auto text = [&](const char* key, std::string& to) {
        if (e[key].is_string()) to = e[key].as_string();
    };
    const auto number = [&](const char* key, auto&& set) {
        if (e[key].is_number()) set(e[key].as_number());
    };
    text("look", s.weather_look), text("weather", s.weather);
    number("rain", [&](double v) { s.rain = std::clamp(float(v / 1000), 0.0f, Session::kMostRain); });
    number("clouds", [&](double v) { s.clouds = std::clamp(float(v / 1000), 0.0f, 1.0f); });
    number("fog", [&](double v) { s.fog_km = std::clamp(float(v / 10), 0.5f, 12.0f); });
    number("wind", [&](double v) { s.wind = std::clamp(float(v / 10), 0.0f, Session::kMostWind); });
    number("storm", [&](double v) { s.storm = std::clamp(float(v / 1000), 0.0f, 1.0f); });
    number("time", [&](double v) { s.time = std::clamp(int(v), Session::kEarliest, Session::kLatest); });
    number("pace", [&](double v) { s.time_speed = int(v); });
    number("laps", [&](double v) { s.laps = std::clamp(int(v), 1, Session::kMostLaps); });
    number("ai", [&](double v) { s.opponents = std::clamp(int(v), 0, 31); });
    text("traffic", s.traffic_density);
    if (e["tcars"].is_string()) {
        s.traffic_fill = "chosen", s.traffic_cars.clear();
        const std::string cars = e["tcars"].as_string();
        for (size_t at = 0; at <= cars.size();) {
            const size_t end = std::min(cars.find(',', at), cars.size());
            if (end > at) s.traffic_cars.push_back(cars.substr(at, end - at));
            at = end + 1;
        }
    } else if (l.mode != "race") {
        s.traffic_fill = "default";
    }
}

} // namespace openac::launcher
