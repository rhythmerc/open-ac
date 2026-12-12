#include "openac/hud/package.h"

#include "openac/hud/snapshot.h"

#include "stb_image.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <set>

namespace openac::hud {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool id_ok(std::string_view id) { return package_id_ok(id); }

bool ends_with(std::string_view s, std::string_view tail) {
    return s.size() >= tail.size() && s.substr(s.size() - tail.size()) == tail;
}

// "1.0" -> 1, 0.
bool parse_version(const std::string& v, int& major, int& minor) {
    const size_t dot = v.find('.');
    if (dot == std::string::npos || dot == 0) return false;
    for (size_t i = 0; i < v.size(); ++i)
        if (i != dot && !std::isdigit(static_cast<unsigned char>(v[i]))) return false;
    major = std::atoi(v.substr(0, dot).c_str()), minor = std::atoi(v.substr(dot + 1).c_str());
    return dot + 1 < v.size();
}

// A reference in `from` (a file's path from the package's root) as a path from the root, as RmlUi resolves it: from
// `from`'s folder. None when it leaves the package (or is absolute, or names a drive).
std::optional<std::string> resolve(const std::string& from, const std::string& ref) {
    if (ref.empty() || ref[0] == '/' || ref.find('\\') != std::string::npos || ref.find(':') != std::string::npos) return std::nullopt;
    const size_t slash = from.rfind('/');
    const std::string joined = (slash == std::string::npos ? std::string() : from.substr(0, slash + 1)) + ref;
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t i = 0; i <= joined.size(); ++i) {
        if (i < joined.size() && joined[i] != '/') continue;
        const std::string part = joined.substr(start, i - start);
        start = i + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (parts.empty()) return std::nullopt;
            parts.pop_back();
        } else {
            parts.push_back(part);
        }
    }
    std::string out;
    for (const std::string& p : parts) out += (out.empty() ? "" : "/") + p;
    if (out.empty()) return std::nullopt;
    return out;
}

// --- RML and RCSS, read as text: enough to find what the rules are about -----------------------------------------

struct Attribute {
    std::string name, value;
};

struct Tag {
    std::string name; // lower case
    std::vector<Attribute> attributes;
    size_t at = 0;
};

std::string entities(std::string s) {
    static const std::pair<const char*, const char*> table[] = {
        {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}};
    for (const auto& [from, to] : table)
        for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + std::strlen(to)))
            s.replace(at, std::strlen(from), to);
    return s;
}

// The document's start tags and their attributes, and its text between tags (outside comments and <style>).
struct Markup {
    std::vector<Tag> tags;
    std::vector<std::string> texts;
    std::vector<std::string> styles; // <style> contents
    std::string error;
};

Markup read_markup(const std::string& doc) {
    Markup m;
    size_t i = 0;
    while (i < doc.size()) {
        const size_t lt = doc.find('<', i);
        const std::string text = doc.substr(i, (lt == std::string::npos ? doc.size() : lt) - i);
        if (text.find_first_not_of(" \t\r\n") != std::string::npos) m.texts.push_back(entities(text));
        if (lt == std::string::npos) break;
        if (doc.compare(lt, 4, "<!--") == 0) {
            const size_t end = doc.find("-->", lt + 4);
            i = end == std::string::npos ? doc.size() : end + 3;
            continue;
        }
        if (doc.compare(lt, 9, "<![CDATA[") == 0) {
            const size_t end = doc.find("]]>", lt + 9);
            i = end == std::string::npos ? doc.size() : end + 3;
            continue;
        }
        if (lt + 1 < doc.size() && (doc[lt + 1] == '/' || doc[lt + 1] == '?' || doc[lt + 1] == '!')) {
            const size_t end = doc.find('>', lt);
            i = end == std::string::npos ? doc.size() : end + 1;
            continue;
        }
        // A start tag: its name, then attributes up to '>' (quoted values may hold '>').
        Tag t;
        t.at = lt;
        size_t k = lt + 1;
        while (k < doc.size() && !std::isspace(static_cast<unsigned char>(doc[k])) && doc[k] != '>' && doc[k] != '/') t.name += doc[k++];
        t.name = lower(t.name);
        while (k < doc.size() && doc[k] != '>') {
            if (std::isspace(static_cast<unsigned char>(doc[k])) || doc[k] == '/') {
                ++k;
                continue;
            }
            Attribute a;
            while (k < doc.size() && doc[k] != '=' && doc[k] != '>' && !std::isspace(static_cast<unsigned char>(doc[k])) && doc[k] != '/')
                a.name += doc[k++];
            while (k < doc.size() && std::isspace(static_cast<unsigned char>(doc[k]))) ++k;
            if (k < doc.size() && doc[k] == '=') {
                ++k;
                while (k < doc.size() && std::isspace(static_cast<unsigned char>(doc[k]))) ++k;
                if (k < doc.size() && (doc[k] == '"' || doc[k] == '\'')) {
                    const char q = doc[k++];
                    const size_t end = doc.find(q, k);
                    if (end == std::string::npos) {
                        m.error = "an unterminated attribute value";
                        return m;
                    }
                    a.value = entities(doc.substr(k, end - k));
                    k = end + 1;
                } else {
                    while (k < doc.size() && !std::isspace(static_cast<unsigned char>(doc[k])) && doc[k] != '>') a.value += doc[k++];
                }
            }
            a.name = lower(a.name);
            if (!a.name.empty()) t.attributes.push_back(std::move(a));
        }
        i = k < doc.size() ? k + 1 : doc.size();
        if (t.name == "style") {
            const size_t end = lower(doc.substr(i)).find("</style");
            const size_t stop = end == std::string::npos ? doc.size() : i + end;
            m.styles.push_back(doc.substr(i, stop - i));
            i = stop;
        }
        m.tags.push_back(std::move(t));
    }
    return m;
}

