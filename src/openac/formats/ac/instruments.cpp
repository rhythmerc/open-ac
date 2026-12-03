#include "openac/formats/ac/instruments.h"


#include <algorithm>
#include <cmath>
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
    // [ITEM_n]: a readout of TYPE SPEED (UNITS KMH, MPH), RPM or GEAR.
    for (const std::string& s : ini.sections_starting("ITEM_")) {
        const std::string type = upper(ini.get(s, "TYPE").value_or(""));
        Instrument in;
        in.name = "item_" + s.substr(5);
        if (type == "SPEED") in.input = upper(ini.get(s, "UNITS").value_or("KMH")) == "MPH" ? "speed_mph" : "speed_kmh", in.digits = 3;
        else if (type == "RPM") in.input = "rpm", in.digits = 5;
        else if (type == "GEAR") in.input = "gear", in.digits = 1;
        else {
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
        if (const auto c = ini.vec3(s, "COLOR"))
            for (size_t k = 0; k < 3; ++k) in.color[k] = u8(std::clamp((*c)[k], 0.0f, 255.0f));
        const std::string align = upper(ini.get(s, "ALIGN").value_or("LEFT"));
        in.align = align == "CENTER" ? 0 : align == "RIGHT" ? 1 : -1;
        out.push_back(std::move(in));
    }
    for (const char* kind : {"LED_", "DIGITAL_"})
        if (!ini.sections_starting(kind).empty()) notes.push_back(std::string("digital_instruments.ini [") + kind + "n] sections are not read");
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
        std::string input;
        if (s == "RPM_INDICATOR") input = "rpm";
        else if (s == "SPEED_INDICATOR") input = "speed_kmh";
        else if (s.rfind("TURBO_INDICATOR", 0) == 0) input = "boost_bar";
        else if (s == "FUEL_INDICATOR") input = "fuel_l";
        else if (s == "WATER_TEMP") input = "water_c";
        else if (s.rfind("PLACE_HOLDER", 0) != 0) {
            notes.push_back("analog_instruments.ini [" + s + "] is not read");
            continue;
        }
        Needle n;
        n.name = s, n.input = input;
        n.node = ini.get(s, "OBJECT_NAME").value_or(""), n.max_node = ini.get(s, "OBJECT_NAME_MAX").value_or("");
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

scene::Model readout_model(const Instrument& in, ByteSpan font, const std::array<float, 3>& origin, const std::array<float, 3>& right,
                           const std::array<float, 3>& up) {
    scene::Model m;
    m.name = in.name;
    stbtt_fontinfo f;
    if (font.empty() || !stbtt_InitFont(&f, font.data(), stbtt_GetFontOffsetForIndex(font.data(), 0))) return m;
    // The glyphs drawn 64 pixels to the digits' height, side by side in one picture.
    const char* glyphs = kReadoutGlyphs;
    const int count = kReadoutGlyphCount;
    int x0, y0, x1, y1;
    stbtt_GetCodepointBox(&f, '0', &x0, &y0, &x1, &y1);
    const float px = 64.0f / float(std::max(y1 - y0, 1)); // (font units to pixels: the digit 0's height 64)
    struct Glyph {
        int w = 0, h = 0, xoff = 0, yoff = 0, at = 0;
        std::vector<u8> alpha;
    };
    std::vector<Glyph> g(static_cast<size_t>(count));
    int width = 0, height = 1, cell = 0;
    for (int i = 0; i < count; ++i) {
        Glyph& gl = g[size_t(i)];
        unsigned char* b = stbtt_GetCodepointBitmap(&f, 0, px, glyphs[i], &gl.w, &gl.h, &gl.xoff, &gl.yoff);
        if (b) gl.alpha.assign(b, b + size_t(gl.w) * size_t(gl.h)), stbtt_FreeBitmap(b, nullptr);
        int advance, bearing;
        stbtt_GetCodepointHMetrics(&f, glyphs[i], &advance, &bearing);
        if (glyphs[i] >= '0' && glyphs[i] <= '9') cell = std::max(cell, int(std::ceil(float(advance) * px)));
        gl.at = width + 1;
        width += gl.w + 2;
        height = std::max(height, gl.h + 2);
    }
    scene::Texture t;
    t.name = in.name + "_glyphs";
    t.width = u32(std::max(width, 1)), t.height = u32(height);
    std::vector<u32> rgba(size_t(t.width) * t.height, 0);
    const u32 rgb = u32(in.color[0]) | u32(in.color[1]) << 8 | u32(in.color[2]) << 16;
    for (const Glyph& gl : g)
        for (int y = 0; y < gl.h; ++y)
            for (int x = 0; x < gl.w; ++x) rgba[size_t(y + 1) * t.width + size_t(gl.at + x)] = rgb | u32(gl.alpha[size_t(y) * size_t(gl.w) + size_t(x)]) << 24;
    t.rgba = std::move(rgba);
    t.clamp_u = t.clamp_v = true;
    m.textures.push_back(std::move(t));

    // Metres a pixel: the digits `size` high. Each place a cell as wide as the widest digit (a wider letter centred on it); the text's middle height on
    // the anchor, aligned along `right` as asked; the glyphs 0.3 mm toward the viewer.
    const float mpp = in.size / 64.0f, w = float(cell) * mpp;
    const std::array<float, 3> n = {right[1] * up[2] - right[2] * up[1], right[2] * up[0] - right[0] * up[2], right[0] * up[1] - right[1] * up[0]};
    auto at = [&](float x, float y) {
        scene::Vertex v;
        for (size_t k = 0; k < 3; ++k) v.pos[k] = origin[k] + right[k] * x + up[k] * y + n[k] * 0.0003f, v.normal[k] = n[k];
        return v;
    };
    for (int places = 1; places <= in.digits; ++places) {
        const float start = in.align < 0 ? 0 : in.align > 0 ? -w * float(places) : -0.5f * w * float(places);
        for (int p = 0; p < places; ++p)
            for (int i = 0; i < count; ++i) {
                scene::Mesh mesh;
                mesh.name = in.name + "_" + std::to_string(places) + "_" + std::to_string(p) + "_" + glyphs[i];
                const Glyph& gl = g[size_t(i)];
                // (Centred in its cell; the baseline half the digits' height under the anchor.)
                const float left = start + w * float(p) + 0.5f * (w - float(gl.w) * mpp), top = -0.5f * in.size - float(gl.yoff) * mpp;
                const float r = left + float(gl.w) * mpp, bottom = top - float(gl.h) * mpp;
                const u32 base = u32(mesh.vertices.size());
                scene::Vertex a = at(left, top), b = at(left, bottom), c = at(r, top), d = at(r, bottom);
                const float u0 = float(gl.at) / float(width), u1 = float(gl.at + gl.w) / float(width), v0 = 1.0f / float(height),
                            v1 = float(gl.h + 1) / float(height);
                a.uv[0] = u0, a.uv[1] = v0, b.uv[0] = u0, b.uv[1] = v1, c.uv[0] = u1, c.uv[1] = v0, d.uv[0] = u1, d.uv[1] = v1;
                mesh.vertices.insert(mesh.vertices.end(), {a, b, c, d});
                scene::Primitive pr;
                pr.first_index = u32(mesh.indices.size());
                pr.index_count = 6;
                pr.texture = 0;
                pr.flags = scene::kAlphaBlend;
                // (Self-lit: the exported material is a lamp.)
                pr.material.valid = true;
                for (int k = 0; k < 3; ++k) pr.material.emission[k] = 1;
                // Facing the viewer: counter-clockwise seen from the side right x up points to.
                mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base + 2, base + 1, base + 3});
                mesh.primitives.push_back(pr);
                m.meshes.push_back(std::move(mesh));
            }
    }
    m.compute_bounds();
    return m;
}

} // namespace openac::ac
