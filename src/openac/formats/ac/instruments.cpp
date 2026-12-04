#include "openac/formats/ac/instruments.h"


#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// (A copy of its own: the app's (ui_font.cpp) is not linked into every program that imports a car.)
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace openac::ac {

namespace scene = gt3r::scene;

namespace {

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::vector<Instrument> read_digital_instruments(const AcIni& ini, std::vector<std::string>& notes) {
    std::vector<Instrument> out;
    // [RPM_SERIE_n]: lamps PREFIX + START_INDEX .. END_INDEX over RPM_START .. RPM_END, the first lit from RPM_START.
    for (const std::string& s : ini.sections_starting("RPM_SERIE_")) {
        const std::string prefix = ini.get(s, "PREFIX").value_or("");
        const int first = int(ini.number(s, "START_INDEX", 0)), last = int(ini.number(s, "END_INDEX", -1));
        const float from = ini.number(s, "RPM_START", 0), to = ini.number(s, "RPM_END", 0);
        if (prefix.empty() || last < first || last - first > 255) continue;
        Instrument in;
        in.name = "rpm_" + s.substr(10), in.input = "rpm";
        const int count = last - first + 1;
        for (int i = first; i <= last; ++i) in.lamps.push_back({prefix + std::to_string(i), from + float(i - first) * (to - from) / float(count)});
        out.push_back(std::move(in));
    }
    // [WATER_TEMP_n]: LED_COUNT lamps PREFIX + 0 .. over START_TEMP .. END_TEMP.
    for (const std::string& s : ini.sections_starting("WATER_TEMP_")) {
        const std::string prefix = ini.get(s, "PREFIX").value_or("");
        const int count = int(ini.number(s, "LED_COUNT", 0));
        const float from = ini.number(s, "START_TEMP", 0), to = ini.number(s, "END_TEMP", 0);
        if (prefix.empty() || count <= 0 || count > 256) continue;
        Instrument in;
        in.name = "water_" + s.substr(11), in.input = "water_c";
        for (int i = 0; i < count; ++i) in.lamps.push_back({prefix + std::to_string(i), from + float(i) * (to - from) / float(count)});
        out.push_back(std::move(in));
    }
    // [FUEL_n]: one lamp each, OBJECT_NAME, shown from FUEL_SWITCH litres on: one bar, in the sections' order.
    Instrument fuel;
    fuel.name = "fuel", fuel.input = "fuel_l";
    for (const std::string& s : ini.sections_starting("FUEL_"))
        if (const auto o = ini.get(s, "OBJECT_NAME"))
            if (fuel.lamps.size() < 256) fuel.lamps.push_back({*o, ini.number(s, "FUEL_SWITCH", 0)});
    if (!fuel.lamps.empty()) out.push_back(std::move(fuel));
    // [LED_n]: one lamp, OBJECT_NAME, lit (EMISSIVE, DIFFUSE) from RPM_SWITCH on, blinking BLINK_HZ times a second
    // from BLINK_SWITCH on.
    for (const std::string& s : ini.sections_starting("LED_"))
        if (const auto o = ini.get(s, "OBJECT_NAME"); o && !o->empty()) {
            Instrument in;
            in.name = "led_" + s.substr(4), in.input = "rpm";
            in.lamps.push_back({*o, ini.number(s, "RPM_SWITCH", 0)});
            in.led = true;
            in.emissive = ini.vec3(s, "EMISSIVE").value_or(std::array<float, 3>{});
            in.diffuse = ini.number(s, "DIFFUSE", -1);
            in.blink_from = ini.number(s, "BLINK_SWITCH", 0), in.blink_hz = std::max(ini.number(s, "BLINK_HZ", 0), 0.0f);
            out.push_back(std::move(in));
        }
    // [ITEM_n]: a readout of TYPE SPEED (UNITS KMH, MPH), RPM, GEAR, FUEL (DECIMALS, PREFIX, POSTFIX) or PLACE_HOLDER
    // (its TEXT).
    for (const std::string& s : ini.sections_starting("ITEM_")) {
        const std::string type = upper(ini.get(s, "TYPE").value_or(""));
        Instrument in;
        in.name = "item_" + s.substr(5);
        auto digits = [&](const std::string& head, int most, const std::string& tail) {
            for (int n = 1; n <= most; ++n) in.layouts.push_back(head + std::string(size_t(n), kDigit) + tail);
        };
        if (type == "SPEED") in.input = upper(ini.get(s, "UNITS").value_or("KMH")) == "MPH" ? "speed_mph" : "speed_kmh", digits("", 3, "");
        else if (type == "RPM") in.input = "rpm", digits("", 5, "");
        else if (type == "GEAR") in.input = "gear", in.layouts = {"R", "N"}, digits("", 2, "");
        else if (type == "FUEL") {
            in.input = "fuel_l";
            in.decimals = std::clamp(int(ini.number(s, "DECIMALS", 0)), 0, 3);
            in.prefix = ini.get(s, "PREFIX").value_or(""), in.postfix = ini.get(s, "POSTFIX").value_or("");
            digits(in.prefix, 3, (in.decimals > 0 ? "." + std::string(size_t(in.decimals), kDigit) : "") + in.postfix);
        } else if (type == "PLACE_HOLDER" && !ini.get(s, "TEXT").value_or("").empty()) {
            in.layouts = {*ini.get(s, "TEXT")};
        } else {
            notes.push_back("digital_instruments.ini [" + s + "] TYPE=" + type + " is not shown");
            continue;
        }
        in.parent = ini.get(s, "PARENT").value_or("");
        if (in.parent.empty()) {
            notes.push_back("digital_instruments.ini [" + s + "] has no PARENT: not shown");
            continue;
        }
        in.position = ini.vec3(s, "POSITION").value_or(std::array<float, 3>{});
        in.size = std::clamp(ini.number(s, "SIZE", 0.01f), 0.001f, 0.2f);
        in.font = ini.get(s, "FONT").value_or("");
        if (const auto c = ini.vec3(s, "COLOR"))
            for (size_t k = 0; k < 3; ++k) in.color[k] = u8(std::clamp((*c)[k], 0.0f, 255.0f));
        const std::string align = upper(ini.get(s, "ALIGN").value_or("LEFT"));
        in.align = align == "CENTER" ? 0 : align == "RIGHT" ? 1 : -1;
        out.push_back(std::move(in));
    }
    if (!ini.sections_starting("DIGITAL_").empty()) notes.push_back("digital_instruments.ini [DIGITAL_n] sections are not read");
    return out;
}

float Needle::angle(float value) const {
    if (!table.empty()) return lut_at(table, value);
    return zero + step * (std::max(value, min_value) - min_value);
}

std::vector<Needle> read_analog_instruments(const AcIni& ini, const std::map<std::string, std::string>& files,
                                            std::vector<std::string>& notes) {
    std::vector<Needle> out;
    for (const std::string& s : ini.sections_starting("")) {
        std::string input, node; // node: the needle's when OBJECT_NAME is empty (the SDK guide's ARROW_ names)
        if (s == "RPM_INDICATOR") input = "rpm", node = "ARROW_RPM";
        else if (s == "SPEED_INDICATOR") input = "speed_kmh", node = "ARROW_SPEED";
        else if (s.rfind("TURBO_INDICATOR", 0) == 0) input = "boost_bar", node = s == "TURBO_INDICATOR" ? "ARROW_TURBO" : "";
        else if (s == "FUEL_INDICATOR") input = "fuel_l", node = "ARROW_FUEL";
        else if (s == "WATER_TEMP") input = "water_c", node = "ARROW_WATER_TEMP";
        else if (s.rfind("PLACE_HOLDER", 0) != 0) {
            notes.push_back("analog_instruments.ini [" + s + "] is not read");
            continue;
        }
        Needle n;
        n.name = s, n.input = input;
        n.node = ini.get(s, "OBJECT_NAME").value_or(""), n.max_node = ini.get(s, "OBJECT_NAME_MAX").value_or("");
        if (n.node.empty()) n.node = node;
        if (n.node.empty() && n.max_node.empty()) continue;
        n.zero = ini.number(s, "ZERO", 0), n.step = ini.number(s, "STEP", 0), n.min_value = ini.number(s, "MIN_VALUE", 0);
        // The table: inline, (x=y|x=y|...), or a .lut file of the car's data.
        if (const auto lut = ini.get(s, "LUT"); lut && !lut->empty()) {
            std::string t = *lut;
            if (t.front() == '(') {
                std::string lines;
                for (char c : t) lines += c == '|' ? '\n' : c == '=' ? '|' : (c == '(' || c == ')') ? ' ' : c;
                n.table = parse_lut(lines);
            } else if (const auto f = files.find(t); f != files.end()) {
                n.table = parse_lut(f->second);
            } else {
                notes.push_back("analog_instruments.ini [" + s + "] LUT " + t + " is not among the car's files");
            }
        }
        out.push_back(std::move(n));
    }
    return out;
}

float ReadoutFont::width(char c) const {
    const int k = int(static_cast<unsigned char>(c)) - ' ';
    if (k < 0 || size_t(k) >= u.size()) return 0;
    const float end = size_t(k) + 1 < u.size() ? u[size_t(k) + 1] : 1.0f;
    return std::max(end - u[size_t(k)], 0.0f);
}

ReadoutFont read_readout_font(const std::string& text, Picture strip) {
    ReadoutFont f;
    f.strip = std::move(strip);
    const char* p = text.c_str();
    char* end = nullptr;
    for (float v = std::strtof(p, &end); end != p && f.u.size() < 96; v = std::strtof(p, &end)) f.u.push_back(v), p = end;
    return f;
}

ReadoutFont readout_font_from_ttf(ByteSpan ttf) {
    ReadoutFont out;
    stbtt_fontinfo f;
    if (ttf.empty() || !stbtt_InitFont(&f, ttf.data(), stbtt_GetFontOffsetForIndex(ttf.data(), 0))) return out;
    // A line 64 pixels high, the digits 34 of them standing on its 42nd row (as the game's own fonts are drawn).
    const int line = 64, base = 42;
    int x0, y0, x1, y1;
    stbtt_GetCodepointBox(&f, '0', &x0, &y0, &x1, &y1);
    const float px = 34.0f / float(std::max(y1 - y0, 1));
    std::vector<int> at;
    int width = 0;
    for (int c = ' '; c <= '~'; ++c) {
        int advance, bearing;
        stbtt_GetCodepointHMetrics(&f, c, &advance, &bearing);
        at.push_back(width);
        width += std::max(int(std::ceil(float(advance) * px)), 1);
    }
    out.strip.width = u32(width), out.strip.height = u32(line);
    out.strip.rgba.assign(size_t(width) * line, 0xff000000u);
    for (int c = ' '; c <= '~'; ++c) {
        int w, h, xoff, yoff;
        unsigned char* b = stbtt_GetCodepointBitmap(&f, 0, px, c, &w, &h, &xoff, &yoff);
        if (!b) continue;
        const int left = at[size_t(c - ' ')], cell = (c < '~' ? at[size_t(c - ' ') + 1] : width) - left;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const int tx = left + std::clamp(x + xoff, 0, cell - 1), ty = base + yoff + y;
                if (ty < 0 || ty >= line) continue;
                const u32 v = b[size_t(y) * size_t(w) + size_t(x)];
                u32& t = out.strip.rgba[size_t(ty) * size_t(width) + size_t(tx)];
                t = std::max(t, 0xff000000u | v | v << 8 | v << 16);
            }
        stbtt_FreeBitmap(b, nullptr);
    }
    for (const int a : at) out.u.push_back(float(a) / float(width));
    return out;
}

Readout readout_model(const Instrument& in, const ReadoutFont& font, const std::array<float, 3>& origin,
                      const std::array<float, 3>& right, const std::array<float, 3>& up) {
    Readout r;
    scene::Model& m = r.model;
    m.name = in.name;
    if (font.strip.width == 0 || font.strip.height == 0 || font.u.empty()) return r;
    // The font's picture in the readout's color, as opaque as the picture is bright.
    scene::Texture t;
    t.name = in.name + "_font";
    t.width = font.strip.width, t.height = font.strip.height;
    t.rgba.resize(font.strip.rgba.size());
    const u32 rgb = u32(in.color[0]) | u32(in.color[1]) << 8 | u32(in.color[2]) << 16;
    for (size_t i = 0; i < t.rgba.size(); ++i) {
        const u32 p = font.strip.rgba[i];
        const u32 lum = std::max({p & 0xffu, p >> 8 & 0xffu, p >> 16 & 0xffu});
        t.rgba[i] = rgb | (lum * (p >> 24) / 255u) << 24;
    }
    t.clamp_u = t.clamp_v = true;
    m.textures.push_back(std::move(t));

    // Metres along the line per unit of the picture's width: the line `size` high.
    const float per_u = in.size * float(font.strip.width) / float(font.strip.height);
    const std::array<float, 3> n = {right[1] * up[2] - right[2] * up[1], right[2] * up[0] - right[0] * up[2], right[0] * up[1] - right[1] * up[0]};
    auto at = [&](float x, float y) {
        scene::Vertex v;
        for (size_t k = 0; k < 3; ++k) v.pos[k] = origin[k] + right[k] * x + up[k] * y + n[k] * 0.0003f, v.normal[k] = n[k];
        return v;
    };
    auto glyph = [&](char c, float left) {
        scene::Mesh mesh;
        mesh.name = in.name + "_" + std::to_string(m.meshes.size());
        const float u0 = font.u[size_t(c - ' ')], u1 = u0 + font.width(c), x1 = left + (u1 - u0) * per_u;
        scene::Vertex a = at(left, in.size), b = at(left, 0), cc = at(x1, in.size), d = at(x1, 0);
        a.uv[0] = u0, a.uv[1] = 0, b.uv[0] = u0, b.uv[1] = 1, cc.uv[0] = u1, cc.uv[1] = 0, d.uv[0] = u1, d.uv[1] = 1;
        mesh.vertices = {a, b, cc, d};
        // Facing the viewer: counter-clockwise seen from the side right x up points to.
        mesh.indices = {0, 1, 2, 2, 1, 3};
        scene::Primitive pr;
        pr.index_count = 6;
        pr.texture = 0;
        pr.flags = scene::kAlphaBlend;
        pr.material.valid = true; // (self-lit: the picture's color as it is)
        for (int k = 0; k < 3; ++k) pr.material.emission[k] = 1;
        mesh.primitives.push_back(pr);
        m.meshes.push_back(std::move(mesh));
    };
    for (const std::string& layout : in.layouts) {
        float total = 0;
        for (char c : layout) total += font.width(c == kDigit ? '0' : c) * per_u;
        float x = in.align < 0 ? 0 : in.align > 0 ? -total : -0.5f * total;
        std::vector<int>& first = r.first.emplace_back();
        for (char c : layout) {
            const float w = font.width(c == kDigit ? '0' : c) * per_u;
            if (w <= 0) {
                first.push_back(-1);
                continue;
            }
            first.push_back(int(m.meshes.size()));
            if (c == kDigit)
                for (char d = '0'; d <= '9'; ++d) glyph(d, x + 0.5f * (w - font.width(d) * per_u)); // (centred on the place)
            else
                glyph(c, x);
            x += w;
        }
    }
    m.compute_bounds();
    return r;
}

std::string readout_text(const Instrument& in, double value) {
    if (in.input.empty()) return in.layouts.empty() ? std::string() : in.layouts.front();
    if (in.input == "gear") return value < 0 ? "R" : value == 0 ? "N" : std::to_string(int(value));
    size_t most = 0; // the most digits before the point any layout has
    for (const std::string& l : in.layouts) {
        const size_t a = l.find(kDigit), b = l.find_first_not_of(kDigit, a == std::string::npos ? l.size() : a);
        if (a != std::string::npos) most = std::max(most, (b == std::string::npos ? l.size() : b) - a);
    }
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", in.decimals, std::max(value, 0.0));
    std::string number = buf;
    const size_t whole = std::min(number.find('.'), number.size());
    if (most > 0 && whole > most) number.erase(0, whole - most);
    return in.prefix + number + in.postfix;
}

bool readout_show(const Instrument& in, const std::vector<std::vector<int>>& first, const std::string& text,
                  std::vector<char>& shown) {
    std::fill(shown.begin(), shown.end(), 0);
    for (size_t l = 0; l < in.layouts.size() && l < first.size(); ++l) {
        const std::string& layout = in.layouts[l];
        if (layout.size() != text.size()) continue;
        bool fits = true;
        for (size_t k = 0; k < layout.size() && fits; ++k)
            fits = layout[k] == kDigit ? (text[k] >= '0' && text[k] <= '9') : text[k] == layout[k];
        if (!fits) continue;
        for (size_t k = 0; k < layout.size(); ++k) {
            const int f = k < first[l].size() ? first[l][k] : -1;
            const size_t mesh = size_t(f) + size_t(layout[k] == kDigit ? text[k] - '0' : 0);
            if (f >= 0 && mesh < shown.size()) shown[mesh] = 1;
        }
        return true;
    }
    return false;
}

} // namespace openac::ac