std::string strip_comments(const std::string& css) {
    std::string out;
    for (size_t i = 0; i < css.size();) {
        if (css.compare(i, 2, "/*") == 0) {
            const size_t end = css.find("*/", i + 2);
            i = end == std::string::npos ? css.size() : end + 2;
        } else {
            out += css[i++];
        }
    }
    return out;
}

// Each "name: value" in a style sheet or a style attribute (names lower case).
std::vector<std::pair<std::string, std::string>> declarations(const std::string& css_in) {
    const std::string css = strip_comments(css_in);
    std::vector<std::pair<std::string, std::string>> out;
    size_t start = 0;
    for (size_t i = 0; i <= css.size(); ++i) {
        if (i < css.size() && css[i] != ';' && css[i] != '{' && css[i] != '}') continue;
        const std::string part = css.substr(start, i - start);
        start = i + 1;
        const size_t colon = part.find(':');
        if (colon == std::string::npos) continue;
        std::string name = part.substr(0, colon);
        name.erase(0, name.find_first_not_of(" \t\r\n"));
        name.erase(name.find_last_not_of(" \t\r\n") + 1);
        // (a selector with a pseudo-class, "a:hover {", ends at '{' and has spaces or a selector's marks before it)
        if (name.empty() || name.find_first_of(" .#>[,") != std::string::npos) continue;
        out.emplace_back(lower(name), part.substr(colon + 1));
    }
    return out;
}

// The seconds in a time ("0.5s", "250ms"); negative when it is none.
double seconds_of(const std::string& token) {
    char* end = nullptr;
    const double v = std::strtod(token.c_str(), &end);
    if (end == token.c_str()) return -1;
    const std::string unit = lower(end);
    return unit == "s" ? v : unit == "ms" ? v / 1000 : -1;
}

// The references to files in a style sheet: url(...) and image(...) decorators' sources.
std::vector<std::string> style_files(const std::string& css) {
    std::vector<std::string> out;
    for (const char* fn : {"url(", "image("}) {
        for (size_t at = css.find(fn); at != std::string::npos; at = css.find(fn, at + 1)) {
            if (at > 0 && (std::isalnum(static_cast<unsigned char>(css[at - 1])) || css[at - 1] == '-')) continue;
            size_t k = at + std::strlen(fn);
            while (k < css.size() && std::isspace(static_cast<unsigned char>(css[k]))) ++k;
            const char q = k < css.size() && (css[k] == '"' || css[k] == '\'') ? css[k++] : 0;
            std::string path;
            while (k < css.size() && css[k] != (q ? q : ')') && (q || !std::isspace(static_cast<unsigned char>(css[k])))) path += css[k++];
            if (!path.empty()) out.push_back(path);
        }
    }
    return out;
}

