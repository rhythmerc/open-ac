#include "openac/formats/csp/csp_ini.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace openac::csp {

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

// The line without its comment (`;` or `//` outside quotes).
std::string_view uncommented(std::string_view line) {
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"') {
            quote = c;
        } else if (c == ';' || (c == '/' && i + 1 < line.size() && line[i + 1] == '/')) {
            return line.substr(0, i);
        }
    }
    return line;
}

} // namespace

std::vector<std::string> split_values(std::string_view value) {
    std::vector<std::string> out;
    std::string cur;
    char quote = 0;
    auto push = [&] {
        std::string_view t = trim(cur);
        if (t.size() >= 2 && (t.front() == '\'' || t.front() == '"') && t.back() == t.front()) t = t.substr(1, t.size() - 2);
        out.emplace_back(t);
        cur.clear();
    };
    for (const char c : value) {
        if (quote) {
            if (c == quote) quote = 0;
            cur += c;
        } else if (c == '\'' || c == '"') {
            quote = c, cur += c;
        } else if (c == ',') {
            push();
        } else {
            cur += c;
        }
    }
    if (!trim(cur).empty() || !out.empty()) push();
    return out;
}

std::optional<std::string> Section::get(std::string_view key) const {
    const std::string k = upper(key);
    for (auto it = keys.rbegin(); it != keys.rend(); ++it)
        if (it->first == k) return it->second;
    return std::nullopt;
}

std::vector<std::string> Section::list(std::string_view key) const {
    const auto v = get(key);
    return v ? split_values(*v) : std::vector<std::string>{};
}

std::optional<float> Section::number(std::string_view key) const {
    const auto v = get(key);
    if (!v) return std::nullopt;
    const std::string s(trim(*v));
    char* end = nullptr;
    const float f = std::strtof(s.c_str(), &end);
    if (end == s.c_str()) return std::nullopt;
    return f;
}

std::vector<const Section*> Ini::starting(std::string_view prefix) const {
    std::vector<const Section*> out;
    const std::string p = upper(prefix);
    for (const Section& s : sections)
        if (s.name.rfind(p, 0) == 0) out.push_back(&s);
    return out;
}

Ini parse_ini(std::string_view text) {
    Ini ini;
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        line = trim(uncommented(line));
        if (line.empty()) continue;
        if (line.front() == '[') {
            const size_t close = line.find(']');
            ini.sections.push_back({upper(trim(line.substr(1, close == std::string_view::npos ? std::string_view::npos : close - 1))), {}});
            // A key written after the header on its line ("[_EXTENSION] DISABLE_SMOOTH_COLLISIONS=1").
            if (close == std::string_view::npos) continue;
            line = trim(line.substr(close + 1));
            if (line.empty()) continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos || ini.sections.empty()) continue;
        Section& s = ini.sections.back();
        s.keys.emplace_back(upper(trim(line.substr(0, eq))), std::string(trim(line.substr(eq + 1))));
        if (s.name == "INCLUDE" && s.keys.back().first == "INCLUDE") ini.includes.push_back(s.keys.back().second);
    }
    return ini;
}

bool name_matches(std::string_view pattern, std::string_view name) {
    // Iterative glob: the last `*` and where it stood in the name, to go back to.
    size_t p = 0, n = 0, star = std::string_view::npos, from = 0;
    auto same = [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); };
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || same(pattern[p], name[n]))) {
            ++p, ++n;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++, from = n;
        } else if (star != std::string_view::npos) {
            p = star + 1, n = ++from;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

std::optional<std::array<float, 3>> parse_color(std::string_view value) {
    const std::vector<std::string> v = split_values(value);
    if (v.empty()) return std::nullopt;
    std::array<float, 3> c{};
    size_t next = 0;
    if (!v[0].empty() && v[0][0] == '#' && v[0].size() == 7) {
        const unsigned long rgb = std::strtoul(v[0].c_str() + 1, nullptr, 16);
        c = {float((rgb >> 16) & 255) / 255, float((rgb >> 8) & 255) / 255, float(rgb & 255) / 255};
        next = 1;
    } else {
        if (v.size() < 3) return std::nullopt;
        for (size_t i = 0; i < 3; ++i) {
            char* end = nullptr;
            c[i] = std::strtof(v[i].c_str(), &end);
            if (end == v[i].c_str()) return std::nullopt;
        }
        if (std::max({c[0], c[1], c[2]}) > 1)
            for (float& x : c) x /= 255;
        next = 3;
    }
    if (v.size() > next) {
        const float m = std::strtof(v[next].c_str(), nullptr);
        for (float& x : c) x *= m;
    }
    return c;
}

} // namespace openac::csp
