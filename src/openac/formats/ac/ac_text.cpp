#include "openac/formats/ac/ac_text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace openac::ac {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// The text's lines, each without its comment (from ';', or from "//") and trimmed.
template <class F>
void each_line(std::string_view text, F f) {
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        line = line.substr(0, std::min(line.find(';'), line.find("//")));
        line = trim(line);
        if (!line.empty()) f(line);
    }
}

} // namespace

std::optional<float> leading_number(std::string_view s) {
    s = trim(s);
    if (s.empty()) return std::nullopt;
    const std::string str(s);
    char* end = nullptr;
    const float v = std::strtof(str.c_str(), &end);
    if (end == str.c_str()) return std::nullopt;
    return v;
}

AcIni AcIni::parse(std::string_view text) {
    AcIni ini;
    // A byte order mark before the first section.
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    each_line(text, [&](std::string_view line) {
        if (line.front() == '[') {
            const size_t close = line.find(']');
            ini.sections_.push_back({upper(trim(line.substr(1, close == std::string_view::npos ? std::string_view::npos : close - 1))), {}});
            return;
        }
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos || ini.sections_.empty()) return;
        ini.sections_.back().second[upper(trim(line.substr(0, eq)))] = std::string(trim(line.substr(eq + 1)));
    });
    return ini;
}

bool AcIni::has(std::string_view section) const {
    const std::string s = upper(section);
    return std::any_of(sections_.begin(), sections_.end(), [&](const auto& p) { return p.first == s; });
}

std::optional<std::string> AcIni::get(std::string_view section, std::string_view key) const {
    const std::string s = upper(section), k = upper(key);
    // (A section written twice: the last one's value, as a later line overrides.)
    for (auto it = sections_.rbegin(); it != sections_.rend(); ++it) {
        if (it->first != s) continue;
        const auto v = it->second.find(k);
        if (v != it->second.end()) return v->second;
    }
    return std::nullopt;
}

std::optional<float> AcIni::number(std::string_view section, std::string_view key) const {
    const auto v = get(section, key);
    return v ? leading_number(*v) : std::nullopt;
}

float AcIni::number(std::string_view section, std::string_view key, float otherwise) const {
    return number(section, key).value_or(otherwise);
}

std::optional<std::array<float, 3>> AcIni::vec3(std::string_view section, std::string_view key) const {
    const auto v = get(section, key);
    if (!v) return std::nullopt;
    std::array<float, 3> out{};
    std::string_view rest = *v;
    for (int i = 0; i < 3; ++i) {
        const size_t comma = rest.find(',');
        const auto n = leading_number(rest.substr(0, comma));
        if (!n) return std::nullopt;
        out[i] = *n;
        if (i < 2) {
            if (comma == std::string_view::npos) return std::nullopt;
            rest = rest.substr(comma + 1);
        }
    }
    return out;
}

std::vector<std::string> AcIni::sections_starting(std::string_view prefix) const {
    const std::string p = upper(prefix);
    std::vector<std::string> out;
    for (const auto& [name, entries] : sections_)
        if (name.compare(0, p.size(), p) == 0 && std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    return out;
}

std::vector<std::pair<float, float>> parse_lut(std::string_view text) {
    std::vector<std::pair<float, float>> out;
    each_line(text, [&](std::string_view line) {
        const size_t bar = line.find('|');
        if (bar == std::string_view::npos) return;
        const auto x = leading_number(line.substr(0, bar)), y = leading_number(line.substr(bar + 1));
        if (x && y) out.emplace_back(*x, *y);
    });
    return out;
}

float lut_at(const std::vector<std::pair<float, float>>& lut, float x) {
    if (lut.empty()) return 0;
    if (x <= lut.front().first) return lut.front().second;
    for (size_t i = 1; i < lut.size(); ++i)
        if (x <= lut[i].first) {
            const auto& [x0, y0] = lut[i - 1];
            const auto& [x1, y1] = lut[i];
            return x1 > x0 ? y0 + (y1 - y0) * (x - x0) / (x1 - x0) : y1;
        }
    return lut.back().second;
}

namespace {

void append_utf8(std::string& s, unsigned c) {
    if (c < 0x80) {
        s += char(c);
    } else if (c < 0x800) {
        s += char(0xC0 | (c >> 6)), s += char(0x80 | (c & 0x3F));
    } else {
        s += char(0xE0 | (c >> 12)), s += char(0x80 | ((c >> 6) & 0x3F)), s += char(0x80 | (c & 0x3F));
    }
}

} // namespace

std::string ui_json_name(std::string_view json) {
    size_t at = json.find("\"name\"");
    if (at == std::string_view::npos) return {};
    at = json.find(':', at + 6);
    if (at == std::string_view::npos) return {};
    at = json.find('"', at);
    if (at == std::string_view::npos) return {};
    std::string out;
    for (size_t i = at + 1; i < json.size(); ++i) {
        const char c = json[i];
        if (c == '"') return out;
        if (c != '\\' || i + 1 >= json.size()) {
            if (c != '\n' && c != '\r' && c != '\t') out += c;
            continue;
        }
        const char e = json[++i];
        if (e == 'u' && i + 4 < json.size()) {
            unsigned v = 0;
            if (std::sscanf(std::string(json.substr(i + 1, 4)).c_str(), "%4x", &v) == 1) append_utf8(out, v);
            i += 4;
        } else if (e == 'n' || e == 't' || e == 'r') {
            out += ' ';
        } else {
            out += e; // \" \\ \/
        }
    }
    return {}; // no closing quote
}

} // namespace openac::ac