// The style rules: RmlUi's basic rendering only, nothing flashing too fast, files inside the package (`from`: the
// file its references are from).
void check_style(const std::string& css, const std::string& where, const std::string& from, std::vector<std::string>& problems,
                 std::vector<std::string>& files) {
    static const std::set<std::string> refused{"box-shadow", "filter", "backdrop-filter", "mask-image"};
    for (const auto& [name, value] : declarations(css)) {
        if (refused.count(name)) problems.push_back(where + ": '" + name + "' needs rendering the HUD doesn't have");
        const std::string v = lower(value);
        // Lengths in dp, which the host scales with the module (text made at the size it's drawn); px would not scale.
        for (size_t at = v.find("px"); at != std::string::npos; at = v.find("px", at + 2)) {
            size_t k = at;
            while (k > 0 && (std::isdigit(static_cast<unsigned char>(v[k - 1])) || v[k - 1] == '.')) --k;
            const bool word_end = at + 2 >= v.size() || !std::isalnum(static_cast<unsigned char>(v[at + 2]));
            if (k < at && word_end && std::strtod(v.substr(k, at - k).c_str(), nullptr) != 0) {
                problems.push_back(where + ": '" + name + "' has a length in px; module lengths are in dp");
                break;
            }
        }
        if (v.find("gradient") != std::string::npos || v.find("shader(") != std::string::npos)
            problems.push_back(where + ": '" + name + "' uses a gradient or shader, which the HUD doesn't draw");
        if (name == "animation") {
            // Each animation: "<duration> [<tween>] [<delay>] [<count> | infinite] [alternate] [paused] <name>", comma separated.
            size_t start = 0;
            for (size_t i = 0; i <= v.size(); ++i) {
                if (i < v.size() && v[i] != ',') continue;
                const std::string one = v.substr(start, i - start);
                start = i + 1;
                double duration = -1;
                bool infinite = false, alternate = false;
                size_t p = 0;
                while (p < one.size()) {
                    while (p < one.size() && std::isspace(static_cast<unsigned char>(one[p]))) ++p;
                    std::string token;
                    while (p < one.size() && !std::isspace(static_cast<unsigned char>(one[p]))) token += one[p++];
                    if (token == "infinite") infinite = true;
                    else if (token == "alternate") alternate = true;
                    else if (duration < 0 && seconds_of(token) >= 0) duration = seconds_of(token);
                }
                // A cycle that repeats: on and off once a period (twice the duration when it goes back and forth).
                const double period = alternate ? 2 * duration : duration;
                if (infinite && duration >= 0 && (period <= 0 || 1 / period > kMaxFlashHz))
                    problems.push_back(where + ": an animation repeats more than 3 times a second");
            }
        }
    }
    for (const std::string& f : style_files(css)) {
        if (const auto path = resolve(from, f)) files.push_back(*path);
        else problems.push_back(where + ": '" + f + "' is outside the package");
    }
}

// --- Bindings -----------------------------------------------------------------------------------------------------

struct Scope {
    const Module* module = nullptr;
    std::set<std::string> reads;
    std::vector<std::pair<std::string, std::string>> aliases; // a data-for's name, and what it walks ("timing.sectors")
};

