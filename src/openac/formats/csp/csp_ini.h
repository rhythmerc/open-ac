#pragma once
// Custom Shaders Patch's config files (a track's extension/ext_config.ini): INI with its own additions, read as data
// (docs/formats/csp.md). Its sections are kept in the file's order, each as written, so the many `[CONDITION_...]` and
// `[MATERIAL_ADJUSTMENT_...]` sections (`...`: numbered as read) each stay their own.

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openac::csp {

struct Section {
    std::string name;                                     // upper case, as written ("CONDITION_...")
    std::vector<std::pair<std::string, std::string>> keys; // upper-case key, its value (trimmed, comments gone)
    std::optional<std::string> get(std::string_view key) const; // its last value
    // Its comma-separated values, each trimmed and its quotes taken off.
    std::vector<std::string> list(std::string_view key) const;
    std::optional<float> number(std::string_view key) const;
};

struct Ini {
    std::vector<Section> sections;
    std::vector<std::string> includes; // [INCLUDE] INCLUDE = ... (CSP's own files: not read here)
    // The sections whose names start with `prefix` ("CONDITION_", "MATERIAL_ADJUSTMENT_").
    std::vector<const Section*> starting(std::string_view prefix) const;
};

Ini parse_ini(std::string_view text);

// A value's comma-separated parts, each trimmed and its quotes taken off (a comma inside quotes is kept).
std::vector<std::string> split_values(std::string_view value);

// A name against one of CSP's patterns: `?` any run of characters (CSP's wiki, "Scene queries": "any amount of any
// symbols"), `*` too; the whole name, case ignored.
bool name_matches(std::string_view pattern, std::string_view name);

// A colour value: "r, g, b" or "r, g, b, multiplier", the numbers as written (255 is 255: docs/formats/csp.md); or
// "#rrggbb[, multiplier]", each byte 0..1. None when it is neither.
std::optional<std::array<float, 3>> parse_color(std::string_view value);

} // namespace openac::csp
