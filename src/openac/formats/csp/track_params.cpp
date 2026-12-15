#include "openac/formats/csp/track_params.h"

#include "openac/formats/csp/csp_ini.h"

#include <cctype>

namespace openac::csp {

std::optional<TrackPlace> track_place(std::string_view params_ini, std::string_view id) {
    std::string want(id);
    for (char& c : want) c = char(std::toupper(static_cast<unsigned char>(c)));
    const Ini ini = parse_ini(params_ini);
    for (const Section& s : ini.sections) {
        if (s.name != want) continue;
        const std::optional<float> lat = s.number("LATITUDE"), lon = s.number("LONGITUDE");
        if (!lat || !lon) return std::nullopt;
        TrackPlace p;
        // (as written, to the file's digits: a float's would be a metre or two off)
        p.latitude = std::stod(*s.get("LATITUDE")), p.longitude = std::stod(*s.get("LONGITUDE"));
        p.time_zone = s.get("TIMEZONE").value_or("");
        p.heading = s.number("HEADING_ANGLE");
        return p;
    }
    return std::nullopt;
}

} // namespace openac::csp