// Checks the names in one data expression (or a data-for's "alias, index : expression").
void check_expression(const std::string& expr, Scope& scope, const std::string& where, std::vector<std::string>& problems) {
    const auto& fields = api_fields();
    size_t i = 0;
    bool after_pipe = false;
    while (i < expr.size()) {
        const char c = expr[i];
        if (c == '\'' || c == '"') {
            const size_t end = expr.find(c, i + 1);
            i = end == std::string::npos ? expr.size() : end + 1;
            after_pipe = false;
            continue;
        }
        if (c == '|' && (i + 1 >= expr.size() || expr[i + 1] != '|') && (i == 0 || expr[i - 1] != '|')) {
            after_pipe = true, ++i;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            while (i < expr.size() && (std::isalnum(static_cast<unsigned char>(expr[i])) || expr[i] == '.')) ++i;
            continue;
        }
        if (!(std::isalpha(static_cast<unsigned char>(c)) || c == '_')) {
            if (!std::isspace(static_cast<unsigned char>(c))) after_pipe = false;
            ++i;
            continue;
        }
        // A name: "a.b.c", "a[0].b".
        std::vector<std::string> parts(1);
        while (i < expr.size()) {
            const char d = expr[i];
            if (std::isalnum(static_cast<unsigned char>(d)) || d == '_') {
                parts.back() += d, ++i;
            } else if (d == '.') {
                parts.emplace_back(), ++i;
            } else if (d == '[') {
                const size_t end = expr.find(']', i);
                i = end == std::string::npos ? expr.size() : end + 1;
            } else {
                break;
            }
        }
        if (after_pipe) {
            if (!transform_names().count(parts[0])) problems.push_back(where + ": no transform '" + parts[0] + "'");
            after_pipe = false;
            continue;
        }
        const std::string& head = parts[0];
        if (head == "true" || head == "false") continue;
        if (head == "settings") {
            if (parts.size() < 2 || !scope.module || !scope.module->setting(parts[1]))
                problems.push_back(where + ": no setting '" + (parts.size() > 1 ? parts[1] : "") + "' in the module's");
            continue;
        }
        const auto alias = std::find_if(scope.aliases.rbegin(), scope.aliases.rend(), [&](const auto& a) { return a.first == head; });
        if (alias != scope.aliases.rend()) {
            if (alias->second == "timing.sectors" && parts.size() > 1 && !sector_fields().count(parts[1]))
                problems.push_back(where + ": a sector has no '" + parts[1] + "'");
            if (alias->second == "race.standings" && parts.size() > 1 && !standing_fields().count(parts[1]))
                problems.push_back(where + ": a standing has no '" + parts[1] + "'");
            continue;
        }
        const auto ns = fields.find(head);
        if (ns == fields.end()) {
            problems.push_back(where + ": '" + head + "' is not in the HUD API");
            continue;
        }
        if (!scope.reads.count(head)) problems.push_back(where + ": '" + head + "' is not in the module's reads");
        if (parts.size() < 2 || !ns->second.count(parts[1]))
            problems.push_back(where + ": '" + head + "' has no '" + (parts.size() > 1 ? parts[1] : "") + "'");
        else if (head == "timing" && parts[1] == "sectors" && parts.size() > 2 && !sector_fields().count(parts[2]))
            problems.push_back(where + ": a sector has no '" + parts[2] + "'");
        else if (head == "race" && parts[1] == "standings" && parts.size() > 2 && !standing_fields().count(parts[2]))
            problems.push_back(where + ": a standing has no '" + parts[2] + "'");
    }
}

// The {{ ... }} in a text.
void check_text(const std::string& text, Scope& scope, const std::string& where, std::vector<std::string>& problems) {
    for (size_t at = text.find("{{"); at != std::string::npos; at = text.find("{{", at + 2)) {
        const size_t end = text.find("}}", at + 2);
        if (end == std::string::npos) break;
        check_expression(text.substr(at + 2, end - at - 2), scope, where, problems);
    }
}

