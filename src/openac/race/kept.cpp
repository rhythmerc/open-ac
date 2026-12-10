#include "openac/race/kept.h"

#include "openac/base/json.h"

namespace openac::race {

std::string write_kept(const Kept& kept) {
    json::Value v;
    v.set("car", kept.car), v.set("track", kept.track), v.set("laps", kept.result.laps);
    json::Value placings{json::Value::Array{}};
    for (const Placing& p : kept.result.placings) {
        json::Value o;
        o.set("car", p.car), o.set("position", p.position), o.set("grid", p.grid);
        o.set("finished", p.finished), o.set("estimated", p.estimated), o.set("me", p.me);
        o.set("time", p.time), o.set("laps_down", p.laps_down), o.set("best", p.best);
        placings.push(std::move(o));
    }
    v.set("placings", std::move(placings));
    return v.write(1);
}

std::optional<Kept> read_kept(std::string_view text) {
    const std::optional<json::Value> v = json::parse(text);
    if (!v || !v->is_object() || !(*v)["placings"].is_array()) return std::nullopt;
    Kept k;
    k.car = (*v)["car"].as_string(), k.track = (*v)["track"].as_string();
    k.result.laps = int((*v)["laps"].as_number());
    for (const json::Value& o : (*v)["placings"].as_array()) {
        Placing p;
        p.car = o["car"].as_string(), p.position = int(o["position"].as_number()), p.grid = int(o["grid"].as_number());
        p.finished = o["finished"].as_bool(), p.estimated = o["estimated"].as_bool(), p.me = o["me"].as_bool();
        p.time = o["time"].as_number(), p.laps_down = int(o["laps_down"].as_number()), p.best = o["best"].as_number();
        k.result.placings.push_back(std::move(p));
    }
    return k;
}

} // namespace openac::race
