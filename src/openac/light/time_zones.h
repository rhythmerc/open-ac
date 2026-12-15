#pragma once
// IANA time zones' offsets from UTC on 20 March (tools/make-time-zones.py), the offset Custom Shaders Patch places its
// sun with (docs/LIGHTING.md "The sun's place").

#include <optional>
#include <string_view>

namespace openac::light {

// Minutes east of UTC; none for a name not in the table.
std::optional<int> equinox_utc_offset(std::string_view zone);

} // namespace openac::light