void check_document(const Package& p, const Module& m, const Reader& read, std::vector<std::string>& problems,
                    std::vector<std::string>& files) {
    const std::string where = m.document;
    const std::optional<std::string> doc = read(m.document);
    if (!doc) {
        problems.push_back(where + ": cannot be read");
        return;
    }
    const Markup markup = read_markup(*doc);
    if (!markup.error.empty()) problems.push_back(where + ": " + markup.error);
    Scope scope;
    scope.module = &m;
    scope.reads.insert(m.reads.begin(), m.reads.end());
    int elements = 0;
    bool in_body = false;
    for (const Tag& t : markup.tags) {
        if (t.name == "body") in_body = true;
        if (in_body) ++elements;
        if (t.name == "script") problems.push_back(where + ": scripts aren't allowed");
        if (t.name == "link") {
            std::string href, type;
            for (const Attribute& a : t.attributes) {
                if (a.name == "href") href = a.value;
                if (a.name == "type") type = lower(a.value);
            }
            if (type == "text/rcss" || ends_with(lower(href), ".rcss")) {
                const std::optional<std::string> path = resolve(m.document, href);
                if (!path) {
                    problems.push_back(where + ": the style sheet '" + href + "' is outside the package");
                } else if (const auto css = read(*path)) {
                    files.push_back(*path);
                    check_style(*css, *path, *path, problems, files);
                } else {
                    problems.push_back(where + ": the style sheet '" + href + "' cannot be read");
                }
            } else {
                problems.push_back(where + ": only style sheets may be linked");
            }
        }
        for (const Attribute& a : t.attributes) {
            if (a.name.size() > 2 && a.name.compare(0, 2, "on") == 0) problems.push_back(where + ": event handlers aren't allowed ('" + a.name + "')");
            if (a.name.compare(0, 11, "data-event-") == 0) problems.push_back(where + ": event bindings aren't allowed ('" + a.name + "')");
            if (a.name == "style") check_style(a.value, where, m.document, problems, files);
            if (a.name == "src") {
                if (const auto path = resolve(m.document, a.value)) files.push_back(*path);
                else problems.push_back(where + ": '" + a.value + "' is outside the package");
            }
            if (a.name == "data-for") {
                // "name, index : expression", "name : expression", or "expression" (then "it" and "it_index").
                const size_t colon = a.value.find(':');
                const std::string names = colon == std::string::npos ? "it, it_index" : a.value.substr(0, colon);
                const std::string walked = colon == std::string::npos ? a.value : a.value.substr(colon + 1);
                check_expression(walked, scope, where, problems);
                std::string w = walked;
                w.erase(0, w.find_first_not_of(" \t"));
                w.erase(w.find_last_not_of(" \t") + 1);
                size_t start = 0;
                for (size_t k = 0; k <= names.size(); ++k) {
                    if (k < names.size() && names[k] != ',') continue;
                    std::string n = names.substr(start, k - start);
                    n.erase(0, n.find_first_not_of(" \t"));
                    n.erase(n.find_last_not_of(" \t") + 1);
                    if (!n.empty()) scope.aliases.emplace_back(n, start == 0 ? w : "");
                    start = k + 1;
                }
            } else if (a.name.compare(0, 5, "data-") == 0 && a.name != "data-model" && a.name.compare(0, 11, "data-alias-") != 0) {
                check_expression(a.value, scope, where, problems);
            } else if (a.name == "data-model" && a.value != "hud") {
                problems.push_back(where + ": the data model is 'hud', not '" + a.value + "'");
            }
        }
    }
    for (const std::string& text : markup.texts) check_text(text, scope, where, problems);
    for (const std::string& css : markup.styles) check_style(css, where, m.document, problems, files);
    if (elements > kMaxElements)
        problems.push_back(where + ": " + std::to_string(elements) + " elements, more than " + std::to_string(kMaxElements));
    (void)p;
}

bool is_variable_font(const std::string& font) {
    // An sfnt's table directory: a 'fvar' table makes it variable.
    if (font.size() < 12) return false;
    const auto u16 = [&](size_t at) { return at + 2 <= font.size() ? unsigned(static_cast<unsigned char>(font[at])) << 8 | static_cast<unsigned char>(font[at + 1]) : 0u; };
    const unsigned tables = u16(4);
    for (unsigned t = 0; t < tables; ++t) {
        const size_t at = 12 + size_t(t) * 16;
        if (at + 4 > font.size()) break;
        if (font.compare(at, 4, "fvar") == 0) return true;
    }
    return false;
}

bool is_font(const std::string& font) {
    if (font.size() < 12) return false;
    return font.compare(0, 4, std::string("\0\1\0\0", 4)) == 0 || font.compare(0, 4, "OTTO") == 0 || font.compare(0, 4, "true") == 0;
}

} // namespace

