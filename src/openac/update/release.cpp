#include "openac/update/release.h"

#include "openac/base/json.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <tuple>

namespace openac::update {

namespace {

bool all_digits(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
}

bool starts(std::string_view s, std::string_view with) { return s.substr(0, with.size()) == with; }
bool ends(std::string_view s, std::string_view with) { return s.size() >= with.size() && s.substr(s.size() - with.size()) == with; }

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

Version Version::parse(std::string_view text) {
    Version v;
    if (!text.empty() && (text[0] == 'v' || text[0] == 'V')) text.remove_prefix(1);
    const size_t dash = text.find('-');
    std::string_view nums = text.substr(0, dash);
    if (const size_t plus = nums.find('+'); plus != std::string_view::npos) nums = nums.substr(0, plus); // (build data)
    int parts[3] = {};
    for (int i = 0; i < 3; ++i) {
        const size_t dot = nums.find('.');
        const std::string_view n = nums.substr(0, dot);
        if (!all_digits(n)) return {};
        parts[i] = std::atoi(std::string(n).c_str());
        if (i < 2 && dot == std::string_view::npos) return {};
        nums = dot == std::string_view::npos ? std::string_view() : nums.substr(dot + 1);
    }
    if (!nums.empty()) return {};
    v.major = parts[0], v.minor = parts[1], v.patch = parts[2];
    if (dash != std::string_view::npos) {
        std::string_view pre = text.substr(dash + 1);
        if (const size_t plus = pre.find('+'); plus != std::string_view::npos) pre = pre.substr(0, plus);
        if (pre.empty()) return {};
        v.pre = std::string(pre);
    }
    v.valid = true;
    return v;
}

std::string Version::text() const {
    std::string t = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    return pre.empty() ? t : t + "-" + pre;
}

std::strong_ordering Version::operator<=>(const Version& o) const {
    if (auto c = std::tie(major, minor, patch) <=> std::tie(o.major, o.minor, o.patch); c != 0) return c;
    if (pre.empty() || o.pre.empty()) return pre.empty() <=> o.pre.empty(); // a release after its previews
    // Part by part ("beta.2" against "beta.10"): numbers by value, before words; fewer parts first.
    std::string_view a = pre, b = o.pre;
    for (;;) {
        if (a.empty() || b.empty()) return !a.empty() <=> !b.empty();
        const size_t da = a.find('.'), db = b.find('.');
        const std::string_view pa = a.substr(0, da), pb = b.substr(0, db);
        const bool na = all_digits(pa), nb = all_digits(pb);
        if (na && nb) {
            const long x = std::atol(std::string(pa).c_str()), y = std::atol(std::string(pb).c_str());
            if (x != y) return x <=> y;
        } else if (na != nb) {
            return nb <=> na; // (a number before a word)
        } else if (const int c = pa.compare(pb); c != 0) {
            return c <=> 0;
        }
        a = da == std::string_view::npos ? std::string_view() : a.substr(da + 1);
        b = db == std::string_view::npos ? std::string_view() : b.substr(db + 1);
    }
}

std::vector<Release> parse_releases(std::string_view text) {
    std::vector<Release> out;
    const auto doc = json::parse(text);
    if (!doc || !doc->is_array()) return out;
    for (const json::Value& r : doc->as_array()) {
        if (!r.is_object() || r["draft"].as_bool()) continue;
        Release rel;
        rel.tag = r["tag_name"].as_string();
        rel.version = Version::parse(rel.tag);
        if (!rel.version.valid) continue;
        rel.name = r["name"].as_string();
        rel.notes = r["body"].as_string();
        rel.page = r["html_url"].as_string();
        rel.preview = r["prerelease"].as_bool() || !rel.version.pre.empty();
        for (const json::Value& a : r["assets"].as_array()) {
            Asset asset;
            asset.name = a["name"].as_string();
            asset.url = a["browser_download_url"].as_string();
            asset.size = u64(std::max(0.0, a["size"].as_number()));
            const std::string digest = a["digest"].as_string();
            if (starts(digest, "sha256:")) asset.sha256 = lower(digest.substr(7));
            if (!asset.name.empty() && !asset.url.empty()) rel.assets.push_back(std::move(asset));
        }
        out.push_back(std::move(rel));
    }
    return out;
}

Build this_build(bool manager) {
#if defined(__ANDROID__)
    (void)manager;
    return Build::Quest;
#elif defined(_WIN32)
    return manager ? Build::ManagerWindows : Build::None;
#elif defined(__linux__) && (defined(__x86_64__) || defined(_M_X64))
    return manager ? Build::ManagerLinux : Build::None;
#else
    (void)manager;
    return Build::None;
#endif
}

const Asset* asset_for(const Release& r, Build build) {
    // The names tools/release.sh and the release workflow give: <product>-<version>-<build>.<kind>.
    std::string_view prefix, suffix;
    switch (build) {
    case Build::Quest: prefix = "open-ac-", suffix = "-quest.apk"; break;
    case Build::ManagerLinux: prefix = "open-ac-manager-", suffix = "-x86_64.AppImage"; break;
    case Build::ManagerWindows: prefix = "open-ac-manager-", suffix = "-windows-x64.zip"; break;
    case Build::None: return nullptr;
    }
    for (const Asset& a : r.assets) {
        if (!starts(a.name, prefix) || !ends(a.name, suffix)) continue;
        // (the Quest's prefix is the Manager's too: what is between must be the version, "open-ac-manager-..." is not)
        const std::string_view middle = std::string_view(a.name).substr(prefix.size(), a.name.size() - prefix.size() - suffix.size());
        if (Version::parse(middle).valid) return &a;
    }
    return nullptr;
}

const Release* newest(const std::vector<Release>& releases, const Version& have, Build build, bool previews) {
    const Release* best = nullptr;
    for (const Release& r : releases) {
        if ((r.preview && !previews) || !(r.version > have) || !asset_for(r, build)) continue;
        if (!best || r.version > best->version) best = &r;
    }
    return best;
}

std::string changelog_of(const std::string& markdown) {
    // A heading's level and words ("## Changelog" -> 2, "changelog"), 0 for a line that is none.
    auto heading = [](std::string_view l, std::string& words) {
        size_t level = 0;
        while (level < l.size() && l[level] == '#') ++level;
        if (level == 0 || level > 6 || (level < l.size() && l[level] != ' ' && l[level] != '\t')) return size_t(0);
        std::string_view w = l.substr(level);
        while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.remove_prefix(1);
        while (!w.empty() && (w.back() == ' ' || w.back() == '\t' || w.back() == '#' || w.back() == ':')) w.remove_suffix(1);
        words = lower(std::string(w));
        return level;
    };
    size_t at = 0, from = std::string::npos, level = 0;
    while (at < markdown.size()) {
        size_t end = markdown.find('\n', at);
        if (end == std::string::npos) end = markdown.size();
        std::string_view line = std::string_view(markdown).substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const size_t s = line.find_first_not_of(" \t");
        std::string words;
        const size_t h = s == std::string_view::npos || s > 3 ? 0 : heading(line.substr(s), words);
        if (h && from != std::string::npos && h <= level) return markdown.substr(from, at - from); // the next section
        if (h && from == std::string::npos && (words == "changelog" || words == "changes" || words == "what's new")) {
            from = std::min(end + 1, markdown.size());
            level = h;
        }
        at = end + 1;
    }
    return from == std::string::npos ? markdown : markdown.substr(from);
}

std::vector<std::string> note_lines(const std::string& raw, size_t most) {
    const std::string markdown = changelog_of(raw);
    std::vector<std::string> lines;
    std::string para;
    auto flush = [&] {
        if (!para.empty() && lines.size() < most) lines.push_back(para);
        para.clear();
    };
    // Inline marks taken out: **bold**, `code`, [words](target) as its words.
    auto plain = [](std::string s) {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            if (c == '*' || c == '`' || (c == '_' && i + 1 < s.size() && s[i + 1] == '_')) continue;
            if (c == ']' && i + 1 < s.size() && s[i + 1] == '(') {
                const size_t close = s.find(')', i);
                if (close != std::string::npos) {
                    i = close;
                    continue;
                }
            }
            if (c == '[') continue;
            out += c;
        }
        while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
        return out;
    };
    size_t at = 0;
    while (at <= markdown.size()) {
        size_t end = markdown.find('\n', at);
        if (end == std::string::npos) end = markdown.size();
        std::string line = markdown.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t s = line.find_first_not_of(" \t");
        if (s == std::string::npos) {
            flush();
            continue;
        }
        std::string_view l = std::string_view(line).substr(s);
        if (l[0] == '#' || starts(l, "---") || starts(l, "<!--")) { // headings, rules, comments
            flush();
            continue;
        }
        if (starts(l, "- ") || starts(l, "* ") || starts(l, "+ ")) {
            flush();
            para = plain(std::string(l.substr(2)));
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(l[0]))) { // "1. ..."
            const size_t dot = l.find(". ");
            if (dot != std::string_view::npos && all_digits(l.substr(0, dot))) {
                flush();
                para = plain(std::string(l.substr(dot + 2)));
                continue;
            }
        }
        const std::string words = plain(std::string(l));
        para = para.empty() ? words : para + " " + words; // a paragraph's lines, or a list item's continued
    }
    flush();
    return lines;
}

} // namespace openac::update
