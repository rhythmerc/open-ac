#include "openac/sim/start_place.h"

#include <algorithm>

namespace openac::sim {

std::optional<RayHit> ground_under(const Ground& ground, const V3& at, double above, double below) {
    return ground.cast({at.x, at.y + above, at.z}, {0, -1, 0}, above + below);
}

bool is_start_place(const std::string& name) {
    for (const char* kind : {"AC_PIT_", "AC_START_", "AC_HOTLAP_START_"})
        if (name.rfind(kind, 0) == 0) return true;
    return false;
}

const ac::TrackPlace* start_with_ground(const std::vector<ac::TrackPlace>& places, const ac::TrackPlace& wanted, const Ground& ground,
                                        const std::function<void(const V3&)>& ready) {
    const auto at = [](const ac::TrackPlace& p) {
        const auto q = p.position();
        return V3{q[0], q[1], q[2]};
    };
    const auto stands = [&](const ac::TrackPlace& p) {
        if (ready) ready(at(p));
        return ground_under(ground, at(p)).has_value();
    };
    if (stands(wanted)) return &wanted;
    std::vector<const ac::TrackPlace*> others;
    for (const ac::TrackPlace& p : places)
        if (p.name != wanted.name && is_start_place(p.name)) others.push_back(&p);
    const V3 from = at(wanted);
    std::stable_sort(others.begin(), others.end(), [&](const ac::TrackPlace* a, const ac::TrackPlace* b) {
        return length(at(*a) - from) < length(at(*b) - from);
    });
    for (const ac::TrackPlace* p : others)
        if (stands(*p)) return p;
    return nullptr;
}

} // namespace openac::sim