bool package_id_ok(std::string_view id) {
    if (id.empty() || id.size() > 64 || id.find("..") != std::string_view::npos) return false;
    if (!((id[0] >= 'a' && id[0] <= 'z') || (id[0] >= '0' && id[0] <= '9'))) return false;
    for (const char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_')) return false;
    return true;
}

void check_placement(const Placement& pl, const Module& m, Target target, const std::string& where, std::vector<std::string>& problems) {
    const std::string name = "'" + pl.package + "/" + pl.module + "'";
    if (!m.for_target(target)) problems.push_back(where + ": " + name + " is not for the " + target_name(target));
    for (const auto& [key, value] : pl.settings.as_object()) {
        const Setting* s = m.setting(key);
        if (!s) problems.push_back(where + ": " + name + " has no setting '" + key + "'");
        else if (value.type() != s->value.type()) problems.push_back(where + ": " + name + " setting '" + key + "' is the wrong type");
        else if (s->type == "enum" && std::find(s->options.begin(), s->options.end(), value.as_string()) == s->options.end())
            problems.push_back(where + ": " + name + " setting '" + key + "' has no option '" + value.as_string() + "'");
    }
}

const char* target_name(Target t) { return t == Target::Headset ? "headset" : "desktop"; }

std::optional<Target> target_named(std::string_view name) {
    if (name == "desktop") return Target::Desktop;
    if (name == "headset") return Target::Headset;
    return std::nullopt;
}

Reference reference(Target t) { return t == Target::Headset ? Reference{1280, 720} : Reference{1920, 1080}; }

bool Module::for_target(Target t) const { return std::find(targets.begin(), targets.end(), t) != targets.end(); }

const Setting* Module::setting(std::string_view id) const {
    for (const Setting& s : settings)
        if (s.id == id) return &s;
    return nullptr;
}

const Module* Package::module(std::string_view id) const {
    for (const Module& m : modules)
        if (m.id == id) return &m;
    return nullptr;
}

std::string Package::layout(Target t) const {
    for (const auto& [target, path] : layouts)
        if (target == t) return path;
    return {};
}

std::optional<Anchor> anchor_named(std::string_view name) {
    static const std::pair<const char*, Anchor> names[] = {
        {"top-left", Anchor::TopLeft}, {"top", Anchor::Top},       {"top-right", Anchor::TopRight},
        {"left", Anchor::Left},        {"center", Anchor::Center}, {"right", Anchor::Right},
        {"bottom-left", Anchor::BottomLeft}, {"bottom", Anchor::Bottom}, {"bottom-right", Anchor::BottomRight}};
    for (const auto& [n, a] : names)
        if (name == n) return a;
    return std::nullopt;
}

Box place(const Placement& p, int module_width, int module_height, Target target, int width, int height) {
    const Reference ref = reference(target);
    const double k = double(height) / ref.height; // target pixels a reference pixel
    const double scale = k * p.scale;
    const int a = int(p.anchor);
    const double fx = (a % 3) * 0.5, fy = (a / 3) * 0.5; // 0, 1/2, 1 across and down
    Box b;
    b.scale = scale;
    b.x = fx * width + p.x * k - fx * module_width * scale;
    b.y = fy * height + p.y * k - fy * module_height * scale;
    return b;
}

std::optional<Package> parse_manifest(std::string_view text, std::vector<std::string>& problems) {
    std::string error;
    const std::optional<json::Value> j = json::parse(text, &error);
    if (!j) {
        problems.push_back("package.json: " + error);
        return std::nullopt;
    }
    if (!j->is_object()) {
        problems.push_back("package.json: not an object");
        return std::nullopt;
    }
    const size_t before = problems.size();
    Package p;
    const json::Value& v = *j;
    p.id = v["id"].as_string(), p.version = v["version"].as_string(), p.name = v["name"].as_string();
    p.license = v["license"].as_string(), p.theme = v["theme"].as_string();
    for (const json::Value& a : v["authors"].as_array()) p.authors.push_back(a.as_string());
    if (!id_ok(p.id)) problems.push_back("package.json: 'id' must be lower-case letters, digits, '.', '-' or '_'");
    if (p.version.empty()) problems.push_back("package.json: no 'version'");
    if (!parse_version(v["hud_api"].as_string(), p.api_major, p.api_minor)) problems.push_back("package.json: 'hud_api' must be \"<major>.<minor>\"");
    if (!v["modules"].is_array() || v["modules"].as_array().empty()) problems.push_back("package.json: no 'modules'");
    std::set<std::string> ids;
    for (const json::Value& mv : v["modules"].as_array()) {
        Module m;
        m.id = mv["id"].as_string(), m.name = mv["name"].as_string(), m.document = mv["document"].as_string();
        const std::string where = "package.json: module '" + m.id + "'";
        if (!id_ok(m.id) || m.id.find('.') != std::string::npos) problems.push_back(where + ": 'id' must be lower-case letters, digits, '-' or '_'");
        if (!ids.insert(m.id).second) problems.push_back(where + ": named twice");
        if (m.document.empty()) problems.push_back(where + ": no 'document'");
        const json::Value& size = mv["size"];
        if (size.as_array().size() == 2) m.width = int(size.as_array()[0].as_number()), m.height = int(size.as_array()[1].as_number());
        if (m.width <= 0 || m.height <= 0 || m.width > 3840 || m.height > 2160) problems.push_back(where + ": 'size' must be [width, height] in pixels");
        for (const json::Value& t : mv["targets"].as_array()) {
            if (const auto target = target_named(t.as_string())) m.targets.push_back(*target);
            else problems.push_back(where + ": no target '" + t.as_string() + "'");
        }
        if (m.targets.empty()) problems.push_back(where + ": no 'targets'");
        for (const json::Value& r : mv["reads"].as_array()) m.reads.push_back(r.as_string());
        for (const json::Value& sv : mv["settings"].as_array()) {
            Setting s;
            s.id = sv["id"].as_string(), s.name = sv["name"].as_string();
            s.type = sv.has("type") ? sv["type"].as_string() : "number";
            s.value = sv["default"];
            s.min = sv["min"].as_number(), s.max = sv["max"].as_number();
            for (const json::Value& o : sv["options"].as_array()) s.options.push_back(o.as_string());
            const std::string sw = where + ": setting '" + s.id + "'";
            if (!id_ok(s.id) || s.id.find('.') != std::string::npos) problems.push_back(sw + ": 'id' must be lower-case letters, digits, '-' or '_'");
            const bool fits = (s.type == "bool" && s.value.is_bool()) || (s.type == "number" && s.value.is_number()) ||
                              (s.type == "enum" && s.value.is_string() &&
                               std::find(s.options.begin(), s.options.end(), s.value.as_string()) != s.options.end()) ||
                              (s.type == "color" && s.value.is_string() && !s.value.as_string().empty() && s.value.as_string()[0] == '#');
            if (!fits) problems.push_back(sw + ": its 'default' doesn't fit its type ('" + s.type + "')");
            m.settings.push_back(std::move(s));
        }
        p.modules.push_back(std::move(m));
    }
    for (const auto& [target, path] : v["layouts"].as_object()) {
        if (const auto t = target_named(target)) p.layouts.emplace_back(*t, path.as_string());
        else problems.push_back("package.json: 'layouts' has no target '" + target + "'");
    }
    for (const json::Value& f : v["fonts"].as_array()) p.fonts.push_back(f.as_string());
    if (problems.size() > before) return std::nullopt;
    return p;
}

std::optional<Layout> parse_layout(std::string_view text, const std::string& own_package, std::vector<std::string>& problems) {
    std::string error;
    const std::optional<json::Value> j = json::parse(text, &error);
    if (!j || !j->is_object()) {
        problems.push_back("layout: " + (j ? std::string("not an object") : error));
        return std::nullopt;
    }
    const size_t before = problems.size();
    Layout l;
    if (const auto t = target_named((*j)["target"].as_string())) l.target = *t;
    else problems.push_back("layout: 'target' must be \"desktop\" or \"headset\"");
    for (const json::Value& mv : (*j)["modules"].as_array()) {
        Placement p;
        const std::string name = mv["module"].as_string();
        const size_t slash = name.find('/');
        p.package = slash == std::string::npos ? own_package : name.substr(0, slash);
        p.module = slash == std::string::npos ? name : name.substr(slash + 1);
        if (slash == std::string::npos && own_package.empty())
            problems.push_back("layout: '" + name + "': name it as <package>/<module>");
        else if (p.package.empty() || p.module.empty()) problems.push_back("layout: a module with no name");
        else if (!package_id_ok(p.package)) problems.push_back("layout: '" + name + "': no such package id");
        if (const auto a = anchor_named(mv.has("anchor") ? mv["anchor"].as_string() : "top-left")) p.anchor = *a;
        else problems.push_back("layout: '" + name + "': no anchor '" + mv["anchor"].as_string() + "'");
        const auto& offset = mv["offset"].as_array();
        if (offset.size() == 2) p.x = offset[0].as_number(), p.y = offset[1].as_number();
        p.scale = mv.has("scale") ? mv["scale"].as_number(1) : 1;
        if (!(p.scale >= 0.25 && p.scale <= 4)) problems.push_back("layout: '" + name + "': 'scale' must be 0.25..4");
        p.settings = mv["settings"];
        for (const json::Value& k : mv["sessions"].as_array()) {
            const std::string kind = k.as_string();
            if (kind != "hotlap" && kind != "practice" && kind != "race" && kind != "freeroam")
                problems.push_back("layout: '" + name + "': no session kind '" + kind + "' (hotlap, practice, race, freeroam)");
            p.sessions.push_back(kind);
        }
        l.modules.push_back(std::move(p));
    }
    if (problems.size() > before) return std::nullopt;
    return l;
}

bool package_path_ok(std::string_view path) {
    if (path.empty() || path[0] == '/' || path.find('\\') != std::string_view::npos || path.find(':') != std::string_view::npos)
        return false;
    size_t start = 0;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i < path.size() && path[i] != '/') continue;
        const std::string_view part = path.substr(start, i - start);
        if (part == ".." || part.empty()) return false;
        start = i + 1;
    }
    return true;
}

