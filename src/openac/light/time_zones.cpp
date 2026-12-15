#include "openac/light/time_zones.h"

#include <algorithm>
#include <iterator>

namespace openac::light {

namespace {

struct Zone {
    const char* name;
    int minutes;
};
constexpr Zone kZones[] = {
#include "openac/light/time_zones_table.inc"
};

} // namespace

std::optional<int> equinox_utc_offset(std::string_view zone) {
    const auto it = std::lower_bound(std::begin(kZones), std::end(kZones), zone, [](const Zone& z, std::string_view n) { return std::string_view(z.name) < n; });
    if (it == std::end(kZones) || std::string_view(it->name) != zone) return std::nullopt;
    return it->minutes;
}

} // namespace openac::light
