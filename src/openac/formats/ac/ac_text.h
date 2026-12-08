#pragma once

// Assetto Corsa's text files: `.ini` (sections, KEY=VALUE, ';' comments to the line's end) and `.lut` / `.rto`
// (x|y lines). docs/formats/assetto_corsa.md "Data files".

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openac::ac {

class AcIni {
public:
    static AcIni parse(std::string_view text);
    bool has(std::string_view section) const;
    // Section and key names are matched in upper case; values are trimmed.
    std::optional<std::string> get(std::string_view section, std::string_view key) const;
    std::optional<float> number(std::string_view section, std::string_view key) const;
    float number(std::string_view section, std::string_view key, float otherwise) const;
    // "x,y,z"
    std::optional<std::array<float, 3>> vec3(std::string_view section, std::string_view key) const;
    // The sections whose names start so (WING_0, WING_1, ... ; TURBO_0, ...), in the file's order.
    std::vector<std::string> sections_starting(std::string_view prefix) const;

private:
    std::vector<std::pair<std::string, std::map<std::string, std::string>>> sections_;
};

// x|y pairs, in the file's order (lines that do not read as two numbers are left out).
std::vector<std::pair<float, float>> parse_lut(std::string_view text);
// y at x along a table (straight between its points, its ends held beyond them); 0 for an empty one.
float lut_at(const std::vector<std::pair<float, float>>& lut, float x);

// The number at the start of a value ("230 hp" -> 230); none without one.
std::optional<float> leading_number(std::string_view s);

// The text (or the number, as written) of a key in a ui_*.json (ui_car.json, ui_track.json, ui_skin.json: the first such
// key, at any depth), its escapes read (\uXXXX as UTF-8, a line break as a space), the spaces at its ends left out, and
// a file that is not UTF-8 read as Latin-1; empty when it has none. Read so, not as JSON, since many of these files
// break its rules (line breaks inside strings).
std::string ui_json_text(std::string_view json, std::string_view key);
inline std::string ui_json_name(std::string_view json) { return ui_json_text(json, "name"); }

} // namespace openac::ac