std::vector<std::string> validate(const Package& p, const Reader& read, bool builtin) {
    std::vector<std::string> problems;
    if (!builtin && p.id.compare(0, 7, "openac.") == 0) problems.push_back("the id prefix 'openac.' is the game's own");
    if (p.api_major != kApiMajor || p.api_minor > kApiMinor)
        problems.push_back("written for HUD API " + std::to_string(p.api_major) + "." + std::to_string(p.api_minor) +
                           "; this game has " + std::to_string(kApiMajor) + "." + std::to_string(kApiMinor));
    std::vector<std::string> files{"package.json"};
    const auto& fields = api_fields();
    for (const Module& m : p.modules) {
        for (const std::string& r : m.reads)
            if (!fields.count(r)) problems.push_back("module '" + m.id + "' reads '" + r + "', which is not in the HUD API");
        if (!package_path_ok(m.document)) {
            problems.push_back("module '" + m.id + "': its document is outside the package");
            continue;
        }
        files.push_back(m.document);
        check_document(p, m, read, problems, files);
    }
    if (!p.theme.empty()) {
        if (!package_path_ok(p.theme)) {
            problems.push_back("the theme is outside the package");
        } else if (const auto css = read(p.theme)) {
            files.push_back(p.theme);
            check_style(*css, p.theme, p.theme, problems, files);
        } else {
            problems.push_back("the theme '" + p.theme + "' cannot be read");
        }
    }
    if (int(p.fonts.size()) > kMaxFonts) problems.push_back(std::to_string(p.fonts.size()) + " fonts, more than " + std::to_string(kMaxFonts));
    for (const std::string& f : p.fonts) {
        const std::string l = lower(f);
        if (!package_path_ok(f)) {
            problems.push_back("the font '" + f + "' is outside the package");
        } else if (!ends_with(l, ".ttf") && !ends_with(l, ".otf")) {
            problems.push_back("the font '" + f + "' is not TTF or OTF");
        } else if (const auto font = read(f); !font || !is_font(*font)) {
            problems.push_back("the font '" + f + "' cannot be read as one");
        } else if (is_variable_font(*font)) {
            problems.push_back("the font '" + f + "' is variable: the HUD takes static fonts");
        } else {
            files.push_back(f);
        }
    }
    for (const auto& [target, path] : p.layouts) {
        const std::string where = std::string("the ") + target_name(target) + " layout";
        if (!package_path_ok(path)) {
            problems.push_back(where + " is outside the package");
            continue;
        }
        const auto text = read(path);
        if (!text) {
            problems.push_back(where + " cannot be read");
            continue;
        }
        files.push_back(path);
        std::vector<std::string> lp;
        const std::optional<Layout> l = parse_layout(*text, p.id, lp);
        for (const std::string& s : lp) problems.push_back(where + ": " + s);
        if (!l) continue;
        if (l->target != target) problems.push_back(where + " says it is for the " + target_name(l->target));
        for (const Placement& pl : l->modules) {
            if (pl.package != p.id) continue; // another package's: checked when the layout is loaded
            const Module* m = p.module(pl.module);
            if (!m) {
                problems.push_back(where + ": no module '" + pl.module + "'");
                continue;
            }
            check_placement(pl, *m, target, where, problems);
        }
    }
    // The files the package uses: inside it, and within the limits.
    size_t bytes = 0;
    std::set<std::string> counted;
    for (const std::string& f : files) {
        if (!package_path_ok(f)) {
            problems.push_back("'" + f + "' is outside the package");
            continue;
        }
        if (!counted.insert(f).second) continue;
        const auto data = read(f);
        if (!data) {
            problems.push_back("'" + f + "' cannot be read");
            continue;
        }
        bytes += data->size();
        const std::string l = lower(f);
        if (ends_with(l, ".png") || ends_with(l, ".jpg") || ends_with(l, ".jpeg") || ends_with(l, ".tga")) {
            int w = 0, h = 0, n = 0;
            if (!stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(data->data()), int(data->size()), &w, &h, &n))
                problems.push_back("the image '" + f + "' cannot be read");
            else if (w > kMaxImageSide || h > kMaxImageSide)
                problems.push_back("the image '" + f + "' is " + std::to_string(w) + "x" + std::to_string(h) + ", larger than 1024x1024");
        }
    }
    if (bytes > kMaxPackageBytes) problems.push_back(std::to_string(bytes) + " bytes, more than 8 MB");
    return problems;
}

} // namespace openac::hud
