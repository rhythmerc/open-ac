#include "pause_roam.h"

#include "openac/launcher/library.h"

#include <cmath>

namespace openac::app {

std::optional<ui::PauseView::Options::Weather> roam_weather(const Drive& drive) {
    if (drive.session().kind != "freeroam") return std::nullopt;
    ui::PauseView::Options::Weather w;
    w.made = drive.has_made_weather();
    if (w.made) {
        w.rain = drive.made_rain(), w.clouds = drive.made_cover(), w.fog_km = drive.fog_km(), w.storm = drive.storm(), w.wind = drive.wind();
    } else if (!drive.named_weather().empty()) {
        const launcher::Weather named{drive.named_weather(), drive.named_weather_name().empty() ? drive.named_weather() : drive.named_weather_name()};
        const std::string kind = launcher::weather_kind(named);
        w.named = named.name, w.sky = kind == "clear" ? "sun" : kind;
    }
    w.hours = float(drive.hours()), w.time_speed = int(std::lround(drive.time_speed()));
    return w;
}

std::optional<ui::PauseView::Options::Traffic> roam_traffic(const Drive& drive) {
    if (drive.session().kind != "freeroam" || !drive.has_traffic() || !drive.traffic_lanes()) return std::nullopt;
    ui::PauseView::Options::Traffic t;
    t.density = drive.traffic_density(), t.lanes = lanes_credit(*drive.traffic_lanes());
    for (std::string folder : drive.traffic_kinds()) {
        while (folder.size() > 1 && folder.back() == '/') folder.pop_back();
        const launcher::Car c = launcher::read_car(folder, folder.substr(folder.rfind('/') + 1));
        std::string note = c.kind;
        if (c.bhp > 0) note += (note.empty() ? "" : " \xC2\xB7 ") + std::to_string(c.bhp) + " bhp";
        t.cars.push_back({c.name, note, c.picture});
    }
    return t;
}

std::optional<ui::PauseView::Options::Online> pause_online(const Drive& drive) {
    if (!drive.online()) return std::nullopt;
    ui::PauseView::Options::Online o;
    o.host = drive.online_host(), o.code = drive.lobby_code(), o.locked = !o.host && drive.conditions_shared();
    for (const Drive::OnlinePlayer& p : drive.online_players()) o.players.push_back({p.name, p.car, p.you, p.host, p.stand_in, p.ping_ms});
    return o;
}

} // namespace openac::app
