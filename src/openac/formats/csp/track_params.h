#pragma once
// Where in the world a track is, as Custom Shaders Patch's configs project lists it (config/data_track_params.ini,
// fetched at run time: docs/CSP_CONFIGS.md): a section per track folder, LATITUDE and LONGITUDE in degrees, TIMEZONE
// by its IANA name, HEADING_ANGLE (degrees; most leave it out), NAME. docs/LIGHTING.md "The sun's place".

#include <optional>
#include <string>
#include <string_view>

namespace openac::csp {

struct TrackPlace {
    double latitude = 0, longitude = 0; // degrees, north and east
    std::string time_zone;              // IANA name ("Europe/Berlin"), "" none
    std::optional<float> heading;       // HEADING_ANGLE, degrees
};

// The track `id`'s (its folder's name, case ignored) in the file's text; none when it is not there or gives no place.
std::optional<TrackPlace> track_place(std::string_view params_ini, std::string_view id);

} // namespace openac::csp
