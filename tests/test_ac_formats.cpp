// Assetto Corsa files (formats/ac/*): the data pack's key and layout, the text files, the pictures, the model and its
// simplification, from a small car put together here (no file of a real car is needed).

#include "test_framework.h"

#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/ambient_shadows.h"
#include "formats/png_writer.h"
#include "openac/formats/ac/acd.h"
#include "openac/formats/ac/car_lods.h"
#include "openac/formats/ac/driver.h"
#include "openac/formats/ac/kn5.h"
#include "base/file.h"
#include "openac/formats/ac/track.h"
#include <filesystem>
#include <fstream>
#include "openac/formats/ac/car_lights.h"
#include "openac/formats/ac/instruments.h"
#include "openac/formats/ac/kn5_model.h"
#include "openac/sim/car_spec.h"
#include "openac/formats/ac/kn5_simplify.h"
#include "openac/formats/ac/picture.h"
#include "openac/formats/ac/track.h"
#include "openac/formats/ac/weather.h"

#include "scene/model.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <cstddef>
#include <cstring>
#include <map>
#include <string>

namespace gt3r::font_data { // (the engine's UI fonts, embedded: revisited::ui_fonts)
extern const unsigned char kBody[];
extern const std::size_t kBody_size;
} // namespace gt3r::font_data

using namespace openac;

namespace {

// A little-endian writer for the model and pictures made here.
struct Out {
    Bytes b;
    void u8_(u32 v) { b.push_back(u8(v)); }
    void u16_(u32 v) { u8_(v), u8_(v >> 8); }
    void u32_(u32 v) { u16_(v), u16_(v >> 16); }
    void f32(float f) {
        u32 v;
        std::memcpy(&v, &f, 4);
        u32_(v);
    }
    void str(const std::string& s) {
        u32_(u32(s.size()));
        b.insert(b.end(), s.begin(), s.end());
    }
    void raw(const Bytes& d) { b.insert(b.end(), d.begin(), d.end()); }
};

// A 4x4 DXT1 picture of one 5:6:5 color.
Bytes dxt1(u16 color) {
    Out o;
    o.raw({'D', 'D', 'S', ' '});
    o.u32_(124), o.u32_(0x1007), o.u32_(4), o.u32_(4); // size, flags, height, width
    while (o.b.size() < 76) o.u8_(0);
    o.u32_(32), o.u32_(4); // the pixel format's size, FourCC
    o.raw({'D', 'X', 'T', '1'});
    while (o.b.size() < 128) o.u8_(0);
    o.u16_(color), o.u16_(0), o.u32_(0); // every texel the first end
    return o.b;
}

struct Tri {
    float a[3], b[3], c[3];
};

void mesh_node(Out& o, const std::string& name, u32 material, const std::vector<Tri>& tris) {
    o.u32_(2), o.str(name), o.u32_(0), o.u8_(1);
    o.u8_(1), o.u8_(1), o.u8_(0);
    o.u32_(u32(tris.size() * 3));
    for (const Tri& t : tris)
        for (const float* p : {t.a, t.b, t.c}) {
            for (int k = 0; k < 3; ++k) o.f32(p[k]);
            o.f32(0), o.f32(1), o.f32(0); // normal
            o.f32(0.5f), o.f32(0.5f);     // uv
            o.f32(1), o.f32(0), o.f32(0); // tangent
        }
    o.u32_(u32(tris.size() * 3));
    for (u32 i = 0; i < tris.size() * 3; ++i) o.u16_(i);
    o.u32_(material), o.u32_(0), o.f32(0), o.f32(0);
    for (int k = 0; k < 4; ++k) o.f32(0);
    o.u8_(1);
}

void transform_node(Out& o, const std::string& name, u32 children, float x, float y, float z, bool active = true) {
    o.u32_(1), o.str(name), o.u32_(children), o.u8_(active ? 1 : 0);
    const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    for (float f : m) o.f32(f);
}

// A car of a body (two triangles in paint: front at +z, 4.4 m long, 1.8 m wide, 1.4 m high, a mirror sticking out to
// 1.1 m beside it high up), a window, four wheels at (+-0.8, 0.3155, 1.3 / -1.3): their tires' radius over the ground, and
// a cabin (COCKPIT_LR, switched off as a nearest level's is) of a seat, a steering wheel (STEER_LR, at (0.4, 1.0, 0.6),
// turned about its z axis: forward), two lamps of a bar (TAG_RPM_0, TAG_RPM_1) and a display (DISPLAY_DATA, at
// (0.4, 1.1, 0.8)) with nothing on it.
Bytes small_kn5() {
    Out o;
    o.raw({'s', 'c', '6', '9', '6', '9'});
    o.u32_(6), o.u32_(0);
    o.u32_(2); // pictures
    o.u32_(1), o.str("paint.dds"), o.u32_(u32(dxt1(0xFFFF).size())), o.raw(dxt1(0xFFFF));
    o.u32_(1), o.str("glass.dds"), o.u32_(u32(dxt1(0x001F).size())), o.raw(dxt1(0x001F));
    o.u32_(3); // materials
    auto material = [&](const std::string& name, const std::string& shader, u8 blend, const std::map<std::string, std::string>& tex) {
        o.str(name), o.str(shader), o.u8_(blend), o.u8_(0), o.u32_(0);
        o.u32_(1), o.str("ksDiffuse");
        for (int k = 0; k < 10; ++k) o.f32(k == 0 ? 0.4f : 0);
        o.u32_(u32(tex.size()));
        for (const auto& [slot, t] : tex) o.str(slot), o.u32_(0), o.str(t);
    };
    material("carpaint", "ksPerPixelMultiMap", 0, {{"txDiffuse", "paint.dds"}, {"txDetail", "detail.dds"}});
    material("window", "ksPerPixelReflection", 1, {{"txDiffuse", "glass.dds"}});
    material("tyre", "ksPerPixel", 0, {});
    transform_node(o, "car", 8, 0, 0, 0);
    mesh_node(o, "body", 0, {{{0.9f, 0.2f, 2.2f}, {-0.9f, 0.2f, 2.2f}, {0.9f, 1.4f, -2.2f}}, {{-0.9f, 0.2f, 2.2f}, {-0.9f, 1.4f, -2.2f}, {0.9f, 1.4f, -2.2f}}});
    mesh_node(o, "mirror", 0, {{{1.1f, 1.0f, 0.5f}, {0.9f, 1.0f, 0.5f}, {0.9f, 1.1f, 0.5f}}});
    mesh_node(o, "glass", 1, {{{0.5f, 1.0f, 0.5f}, {-0.5f, 1.0f, 0.5f}, {0, 1.3f, 0}}});
    for (const char* w : {"WHEEL_LF", "WHEEL_RF", "WHEEL_LR", "WHEEL_RR"}) {
        const float x = w[6] == 'L' ? 0.8f : -0.8f, z = w[7] == 'F' ? 1.3f : -1.3f;
        transform_node(o, w, 1, x, 0.3155f, z);
        mesh_node(o, std::string(w) + "_tyre", 2, {{{0, 0.3f, 0}, {0, -0.3f, 0}, {0, 0, 0.3f}}});
    }
    transform_node(o, "COCKPIT_LR", 5, 0, 0, 0, false);
    mesh_node(o, "seat", 2, {{{0.6f, 0.5f, 0}, {0.2f, 0.5f, 0}, {0.4f, 1.0f, -0.2f}}});
    transform_node(o, "STEER_LR", 1, 0.4f, 1.0f, 0.6f);
    mesh_node(o, "rim", 2, {{{0.2f, 0, 0}, {-0.2f, 0, 0}, {0, 0.2f, 0}}});
    mesh_node(o, "TAG_RPM_0", 2, {{{0.3f, 1.1f, 0.8f}, {0.35f, 1.1f, 0.8f}, {0.3f, 1.12f, 0.8f}}});
    mesh_node(o, "TAG_RPM_1", 2, {{{0.4f, 1.1f, 0.8f}, {0.45f, 1.1f, 0.8f}, {0.4f, 1.12f, 0.8f}}});
    transform_node(o, "DISPLAY_DATA", 0, 0.4f, 1.1f, 0.8f);
    return o.b;
}

std::map<std::string, std::string> small_data() {
    return {
        {"car.ini", "[HEADER]\nVERSION=1\n[INFO]\nSCREEN_NAME=Test Hatch\n[BASIC]\nTOTALMASS=1275 ; with the driver\n"
                    "[GRAPHICS]\nDRIVEREYES=0.4, 1.3, -0.1\n[CONTROLS]\nSTEER_RATIO=14.5\n"},
        {"suspensions.ini", "[BASIC]\nWHEELBASE=2.6\nCG_LOCATION=0.6\n[FRONT]\nTRACK=1.6\n[REAR]\nTRACK=1.58\n"},
        {"engine.ini", "[HEADER]\nPOWER_CURVE=power.lut\n[ENGINE_DATA]\nLIMITER=7000\nMINIMUM=900\n"
                       "[TURBO_0]\nMAX_BOOST=1.0\nWASTEGATE=0.8\nREFERENCE_RPM=4000\n"},
        {"power.lut", "1000|100\n4000|150\n7000|120\n"},
        {"drivetrain.ini", "[TRACTION]\nTYPE=FWD \t\n[GEARS]\nCOUNT=3\nGEAR_R=-3.5\nGEAR_1=3.2\nGEAR_2=2.0\nGEAR_3=1.3\nFINAL=4.1\n"},
        {"tyres.ini", "[COMPOUND_DEFAULT]\nINDEX=0\n[FRONT]\nNAME=Road\nWIDTH=0.205\nRADIUS=0.3155\nRIM_RADIUS=0.2032\nDY_REF=1.2\n"
                      "[REAR]\nNAME=Road\nWIDTH=0.205\nRADIUS=0.3155\nRIM_RADIUS=0.2032\n"},
        {"aero.ini", "[WING_0]\nNAME=BODY\nCHORD=1\nSPAN=2\nANGLE=0\nLUT_AOA_CD=body_cd.lut\nCD_GAIN=1\n"},
        {"body_cd.lut", "-10|0.5\n0|0.33\n10|0.5\n"},
        {"digital_instruments.ini", "[RPM_SERIE_0]\nPREFIX=TAG_RPM_\nSTART_INDEX=0\nEND_INDEX=1\nRPM_START=1000\nRPM_END=7000\n"
                                    "[ITEM_0]\nPARENT=DISPLAY_DATA\nPOSITION=0,0,0\nTYPE=SPEED\nSIZE=0.014\nALIGN=CENTER\nUNITS=KMH\n"
                                    "[ITEM_1]\nPARENT=DISPLAY_DATA\nTYPE=TIME\n"},
    };
}

Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

bool has_line(const std::string& file, const std::string& line) { return ("\n" + file).find("\n" + line + "\n") != std::string::npos; }

} // namespace

TEST(ac_pack_key) {
    // (Checked on a real car's pack, folder arf_crv: every one of its 83 files reads as text with this key.)
    CHECK(ac::acd_key("arf_crv") == "227-13-132-1-246-59-74-119");
    CHECK(ac::acd_key("ARF_CRV") == ac::acd_key("arf_crv"));
    // Every key is eight numbers of 0..255.
    for (const char* f : {"a", "ks_mazda_mx5_cup", "some_very_long_folder_name_of_a_car_2024"}) {
        const std::string k = ac::acd_key(f);
        CHECK(std::count(k.begin(), k.end(), '-') == 7);
    }
}

TEST(ac_pack_layout) {
    const std::map<std::string, std::string> files = {{"car.ini", "[BASIC]\nTOTALMASS=1000\n"}, {"power.lut", "0|100\n"}};
    const std::string key = ac::acd_key("test_car");
    const Bytes pack = ac::write_acd(files, key);
    CHECK(ac::read_acd(pack, key) == files);
    // Each byte is a 32-bit word: the name's size, the name, the count, then 4 bytes a byte.
    CHECK(pack.size() == (4 + 7 + 4 + files.at("car.ini").size() * 4) + (4 + 9 + 4 + files.at("power.lut").size() * 4));
    // The later layout's header (-1111 and a word) before the same files.
    Bytes later = {0xA9, 0xFB, 0xFF, 0xFF, 0, 0, 0, 0};
    later.insert(later.end(), pack.begin(), pack.end());
    CHECK(ac::read_acd(later, key) == files);
    bool cut = false;
    try {
        ac::read_acd(ByteSpan(pack).first(pack.size() - 3), key);
    } catch (const FormatError&) {
        cut = true;
    }
    CHECK(cut);
}

TEST(ac_ui_json_name) {
    CHECK(ac::ui_json_name("{\n  \"name\": \"Abarth 500 EsseEsse\",\n  \"brand\": \"Abarth\"\n}") == "Abarth 500 EsseEsse");
    CHECK(ac::ui_json_name("{\"name\" :\"N\\u00fcrburgring \\\"GP\\\"\"}") == "N\xc3\xbcrburgring \"GP\"");
    CHECK(ac::ui_json_name("{\"description\": \"no name\"}").empty());
    CHECK(ac::ui_json_name("{\"name\": \"cut").empty());
}

TEST(ac_text_files) {
    const ac::AcIni ini = ac::AcIni::parse("\xEF\xBB\xBF[header]\nVERSION=2\n[Traction]\nTYPE=AWD \t\t; four wheels\n"
                                           "[GEARS]\n  GEAR_1 = 3.1 // first\nPOS=1.5, -0.2 ,3\n[WING_0]\n[WING_1]\n");
    CHECK(ini.get("TRACTION", "type") == std::optional<std::string>("AWD"));
    CHECK(ini.number("gears", "GEAR_1", 0) == 3.1f);
    const auto p = ini.vec3("GEARS", "POS");
    CHECK(p && (*p)[0] == 1.5f && (*p)[1] == -0.2f && (*p)[2] == 3);
    CHECK(ini.sections_starting("WING_").size() == 2);
    const auto lut = ac::parse_lut("0|10\n; a note\n1000 | 20\nbad\n2000|40\n");
    CHECK(lut.size() == 3);
    CHECK(ac::lut_at(lut, 1500) == 30 && ac::lut_at(lut, -5) == 10 && ac::lut_at(lut, 9000) == 40);
    CHECK(ac::leading_number("187 hp") == std::optional<float>(187));
}

TEST(ac_pictures) {
    // DXT1 of pure red, 4x4.
    const ac::Picture p = ac::decode_picture(dxt1(0xF800));
    CHECK(p.width == 4 && p.height == 4 && p.rgba[0] == 0xFF0000FFu);
    const auto c = ac::mean_color(p);
    CHECK(c[0] == 1 && c[1] == 0 && c[2] == 0);
    // Halved to the most asked.
    ac::Picture big;
    big.width = 8, big.height = 4;
    big.rgba.assign(32, 0xFF808080u);
    const ac::Picture small = ac::shrink_to(big, 4);
    CHECK(small.width == 4 && small.height == 2 && small.rgba[0] == 0xFF808080u);
    bool refused = false;
    try {
        Bytes d = dxt1(0);
        std::memcpy(d.data() + 84, "BC9X", 4);
        ac::decode_picture(d);
    } catch (const FormatError&) {
        refused = true;
    }
    CHECK(refused);
    // BC7 (a DX10 header, DXGI 98), one mode 6 block of one color: endpoints of 7 bits and a p-bit, 255 0 0 255 as
    // 127 0 0 127 with p-bits 1 (so 255 1 1 255), indices 0.
    {
        Bytes d = dxt1(0);
        d.resize(128);
        std::memcpy(d.data() + 84, "DX10", 4);
        Out x;
        x.u32_(98), x.u32_(3), x.u32_(0), x.u32_(1), x.u32_(0);
        u8 block[16] = {};
        auto put = [&](int at, int bits, unsigned v) {
            for (int i = 0; i < bits; ++i)
                if (v >> i & 1) block[(at + i) / 8] |= u8(1 << ((at + i) % 8));
        };
        put(0, 7, 0x40);                                     // mode 6
        put(7, 7, 127), put(14, 7, 127);                     // red
        put(49, 7, 127), put(56, 7, 127);                    // alpha
        put(63, 1, 1), put(64, 1, 1);                        // p-bits
        d.insert(d.end(), x.b.begin(), x.b.end());
        d.insert(d.end(), block, block + 16);
        const ac::Picture bc7 = ac::decode_picture(d);
        CHECK(bc7.width == 4 && bc7.height == 4 && bc7.rgba[0] == 0xFF0101FFu && bc7.rgba[15] == 0xFF0101FFu);
    }
    // 16-bit luminance and alpha (a car's inner windscreen): gray, its alpha kept.
    Out o;
    o.raw({'D', 'D', 'S', ' '});
    o.u32_(124), o.u32_(0x100F), o.u32_(1), o.u32_(2); // size, flags, height 1, width 2
    while (o.b.size() < 76) o.u8_(0);
    o.u32_(32), o.u32_(0x20001), o.u32_(0), o.u32_(16); // the pixel format: luminance and alpha, 16 bits
    o.u32_(0xFF), o.u32_(0), o.u32_(0), o.u32_(0xFF00);
    while (o.b.size() < 128) o.u8_(0);
    o.u8_(0xD3), o.u8_(0x11), o.u8_(0x00), o.u8_(0xFF);
    const ac::Picture la = ac::decode_picture(o.b);
    CHECK(la.width == 2 && la.height == 1 && la.rgba[0] == 0x11D3D3D3u && la.rgba[1] == 0xFF000000u);
}

TEST(ac_material_pairs) {
    // A number, then its 2, 3 and 4 lanes: a pair (a detail's tiling along u and v) is in the 2, a colour in the 3 or 4.
    Out o;
    o.raw({'s', 'c', '6', '9', '6', '9'});
    o.u32_(6), o.u32_(0), o.u32_(0);
    o.u32_(1), o.str("wall"), o.str("ksMultilayer_objsp"), o.u8_(0), o.u8_(0), o.u32_(0);
    o.u32_(3);
    const auto lanes = [&](const char* name, std::array<float, 10> v) {
        o.str(name);
        for (float f : v) o.f32(f);
    };
    lanes("multR", {0, 15, 80, 0, 0, 0, 0, 0, 0, 0});
    lanes("three", {0, 9, 9, 1, 2, 3, 0, 0, 0, 0});
    lanes("four", {0, 9, 9, 1, 2, 3, 4, 5, 6, 7});
    o.u32_(0);
    transform_node(o, "track", 0, 0, 0, 0);
    const ac::Kn5 m = ac::Kn5::parse(o.b);
    const auto& v = m.materials[0].values;
    CHECK(v.at("multR")[0] == 0 && v.at("multR")[1] == 15 && v.at("multR")[2] == 80 && v.at("multR")[3] == 0);
    CHECK(v.at("three")[1] == 1 && v.at("three")[3] == 3 && v.at("four")[1] == 4 && v.at("four")[3] == 6);
}

TEST(ac_track_places_alone) {
    // A track: its places under moved nodes, after pictures, materials and meshes to pass over.
    Out o;
    o.raw({'s', 'c', '6', '9', '6', '9'});
    o.u32_(6), o.u32_(0);
    o.u32_(1), o.u32_(1), o.str("road.dds"), o.u32_(u32(dxt1(0xFFFF).size())), o.raw(dxt1(0xFFFF));
    o.u32_(1), o.str("road"), o.str("ksPerPixel"), o.u8_(0), o.u8_(0), o.u32_(0);
    o.u32_(1), o.str("ksDiffuse");
    for (int k = 0; k < 10; ++k) o.f32(0.4f);
    o.u32_(1), o.str("txDiffuse"), o.u32_(0), o.str("road.dds");
    transform_node(o, "track", 3, 1, 0, 0);
    mesh_node(o, "1ROAD", 0, {{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}});
    transform_node(o, "AC_START_0", 0, 10, 0, 5);
    transform_node(o, "places", 1, 0, 2, 0);
    transform_node(o, "AC_PIT_0", 0, -3, 0, 7);
    const std::string file = (gt3r::test::temp_dir("track-places") / "t.kn5").string();
    gt3r::write_host_file(file, o.b);
    const auto all = ac::track_places(ac::Kn5::parse(o.b)), alone = ac::read_track_places(file);
    CHECK(all.size() == 2 && alone.size() == 2);
    for (size_t i = 0; i < all.size() && i < alone.size(); ++i) CHECK(all[i].name == alone[i].name && all[i].matrix == alone[i].matrix);
    CHECK(alone.size() == 2 && alone[1].position()[0] == -2 && alone[1].position()[1] == 2 && alone[1].position()[2] == 7);
    CHECK(ac::read_track_places(file + ".none").empty());
    o.b.resize(o.b.size() - 40);
    gt3r::write_host_file(file, o.b);
    CHECK(ac::read_track_places(file).empty());
}

TEST(ac_model) {
    const ac::Kn5 m = ac::Kn5::parse(small_kn5());
    CHECK(m.version == 6 && m.textures.size() == 2 && m.materials.size() == 3);
    CHECK(m.materials[0].shader == "ksPerPixelMultiMap" && m.materials[0].textures.at("txDetail") == "detail.dds");
    CHECK(m.materials[0].value("ksDiffuse", 0) == 0.4f && m.materials[1].blend == 1);
    CHECK(m.nodes.size() == 1 + 3 + 4 * 2 + 4 + 3);
    const int lf = m.find("WHEEL_LF");
    CHECK(lf >= 0 && m.nodes[size_t(lf) + 1].parent == lf);
    const auto w = m.world(lf + 1);
    CHECK(w[12] == 0.8f && w[13] == 0.3155f && w[14] == 1.3f);
    // Cut short: refused.
    Bytes cut = small_kn5();
    cut.resize(cut.size() - 10);
    bool refused = false;
    try {
        ac::Kn5::parse(cut);
    } catch (const FormatError&) {
        refused = true;
    }
    CHECK(refused);
}

TEST(ac_car_levels_from_outside) {
    const auto lods = ac::read_car_lods("[COCKPIT_HR]\nDISTANCE_SWITCH=7\n[LOD_1]\nFILE=b.kn5\nIN=15\nOUT=45\n[LOD_0]\nFILE=a.kn5\nIN=0\nOUT=15 ; m\n[LOD_2]\nFILE=\nIN=45\nOUT=90\n");
    CHECK(lods.size() == 2 && lods[0].file == "a.kn5" && lods[0].out == 15 && lods[1].file == "b.kn5" && lods[1].in == 15);

    const ac::Kn5 main = ac::Kn5::parse(small_kn5());
    ac::Kn5 level = main; // a lower level: the same shape, no pictures of its own
    level.textures.clear();
    std::vector<std::string> notes;
    ac::OutsideModel m = ac::outside_model(level, main, nullptr, notes);
    // The meshes of each of the three materials joined; the cabin left out: it is switched off, with no finer one to stand
    // in for.
    CHECK(m.model.meshes.size() == 3 && m.surfaces.size() == 3);
    CHECK(m.model.meshes[0].indices.size() == 9 && m.model.meshes[0].vertices.size() == 9 && m.model.meshes[0].primitives[0].index_count == 9);
    CHECK(m.model.meshes[2].indices.size() == 4 * 3 && m.model.meshes[2].indices.back() < m.model.meshes[2].vertices.size());
    CHECK(m.model.textures.size() == 2 && m.model.textures[0].rgba.empty());
    // The main model's pictures, and a skin's in place of one.
    ac::CarPictures pictures(main, 1024);
    const std::map<std::string, Bytes> none, skin{{"paint.dds", dxt1(0xF800)}};
    const auto color = [&](const std::map<std::string, Bytes>& in, size_t t) {
        pictures.wear(in);
        gt3r::scene::Model worn = m.model;
        pictures.dress(worn, notes);
        return worn.textures[t].rgba.empty() ? 0u : worn.textures[t].rgba.vec()[0] & 0xFFFFFFu;
    };
    CHECK(color(none, 0) == 0xFFFFFFu && color(skin, 0) == 0x0000FFu && color(none, 0) == 0xFFFFFFu);
    CHECK(color(skin, 1) == color(none, 1));

    // Its wheels apart, each with meshes of its own about its own middle, nothing lost or doubled.
    const auto triangles = [](const gt3r::scene::Model& model) {
        size_t n = 0;
        for (const gt3r::scene::Mesh& mesh : model.meshes) n += mesh.indices.size() / 3;
        return n;
    };
    const ac::OutsideModel t = ac::outside_model(level, main, nullptr, notes, true);
    CHECK(m.wheels.meshes.empty() && !t.wheels.meshes.empty() && t.wheel_surfaces.size() == t.wheels.meshes.size());
    CHECK(triangles(t.model) + triangles(t.wheels) == triangles(m.model));
    for (size_t mesh = 0; mesh < t.wheels.meshes.size(); ++mesh) {
        int of = 0;
        for (size_t c = 0; c < 4; ++c) of += t.wheel_meshes[c].size() == t.wheels.meshes.size() && t.wheel_meshes[c][mesh];
        CHECK(of == 1);
    }
    CHECK(t.wheel_middles[0][0] > 0 && t.wheel_middles[1][0] < 0 && t.wheel_middles[0][2] > 0 && t.wheel_middles[2][2] < 0);

    // A lamp's meshes kept apart from those of its material that it does not light, and listed; a lamp over a node lights
    // what is under it.
    const std::vector<std::string> lamps{"mirror", "WHEEL_LF"};
    const ac::OutsideModel lit = ac::outside_model(level, main, nullptr, notes, false, &lamps);
    CHECK(lit.model.meshes.size() == 5 && lit.lamps_of.size() == 5);
    size_t mirror = 0, tyre = 0;
    for (size_t k = 0; k < lit.model.meshes.size(); ++k) {
        const std::string& name = lit.model.meshes[k].name;
        if (name == "mirror") mirror += lit.lamps_of[k] == std::vector<int>{0} && lit.model.meshes[k].indices.size() == 3;
        else if (name == "WHEEL_LF_tyre") tyre += lit.lamps_of[k] == std::vector<int>{1} && lit.model.meshes[k].indices.size() == 3;
        else CHECK(lit.lamps_of[k].empty());
    }
    CHECK(mirror == 1 && tyre == 1);
    CHECK(m.lamps_of.empty());

    // With both cabins the plain one shows instead.
    level.nodes[size_t(level.find("glass"))].name = "COCKPIT_HR";
    m = ac::outside_model(level, main, nullptr, notes);
    CHECK(m.model.meshes.size() == 2 && m.model.meshes[1].indices.size() > 4 * 3);
}

TEST(ac_cabin_simplified_for_the_eye) {
    // Seen from the origin: a flat 40 x 40 grid a metre ahead facing it (3200 triangles), a square facing away, and a
    // square facing away in a part that turns.
    ac::Kn5 m;
    m.nodes.push_back({});
    auto vertex = [](float x, float y, float z) {
        ac::Kn5::Vertex v{};
        v.pos[0] = x, v.pos[1] = y, v.pos[2] = z, v.normal[2] = -1;
        return v;
    };
    ac::Kn5::Node grid;
    grid.kind = ac::Kn5::Node::Mesh, grid.parent = 0;
    for (int j = 0; j <= 40; ++j)
        for (int i = 0; i <= 40; ++i) grid.vertices.push_back(vertex(-0.5f + i / 40.0f, -0.5f + j / 40.0f, 1));
    for (int j = 0; j < 40; ++j)
        for (int i = 0; i < 40; ++i) {
            const u16 a = u16(j * 41 + i), b = u16(a + 1), c = u16(a + 41), d = u16(a + 42);
            // (Counter-clockwise from the origin, looking along +z with x to the right of y: a, c, b.)
            grid.indices.insert(grid.indices.end(), {a, c, b, b, c, d});
        }
    ac::Kn5::Node away;
    away.kind = ac::Kn5::Node::Mesh, away.parent = 0;
    away.vertices = {vertex(-1, -1, 2), vertex(1, -1, 2), vertex(-1, 1, 2), vertex(1, 1, 2)};
    away.indices = {0, 1, 2, 1, 3, 2};
    ac::Kn5::Node turning = away;
    m.nodes.push_back(grid), m.nodes.push_back(away), m.nodes.push_back(turning);
    ac::EyeSimplify es;
    es.all_faces = {false, false, false, true};
    const ac::EyeSimplified done = ac::simplify_for_eye(m, std::vector<bool>(4, true), es);
    CHECK(done.before == 3200 + 2 + 2 && done.unseen == 2 && done.fits && done.angle == es.least_angle);
    CHECK(m.nodes[2].indices.empty() && m.nodes[3].indices.size() == 6);
    // The flat grid: its inside goes, its edge (which meets other meshes) stays.
    CHECK(m.nodes[1].indices.size() / 3 < 400 && m.nodes[1].indices.size() / 3 >= 2 * 40);
    CHECK(done.after == m.nodes[1].indices.size() / 3 + 2);
    // A budget it cannot meet within the most change allowed.
    ac::Kn5 m2;
    m2.nodes = {ac::Kn5::Node{}, grid};
    m2.nodes[1].parent = 0;
    es.all_faces.clear();
    es.budget = 10;
    CHECK(!ac::simplify_for_eye(m2, {true, true}, es).fits);
}

TEST(ac_car_simplified_for_a_distance) {
    auto vertex = [](float x, float y, float z) {
        ac::Kn5::Vertex v{};
        v.pos[0] = x, v.pos[1] = y, v.pos[2] = z, v.normal[2] = -1;
        return v;
    };
    const auto mesh = [] {
        ac::Kn5::Node n;
        n.kind = ac::Kn5::Node::Mesh, n.parent = 0;
        return n;
    };
    // A flat 40 x 40 grid a metre across (its normals turned across it by `wave`: a sine of that much once along x), as
    // a model's only mesh.
    const auto grid_of = [&](float wave) {
        ac::Kn5 m;
        m.nodes = {ac::Kn5::Node{}, mesh()};
        ac::Kn5::Node& g = m.nodes[1];
        for (int j = 0; j <= 40; ++j)
            for (int i = 0; i <= 40; ++i) {
                ac::Kn5::Vertex v = vertex(-0.5f + i / 40.0f, -0.5f + j / 40.0f, 1);
                const float a = wave * std::sin(6.2831853f * v.pos[0]), l = std::sqrt(a * a + 1);
                v.normal[0] = a / l, v.normal[2] = -1 / l;
                g.vertices.push_back(v);
            }
        for (int j = 0; j < 40; ++j)
            for (int i = 0; i < 40; ++i) {
                const u16 a = u16(j * 41 + i), b = u16(a + 1), c = u16(a + 41), d = u16(a + 42);
                g.indices.insert(g.indices.end(), {a, c, b, b, c, d});
            }
        return m;
    };
    // The grid, and a speck 2 mm across apart from it, seen from 10 m at a milliradian (1 cm).
    ac::Kn5 m = grid_of(0);
    ac::Kn5::Node speck = mesh();
    speck.vertices = {vertex(2, 0, 1), vertex(2.002f, 0, 1), vertex(2, 0.002f, 1)};
    speck.indices = {0, 1, 2};
    m.nodes.push_back(speck);
    const ac::DistanceSimplified done = ac::simplify_for_distance(m, 10, 0.001f);
    CHECK(done.before == 3200 + 1);
    // Its inside goes; its open edges stay where they are (its corners kept).
    CHECK(m.nodes[1].indices.size() / 3 <= 320 && m.nodes[1].indices.size() / 3 >= 2);
    int corners = 0;
    for (const ac::Kn5::Vertex& v : m.nodes[1].vertices) corners += std::fabs(v.pos[0]) == 0.5f && std::fabs(v.pos[1]) == 0.5f;
    CHECK(corners == 4);
    CHECK(m.nodes[2].indices.empty() && m.nodes[2].vertices.empty());
    CHECK(done.after == m.nodes[1].indices.size() / 3);
    // Seen from 10 cm the same change is a tenth of a millimetre: the speck stays.
    ac::Kn5 near;
    near.nodes = {ac::Kn5::Node{}, speck};
    near.nodes[1].parent = 0;
    CHECK(ac::simplify_for_distance(near, 0.1f, 0.001f).after == 1);

    // The grid's normals turned across it by up to 27 degrees, from the same 10 m: the triangles kept give every one of
    // its vertices' places nearly its own normal (within 6 degrees; weighed as the place alone, 15).
    ac::Kn5 wavy = grid_of(0.5f);
    const ac::Kn5::Node before = wavy.nodes[1];
    ac::simplify_for_distance(wavy, 10, 0.001f);
    const ac::Kn5::Node& w = wavy.nodes[1];
    CHECK(w.indices.size() / 3 < 3200 / 8);
    float worst = 0;
    for (const ac::Kn5::Vertex& o : before.vertices)
        for (size_t t = 0; t + 2 < w.indices.size(); t += 3) {
            const ac::Kn5::Vertex &a = w.vertices[w.indices[t]], &b = w.vertices[w.indices[t + 1]], &c = w.vertices[w.indices[t + 2]];
            const float d = (b.pos[1] - c.pos[1]) * (a.pos[0] - c.pos[0]) + (c.pos[0] - b.pos[0]) * (a.pos[1] - c.pos[1]);
            if (std::fabs(d) < 1e-12f) continue;
            const float u = ((b.pos[1] - c.pos[1]) * (o.pos[0] - c.pos[0]) + (c.pos[0] - b.pos[0]) * (o.pos[1] - c.pos[1])) / d;
            const float v = ((c.pos[1] - a.pos[1]) * (o.pos[0] - c.pos[0]) + (a.pos[0] - c.pos[0]) * (o.pos[1] - c.pos[1])) / d;
            if (u < -1e-4f || v < -1e-4f || 1 - u - v < -1e-4f) continue; // (not the triangle over it)
            float n[3], l = 0, cos = 0;
            for (int k = 0; k < 3; ++k) n[k] = u * a.normal[k] + v * b.normal[k] + (1 - u - v) * c.normal[k], l += n[k] * n[k];
            for (int k = 0; k < 3; ++k) cos += n[k] / std::sqrt(l) * o.normal[k];
            worst = std::max(worst, std::acos(std::min(cos, 1.0f)) * 57.29578f);
            break;
        }
    CHECK(worst < 6);

    // A round open edge: a disc half a metre across, 64 points about it, from 10 m at a milliradian. The 1 cm allowed
    // would let every fourth of them stand for the rest (a chord 1 cm in from the curve): they all stay.
    ac::Kn5 disc;
    disc.nodes = {ac::Kn5::Node{}, mesh()};
    ac::Kn5::Node& r = disc.nodes[1];
    r.vertices.push_back(vertex(0, 0, 1));
    for (int ring = 1; ring <= 4; ++ring)
        for (int k = 0; k < 64; ++k) {
            const float a = float(k) * 6.2831853f / 64, radius = 0.5f * float(ring) / 4;
            r.vertices.push_back(vertex(radius * std::cos(a), radius * std::sin(a), 1));
        }
    for (int k = 0; k < 64; ++k) {
        const u16 a = u16(1 + k), b = u16(1 + (k + 1) % 64);
        r.indices.insert(r.indices.end(), {0, b, a});
        for (int ring = 1; ring < 4; ++ring) {
            const u16 o = u16((ring - 1) * 64), q = u16(ring * 64);
            r.indices.insert(r.indices.end(), {u16(a + o), u16(b + o), u16(b + q), u16(a + o), u16(b + q), u16(a + q)});
        }
    }
    ac::simplify_for_distance(disc, 10, 0.001f);
    int outline = 0;
    for (const ac::Kn5::Vertex& v : r.vertices) outline += std::fabs(std::hypot(v.pos[0], v.pos[1]) - 0.5f) < 1e-4f;
    CHECK(outline == 64 && r.indices.size() / 3 < 64 * 7 / 2);
}

TEST(ac_skinned_mesh_drawn_as_its_bones_stand) {
    // A lever of two bones: each vertex through its bones' matrices (the bind's inverse) and the bones' places, by
    // its weights.
    const auto moved = [](float x, float y, float z) {
        std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        m[12] = x, m[13] = y, m[14] = z;
        return m;
    };
    ac::Kn5 m;
    m.materials.resize(1);
    ac::Kn5::Node root, a, b, lever;
    root.name = "car";
    a.name = "BONE_A", a.parent = 0, a.matrix = moved(0, 0.5f, 0.2f);
    b.name = "BONE_B", b.parent = 0, b.matrix = moved(0, 0.5f, 0.4f);
    lever.kind = ac::Kn5::Node::SkinnedMesh, lever.name = "lever", lever.parent = 0;
    lever.bones = {"BONE_A", "BONE_B"};
    lever.bone_matrices = {moved(0, -0.5f, 0), moved(0, -0.5f, 0)};
    lever.vertices.resize(3);
    const float at[3][3] = {{0, 0.6f, 0}, {0.1f, 0.5f, 0}, {0, 0.5f, 0.1f}};
    for (int k = 0; k < 3; ++k)
        for (int c = 0; c < 3; ++c) lever.vertices[size_t(k)].pos[c] = at[k][c], lever.vertices[size_t(k)].normal[c] = c == 1;
    lever.skin = {{1, 0, 0, 0, 0, -1, -1, -1}, {0.5f, 0.5f, 0, 0, 0, 1, -1, -1}, {1, 0, 0, 0, 1, -1, -1, -1}};
    lever.indices = {0, 1, 2};
    m.nodes = {root, a, b, lever};
    std::vector<std::string> notes;
    const gt3r::scene::Model s = ac::kn5_model(m, {}, notes);
    CHECK(s.meshes.size() == 1 && notes.empty());
    if (s.meshes.size() != 1) return;
    const auto& v = s.meshes[0].vertices;
    const auto near = [](const float* p, float x, float y, float z) {
        return std::fabs(p[0] - x) < 1e-5f && std::fabs(p[1] - y) < 1e-5f && std::fabs(p[2] - z) < 1e-5f;
    };
    CHECK(near(v[0].pos, 0, 0.6f, 0.2f));
    CHECK(near(v[1].pos, 0.1f, 0.5f, 0.3f));
    CHECK(near(v[2].pos, 0, 0.5f, 0.5f));
    CHECK(near(v[0].normal, 0, 1, 0));
}

TEST(ac_model_for_the_renderer) {
    std::vector<std::string> notes;
    const gt3r::scene::Model s = ac::kn5_model(ac::Kn5::parse(small_kn5()), {}, notes);
    // The active meshes: the body, the mirror, the glass and the four tires (the cabin's switch is off).
    CHECK(s.meshes.size() == 7);
    CHECK(s.textures.size() == 2 && s.textures[0].width == 4 && s.textures[0].height == 4);
    const auto mesh = [&](const char* name) -> const gt3r::scene::Mesh* {
        for (const auto& m : s.meshes)
            if (m.name == name) return &m;
        return nullptr;
    };
    const gt3r::scene::Mesh* tire = mesh("WHEEL_LF_tyre");
    const gt3r::scene::Mesh* glass = mesh("glass");
    CHECK(tire && glass && !mesh("seat"));
    // In the model's frame: the tire's first point moved by its wheel's place.
    CHECK(tire->vertices[0].pos[0] == 0.8f && std::fabs(tire->vertices[0].pos[1] - 0.6155f) < 1e-6f &&
          tire->vertices[0].pos[2] == 1.3f);
    CHECK(glass->primitives.size() == 1 && (glass->primitives[0].flags & gt3r::scene::kAlphaBlend));
    CHECK(tire->primitives[0].texture == -1);
    // A picture the model names but does not hold ("detail.dds" is a detail map, never read): no note.
    CHECK(notes.empty());
    // The cabin's nodes when asked for.
    std::vector<bool> take = ac::active_nodes(ac::Kn5::parse(small_kn5()));
    const ac::Kn5 m = ac::Kn5::parse(small_kn5());
    for (size_t i = 0; i < take.size(); ++i) take[i] = m.nodes[i].name == "seat";
    ac::Kn5ModelOptions opt;
    opt.take = &take;
    CHECK(ac::kn5_model(m, opt, notes).meshes.size() == 1);
}

TEST(ac_model_surfaces) {
    // A ground of a multilayer material (a mask and four details, fresnel numbers), a box with a tiled detail, maps and a
    // reflection, and an alpha-tested post that casts no shadow.
    ac::Kn5 m;
    for (const char* name : {"base.dds", "mask.dds", "r.dds", "g.dds", "b.dds", "a.dds", "box.dds", "detail.dds", "maps.dds"})
        m.textures.push_back({name, dxt1(0xFFFF)});
    auto value = [](float v) { return std::array<float, 4>{v, 0, 0, 0}; };
    ac::Kn5::Material ground;
    ground.shader = "ksMultilayer_fresnel_nm";
    ground.values = {{"multR", value(0.5f)}, {"multG", value(0.2f)}, {"multB", value(1)}, {"multA", value(0)}, {"magicMult", value(1.2f)},
                     {"fresnelEXP", value(6)}, {"fresnelMaxLevel", value(4)}};
    ground.textures = {{"txDiffuse", "base.dds"}, {"txMask", "mask.dds"}, {"txDetailR", "r.dds"},
                       {"txDetailG", "g.dds"},    {"txDetailB", "b.dds"},  {"txDetailA", "a.dds"}};
    ac::Kn5::Material box;
    box.shader = "ksPerPixelMultiMap";
    box.values = {{"useDetail", value(1)}, {"detailUVMultiplier", value(6)}, {"fresnelC", value(0.1f)}, {"fresnelMaxLevel", value(0.5f)}};
    box.textures = {{"txDiffuse", "box.dds"}, {"txDetail", "detail.dds"}, {"txMaps", "maps.dds"}};
    ac::Kn5::Material post;
    post.shader = "ksPerPixelMultiMap"; // its detail not in use
    post.values = {{"useDetail", value(0)}, {"detailUVMultiplier", value(6)}, {"ksAlphaRef", value(0.075f)}};
    post.alpha_tested = true;
    post.textures = {{"txDiffuse", "box.dds"}, {"txDetail", "detail.dds"}};
    m.materials = {ground, box, post};
    m.nodes.push_back({});
    for (u32 k = 0; k < 3; ++k) {
        ac::Kn5::Node n;
        n.kind = ac::Kn5::Node::Mesh;
        n.name = "mesh" + std::to_string(k);
        n.parent = 0;
        n.material = k;
        n.casts_shadows = k != 2;
        n.vertices = {{{0, 0, 0}, {0, 1, 0}, {0, 0}, {1, 0, 0}}, {{1, 0, 0}, {0, 1, 0}, {1, 0}, {1, 0, 0}}, {{0, 0, 1}, {0, 1, 0}, {0, 1}, {1, 0, 0}}};
        n.indices = {0, 1, 2};
        m.nodes.push_back(n);
    }
    std::vector<std::string> notes;
    std::vector<render::MeshSurface> surfaces;
    const gt3r::scene::Model s = ac::kn5_model(m, {}, notes, &surfaces);
    CHECK(notes.empty() && s.meshes.size() == 3 && surfaces.size() == 3);
    auto name = [&](int texture) { return texture >= 0 && size_t(texture) < s.textures.size() ? s.textures[size_t(texture)].name : std::string(); };
    const render::MeshSurface& g = surfaces[0];
    CHECK(g.casts_shadows && name(g.mask) == "mask.dds" && name(g.detail[0]) == "r.dds" && name(g.detail[3]) == "a.dds");
    // multA 0: taken as 1.
    CHECK(g.scale[0] == 0.5f && g.scale[1] == 0.2f && g.scale[2] == 1 && g.scale[3] == 1 && g.gain == 1.2f);
    // The ground's fresnel numbers: no reflection, the sun's specular by the view.
    CHECK(g.fresnel_max == 0 && g.maps < 0 && g.glare && !surfaces[1].glare);
    CHECK(g.takes_shadows);
    CHECK(surfaces[1].layered() && surfaces[1].mask < 0 && name(surfaces[1].detail[0]) == "detail.dds" && surfaces[1].scale[0] == 6);
    CHECK(name(surfaces[1].maps) == "maps.dds" && surfaces[1].fresnel_c == 0.1f && surfaces[1].fresnel_max == 0.5f);
    CHECK(!surfaces[2].layered() && !surfaces[2].casts_shadows && surfaces[2].maps < 0);
    // Alpha tested at its ksAlphaRef, drawn from 1/8 up; its shadow at the threshold itself.
    const gt3r::scene::Primitive& p = s.meshes[2].primitives[0];
    CHECK((p.flags & gt3r::scene::kAlphaTest) && p.alpha_ref == 0.125f && surfaces[2].shadow_ref == 0.075f);
    // A building's or a far hill's: the details over its UVs, its multipliers pairs (along u, along v); 0 taken as 1.
    ac::Kn5 wall = m;
    wall.materials[0].shader = "ksMultilayer_objsp";
    wall.materials[0].values["multR"] = {0, 15, 80, 0};
    wall.materials[0].values["multG"] = {1.5f, 0, 4, 0};
    std::vector<render::MeshSurface> walls;
    ac::kn5_model(wall, {}, notes, &walls);
    CHECK(walls[0].at_uvs && walls[0].mask >= 0 && walls[0].layered() && !g.at_uvs);
    CHECK(walls[0].scale[0] == 15 && walls[0].scale_v[0] == 80 && walls[0].scale[1] == 1 && walls[0].scale_v[1] == 4);
    // Grass: its shades over the ground, marked as grass; trees take no shadows.
    ac::Kn5 green = m;
    green.materials[0].shader = "ksGrass";
    green.materials[0].values = {{"scale", {0, 0.005f, 0.01f, 0}}, {"gain", value(0.75f)}};
    green.materials[0].textures = {{"txDiffuse", "base.dds"}, {"txVariation", "r.dds"}};
    green.materials[1].shader = "ksTree";
    std::vector<render::MeshSurface> plants;
    ac::kn5_model(green, {}, notes, &plants);
    CHECK(plants[0].variation && plants[0].layered() && plants[0].mask < 0 && plants[0].gain == 0.75f);
    CHECK(plants[0].scale[0] == 0.005f && plants[0].scale_v[0] == 0.01f && plants[0].takes_shadows && !plants[1].takes_shadows);
    CHECK(plants[0].grass && !plants[1].grass); // (the grass switch's: ksGrass alone)
    // Custom Shaders Patch's emissive shaders: the emission times txEmissive (its red alone with emChannelsMode 1), and not
    // times the base with emSkipDiffuseMap 1. Other shaders' emission covers all of the mesh.
    ac::Kn5 lit = m;
    lit.materials[1].shader = "ksPerPixelMultiMap_emissive";
    lit.materials[1].textures["txEmissive"] = "a.dds";
    lit.materials[2].shader = "ksPerPixelMultiMap_AT_emissive";
    lit.materials[2].textures["txEmissive"] = "b.dds";
    lit.materials[2].values["emChannelsMode"] = value(1), lit.materials[2].values["emSkipDiffuseMap"] = value(1);
    std::vector<render::MeshSurface> glows;
    const gt3r::scene::Model glowing = ac::kn5_model(lit, {}, notes, &glows);
    const auto glow_name = [&](int t) { return t >= 0 ? glowing.textures[size_t(t)].name : std::string(); };
    CHECK(glow_name(glows[1].emissive) == "a.dds" && !glows[1].emissive_red && !glows[1].emissive_plain);
    CHECK(glow_name(glows[2].emissive) == "b.dds" && glows[2].emissive_red && glows[2].emissive_plain);
    CHECK(surfaces[1].emissive < 0 && glows[0].emissive < 0);
    // The *SimpleRefl materials mirror the sky alone, the others what is around; one that reflects nothing, nothing.
    ac::Kn5 house = m;
    house.materials[1].shader = "ksPerPixelMultiMapSimpleRefl", house.materials[2].shader = "ksPerPixelSimpleRefl";
    std::vector<render::MeshSurface> panes;
    ac::kn5_model(house, {}, notes, &panes);
    CHECK(panes[1].mirrors_sky && panes[1].fresnel_max == 0.5f && panes[1].maps >= 0 && !panes[2].mirrors_sky && !surfaces[1].mirrors_sky);
    render::MeshSurface around = panes[1];
    around.mirrors_sky = false;
    CHECK(render::same_look(panes[1], panes[1]) && !render::same_look(panes[1], around));
    // Not asked for: the base pictures alone.
    CHECK(ac::kn5_model(m, {}, notes).textures.size() == 2);
}

TEST(ac_track_sun) {
    auto near = [](const std::array<float, 3>& v, float x, float y, float z) {
        return std::fabs(v[0] - x) < 1e-4f && std::fabs(v[1] - y) < 1e-4f && std::fabs(v[2] - z) < 1e-4f;
    };
    const char* ini = "[LIGHTING]\nSUN_PITCH_ANGLE=30\nSUN_HEADING_ANGLE=90\n";
    // 13:00: leaned 30 degrees from overhead towards the heading (+X).
    CHECK(near(ac::sun_direction(ini, 0), 0.5f, std::sqrt(3.0f) / 2, 0));
    // Its path: the sun's angle turns it about the heading; 90 degrees on (held at 80) it is near the horizon.
    const float c80 = std::cos(80 * 3.14159265f / 180), s80 = std::sin(80 * 3.14159265f / 180), c30 = std::sqrt(3.0f) / 2;
    CHECK(near(ac::sun_direction(ini, 80), 0.5f, c80 * c30, s80 * c30));
    CHECK(near(ac::sun_direction(ini, 120), 0.5f, c80 * c30, s80 * c30));
    CHECK(near(ac::sun_direction(ini, -80), 0.5f, c80 * c30, -s80 * c30));
    CHECK(ac::sun_angle_at(10) == -48 && ac::sun_angle_at(18) == 80);
    // A track without the file (or a key): 45 degrees towards +Z, as AC has it.
    const float r = std::sqrt(0.5f), c16 = std::cos(16 * 3.14159265f / 180), s16 = std::sin(16 * 3.14159265f / 180);
    CHECK(near(ac::sun_direction("", 0), 0, r, r) && near(ac::sun_direction("", -16), s16 * r, c16 * r, r));
    CHECK(near(ac::sun_direction("[LIGHTING]\nSUN_PITCH_ANGLE=30\n", 0), 0, c30, 0.5f));
    // The whole circle: set at 90, below at 180, the same at -90 as at 270; turned about its axis.
    const ac::SunPath path = ac::sun_path(ini);
    CHECK(std::fabs(path.at(90)[1]) < 1e-6f && path.at(180)[1] < -0.5f && near(path.at(-90), path.at(270)[0], path.at(270)[1], path.at(270)[2]));
    CHECK(near(path.at(80), ac::sun_direction(ini, 120)[0], ac::sun_direction(ini, 120)[1], ac::sun_direction(ini, 120)[2]));
    {
        const auto k = path.axis(), v = path.at(10), w = path.at(40);
        constexpr float a = 30 * 3.14159265f / 180;
        const float d = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
        const std::array<float, 3> c{k[1] * v[2] - k[2] * v[1], k[2] * v[0] - k[0] * v[2], k[0] * v[1] - k[1] * v[0]};
        std::array<float, 3> r{};
        for (int i = 0; i < 3; ++i) r[size_t(i)] = v[size_t(i)] * std::cos(a) + c[size_t(i)] * std::sin(a) + k[size_t(i)] * d * (1 - std::cos(a));
        CHECK(near(w, r[0], r[1], r[2]));
    }
}

TEST(ac_ai_line) {
    // Three points along +x then +z: 0, 10 and 20 m.
    Bytes b(16 + 3 * 20, 0);
    auto put = [&](size_t at, const void* v) { std::memcpy(&b[at], v, 4); };
    const unsigned version = 7, count = 3;
    put(0, &version), put(4, &count);
    const float pts[3][4] = {{0, 1, 0, 0}, {10, 1, 0, 10}, {10, 1, 10, 20}};
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned k = 0; k < 4; ++k) put(16 + i * 20 + k * 4, &pts[i][k]);
    const auto line = ac::parse_ai_line(b);
    CHECK(line && line->points.size() == 3 && line->length() == 20.0f);
    std::array<float, 3> f{};
    const auto p = line->at(15, &f);
    CHECK(p[0] == 10.0f && p[2] == 5.0f && f[2] == 1.0f && f[0] == 0.0f);
    const auto q = line->at(25, &f); // wrapped
    CHECK(q[0] == 5.0f && f[0] == 1.0f);
    CHECK(!ac::parse_ai_line(Bytes(20, 0)));
    CHECK(line->points[1].speed == 0 && line->points[1].left == 0);
    // With its 18 values a point: the 1st the speed, the 6th and 7th the road's width to the left and right.
    Bytes more = b;
    more.resize(b.size() + 4 + 3 * 72, 0);
    std::memcpy(&more[b.size()], &count, 4);
    const float speed = 31, left = 4, right = 7;
    std::memcpy(&more[b.size() + 4 + 72], &speed, 4);
    std::memcpy(&more[b.size() + 4 + 72 + 20], &left, 4), std::memcpy(&more[b.size() + 4 + 72 + 24], &right, 4);
    const auto wide = ac::parse_ai_line(more);
    CHECK(wide && wide->points[1].speed == 31 && wide->points[1].left == 4 && wide->points[1].right == 7 && wide->points[2].left == 0);
}

TEST(ac_weather) {
    const auto w = ac::parse_weather("[HEADER]\nHDR_OFF_MULT=0.5\nANGLE_GAMMA=2\n[HORIZON]\nLOW=255,0,0,2\nHIGH=0,0,255,4 \n"
                                     "[SUN]\nHIGH=255,255,255,10\t\n",
                                     "[FOG]\nCOLOR=1,2,3\nBLEND=0.5\nDISTANCE=900\n");
    CHECK(w && w->angle_gamma == 2 && w->hdr_off_mult == 0.5f && w->fog_distance == 900 && w->fog_blend == 0.5f);
    CHECK(w->sun.low == w->sun.high && w->sun.high[3] == 10); // one value: both ends
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    // Overhead: the high colours; red 0, blue 255 / 255 x 4 x 0.5.
    const ac::WeatherLight top = ac::weather_light(*w, 90);
    CHECK(near(top.horizon[0], 0) && near(top.horizon[2], 2) && near(top.sun[1], 5) && near(top.fog[2], 1.5f));
    // 30 degrees up (sine 0.5): 1 - 0.5^2 = 3/4 of the way, strength 3.5.
    const ac::WeatherLight mid = ac::weather_light(*w, 30);
    CHECK(near(mid.horizon[0], 0.25f * 3.5f * 0.5f) && near(mid.horizon[2], 0.75f * 3.5f * 0.5f));
    // At the horizon: the low colours.
    CHECK(near(ac::weather_light(*w, 0).horizon[0], 1));
    // The fog hides 900 / its distance of the sky, all of it at 900 m and nearer, none without a fog.
    CHECK(near(top.sky_fog, 1));
    const auto far = ac::parse_weather("[HORIZON]\nLOW=1,1,1,1\n", "[FOG]\nDISTANCE=3600\n");
    CHECK(far && near(ac::weather_light(*far, 30).sky_fog, 0.25f));
    CHECK(ac::weather_light(*ac::parse_weather("[HORIZON]\nLOW=1,1,1,1\n", ""), 30).sky_fog == 0);
    CHECK(!ac::parse_weather("[HEADER]\nANGLE_GAMMA=2\n", ""));
}

TEST(ac_weather_clouds) {
    const auto w = ac::parse_weather("[HORIZON]\nLOW=1,1,1,1\n",
                                     "[CLOUDS]\nCOVER=0.9 ; how much\nCUTOFF=0.5\nCOLOR=3.05\nWIDTH=9\nHEIGHT=4\nRADIUS=6\nNUMBER=40\n");
    CHECK(w && w->clouds.cover == 0.9f && w->clouds.cutoff == 0.5f && w->clouds.color == 3.05f && w->clouds.number == 40);
    const auto places = ac::cloud_places(w->clouds, 7);
    CHECK(places.size() == 40);
    // Each 9 / 6 wide and 4 / 6 tall one unit away, between 12 degrees up and straight up, one in each fortieth of the
    // way around; the pictures among the seven.
    std::vector<int> slices(40, 0);
    bool ok = true;
    for (const ac::CloudPlace& p : places) {
        const float len = std::sqrt(p.centre[0] * p.centre[0] + p.centre[1] * p.centre[1] + p.centre[2] * p.centre[2]);
        ok = ok && std::fabs(len - 1) < 1e-4f && p.centre[1] >= std::sin(12 * 3.14159265f / 180) - 1e-5f;
        ok = ok && std::fabs(p.width - 1.5f) < 1e-6f && std::fabs(p.height - 4.0f / 6) < 1e-6f && p.picture >= 0 && p.picture < 7;
        float around = std::atan2(p.centre[2], p.centre[0]);
        if (around < 0) around += 6.2831853f;
        ++slices[size_t(std::min(int(around / 6.2831853f * 40), 39))];
    }
    CHECK(ok);
    CHECK(std::count(slices.begin(), slices.end(), 1) == 40);
    // The same sky each time; none without pictures or a size.
    CHECK(ac::cloud_places(w->clouds, 7)[3].centre == places[3].centre);
    CHECK(ac::cloud_places(w->clouds, 0).empty());
    CHECK(ac::cloud_places(ac::Weather::Clouds{}, 7).empty());
    // No [CLOUDS]: none.
    CHECK(ac::parse_weather("[HORIZON]\nLOW=1,1,1,1\n", "")->clouds.number == 0);
}

TEST(ac_digital_instruments) {
    const auto data = small_data();
    std::vector<std::string> notes;
    const std::vector<ac::Instrument> in = ac::read_digital_instruments(ac::AcIni::parse(data.at("digital_instruments.ini")), notes);
    CHECK(in.size() == 2);
    CHECK(in[0].input == "rpm" && in[0].lamps.size() == 2 && in[0].lamps[0].first == "TAG_RPM_0" &&
          in[0].lamps[0].second == 1000 && in[0].lamps[1].second == 4000);
    CHECK(in[1].input == "speed_kmh" && in[1].layouts.size() == 3 && in[1].parent == "DISPLAY_DATA" && in[1].align == 0);
    bool time_noted = false;
    for (const std::string& n : notes) time_noted = time_noted || n.find("TIME") != std::string::npos;
    CHECK(time_noted);
    // A font of 95 characters, each 10 of a 950 x 20 picture's columns: a character half the line's height wide.
    std::string spans;
    for (int k = 0; k < 95; ++k) spans += std::to_string(k / 95.0) + "\n";
    ac::Picture strip;
    strip.width = 950, strip.height = 20, strip.rgba.assign(950 * 20, 0xffffffffu);
    const ac::ReadoutFont font = ac::read_readout_font(spans, strip);
    CHECK(font.u.size() == 95 && std::fabs(font.width('7') - 0.01f / 0.95f) < 1e-6f && font.width('\x7f') == 0);
    // Speed, centred, a line 0.02 m high: the digits of 1, 2 and 3 places; "74" from -0.01 to 0.01, standing on 0.
    ac::Instrument speed = in[1];
    speed.size = 0.02f;
    const ac::Readout r = ac::readout_model(speed, font, {0, 0, 0}, {1, 0, 0}, {0, 1, 0});
    CHECK(r.model.meshes.size() == 60 && r.first.size() == 3 && r.first[1].size() == 2 && r.first[1][1] == 20);
    const auto& seven = r.model.meshes[size_t(r.first[1][0] + 7)].vertices;
    CHECK(seven.size() == 4 && std::fabs(seven[0].pos[0] + 0.01f) < 1e-5f && std::fabs(seven[0].pos[1] - 0.02f) < 1e-6f &&
          std::fabs(seven[1].pos[1]) < 1e-6f && std::fabs(seven[2].pos[0]) < 1e-5f);
    CHECK(ac::readout_text(speed, 74.4) == "74" && ac::readout_text(speed, 1234) == "234");
    std::vector<char> shown(r.model.meshes.size(), 0);
    CHECK(ac::readout_show(speed, r.first, "74", shown) && shown[size_t(r.first[1][0] + 7)] && shown[size_t(r.first[1][1] + 4)]);
    CHECK(std::count(shown.begin(), shown.end(), 1) == 2 && !ac::readout_show(speed, r.first, "7a", shown));
    // A fuel readout, a gear, an [LED_n] and a fixed text.
    const auto more = ac::read_digital_instruments(
        ac::AcIni::parse("[LED_0]\nOBJECT_NAME=SHIFT\nRPM_SWITCH=6000\nBLINK_SWITCH=6500\nBLINK_HZ=4\n"
                         "[ITEM_0]\nPARENT=D\nTYPE=FUEL\nDECIMALS=1\nPOSTFIX=L\nFONT=f\n[ITEM_1]\nPARENT=D\nTYPE=GEAR\n"
                         "[ITEM_2]\nPARENT=D\nTYPE=PLACE_HOLDER\nTEXT=km/h\n[ITEM_3]\nPARENT=D\nTYPE=PLACE_HOLDER\n"),
        notes);
    CHECK(more.size() == 4 && more[0].lamps.size() == 1 && more[0].lamps[0].second == 6000 && more[0].blink_from == 6500 &&
          more[0].blink_hz == 4);
    CHECK(more[1].font == "f" && ac::readout_text(more[1], 30) == "30.0L" && ac::readout_text(more[1], 2.04) == "2.0L");
    CHECK(more[1].layouts.size() == 3 && more[1].layouts[1] == std::string("\x01\x01.\x01L"));
    CHECK(ac::readout_text(more[2], -1) == "R" && ac::readout_text(more[2], 0) == "N" && ac::readout_text(more[2], 3) == "3");
    CHECK(more[3].input.empty() && ac::readout_text(more[3], 0) == "km/h");
    // The UI's own font in the same form.
    const ac::ReadoutFont ui = ac::readout_font_from_ttf(ByteSpan(gt3r::font_data::kBody, gt3r::font_data::kBody_size));
    CHECK(ui.u.size() == 95 && ui.strip.height == 64 && ui.width('0') > 0 && ui.width('0') < ui.width('W'));
}

TEST(ac_analog_instruments) {
    const char* text = "[RPM_INDICATOR]\nOBJECT_NAME=ARROW_RPM\nZERO=20\nSTEP=0.025\nOBJECT_NAME_MAX=ARROW_RPM_MAX\n"
                       "[WATER_TEMP]\nOBJECT_NAME=ARROW_WATER\nSTEP=2.25\nMIN_VALUE=50\nLUT=(50=3|90=91|130=179)\n"
                       "[SPEED_INDICATOR]\nOBJECT_NAME=ARROW_SPEED\nZERO=5\nLUT=speed.lut\n"
                       "[PLACE_HOLDER_0]\nOBJECT_NAME=ARROW_OIL\nZERO=-70\nSTEP=-1.77\n[TURBO_INDICATOR]\nOBJECT_NAME=\n[CLOCK]\nX=1\n";
    const std::map<std::string, std::string> files{{"speed.lut", "0|5\n100|95\n"}};
    std::vector<std::string> notes;
    const auto n = ac::read_analog_instruments(ac::AcIni::parse(text), files, notes);
    CHECK(n.size() == 5);
    if (n.size() != 5) return;
    CHECK(n[0].input == "rpm" && n[0].node == "ARROW_RPM" && n[0].max_node == "ARROW_RPM_MAX" && std::fabs(n[0].angle(4000) - 120) < 1e-3f);
    CHECK(n[1].input == "water_c" && std::fabs(n[1].angle(90) - 91) < 1e-3f && std::fabs(n[1].angle(20) - 3) < 1e-3f);
    CHECK(n[2].input == "speed_kmh" && std::fabs(n[2].angle(50) - 50) < 1e-3f);
    CHECK(n[3].input.empty() && n[3].angle(n[3].min_value) == -70);
    CHECK(n[4].input == "boost_bar" && n[4].node == "ARROW_TURBO"); // an empty OBJECT_NAME: the guide's name
    CHECK(notes.size() == 1 && notes[0].find("CLOCK") != std::string::npos);
}

TEST(ac_car_hull) {
    sim::CarSpec spec = sim::read_car_spec({{"car.ini", "[BASIC]\nGRAPHICS_OFFSET=0,-0.5,0.1\nINERTIA=1.6,1.2,3\n"}});
    sim::CarReach r = sim::car_reach(spec);
    CHECK(spec.hull.size() == 8 && std::fabs(r.side - 0.8) < 1e-4 && std::fabs(r.front - 1.6) < 1e-4 && std::fabs(r.back - 1.4) < 1e-4); // INERTIA's box
    CHECK(!sim::set_car_hull(spec, Bytes{1, 2, 3}) && spec.hull.size() == 8);
    CHECK(sim::set_car_hull(spec, small_kn5()));
    r = sim::car_reach(spec);
    CHECK(std::fabs(r.side - 1.1) < 1e-4 && std::fabs(r.front - 2.3) < 1e-4 && std::fabs(r.back - 2.1) < 1e-4); // the model's, moved as it is
    for (const auto& p : spec.hull) CHECK(p[1] < 0.91f && p[1] > -0.51f);
}

// The driver's pose: a .knh tree by name, a .ksanim's frame (a matrix, or a rotation, place and scale), and a model's bones
// given it.
TEST(ac_driver_pose) {
    const auto matrix = [](Out& o, float x, float y, float z) {
        const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
        for (const float f : m) o.f32(f);
    };
    Out knh;
    knh.str("SCENE_ROOT"), matrix(knh, 0, 0, 0), knh.u32_(2);
    knh.str("DRIVER:RIG_Center"), matrix(knh, 0.3f, 0.2f, -0.1f), knh.u32_(1);
    knh.str("DRIVER:RIG_Head"), matrix(knh, 0, 0.5f, 0), knh.u32_(0);
    knh.str("DRIVER:RIG_Center"), matrix(knh, 9, 9, 9), knh.u32_(0); // (a second of the name: the first is kept)
    const auto pose = ac::parse_knh(knh.b);
    CHECK(pose.size() == 3 && pose.at("DRIVER:RIG_Center")[12] == 0.3f && pose.at("DRIVER:RIG_Head")[13] == 0.5f);
    knh.b.pop_back();
    bool cut = false;
    try {
        ac::parse_knh(knh.b);
    } catch (const FormatError&) {
        cut = true;
    }
    CHECK(cut);

    // Version 2: three frames of a quarter turn about y, the place moving along x; the middle one taken.
    Out anim;
    anim.u32_(2), anim.u32_(1), anim.str("DRIVER:RIG_Center"), anim.u32_(3);
    const float s = std::sqrt(0.5f);
    for (int f = 0; f < 3; ++f)
        for (const float v : {0.0f, s, 0.0f, s, float(f), 0.0f, 0.0f, 1.0f, 1.0f, 2.0f}) anim.f32(v);
    const auto mid = ac::ksanim_frame(anim.b, 0.5).at("DRIVER:RIG_Center");
    // A point along +z turned a quarter about +y goes to +x (row vectors: the point times the matrix), scaled by z's 2 first.
    CHECK(std::fabs(mid[8] - 2) < 1e-5 && std::fabs(mid[10]) < 1e-5 && std::fabs(mid[0]) < 1e-5 && std::fabs(mid[2] + 1) < 1e-5);
    CHECK(mid[12] == 1 && std::fabs(mid[10]) < 1e-5 && std::fabs(mid[5] - 1) < 1e-5);
    CHECK(ac::ksanim_frame(anim.b, 0).at("DRIVER:RIG_Center")[12] == 0 && ac::ksanim_frame(anim.b, 1).at("DRIVER:RIG_Center")[12] == 2);
    Out v1;
    v1.u32_(1), v1.u32_(1), v1.str("DRIVER:RIG_Head"), v1.u32_(1), matrix(v1, 4, 5, 6);
    CHECK(ac::ksanim_frame(v1.b, 0.5).at("DRIVER:RIG_Head")[14] == 6);

    // A model's transform of the name posed; its mesh of the same name left as it is.
    ac::Kn5 m;
    m.nodes.resize(2);
    m.nodes[0].name = "DRIVER:RIG_Center";
    m.nodes[1].name = "DRIVER:RIG_Center", m.nodes[1].kind = ac::Kn5::Node::Mesh, m.nodes[1].parent = 0;
    m.textures.push_back({"suit.dds", Bytes(100, 1)});
    const ac::Kn5 posed = ac::posed_driver(m, pose);
    CHECK(posed.nodes[0].matrix[12] == 0.3f && posed.nodes[1].matrix[12] == 0);
    CHECK(posed.textures.size() == 1 && posed.textures[0].name == "suit.dds" && posed.textures[0].data.empty());
}

TEST(ac_car_lights) {
    // An old file (no OFF_COLOR read), then a VERSION 2 one; LIGHT_ANIMATION_n is not a lamp.
    const auto old = ac::read_car_lights(ac::AcIni::parse("[BRAKE_0]\nNAME=LIGHT_BRAKE\nCOLOR=250,0.0,0.0\nOFF_COLOR=9,0,0\n"
                                                          "[LIGHT_0]\nNAME=LIGHT_FRONT\nCOLOR=252.0,250.0,240\n"
                                                          "[LIGHT_ANIMATION_0]\nFILE=lights.ksanim\n[LIGHT_1]\nCOLOR=1,1,1\n"));
    CHECK(old.size() == 2 && old[0].brake && old[0].node == "LIGHT_BRAKE" && old[0].color[0] == 250 && !old[0].off);
    CHECK(!old[1].brake && old[1].node == "LIGHT_FRONT" && old[1].color[2] == 240);
    const auto v2 = ac::read_car_lights(ac::AcIni::parse("[HEADER]\nVERSION=2\n[BRAKE_0]\nNAME=REAR\nCOLOR=200,0,0\nOFF_COLOR=50,0,0\n"
                                                         "[BRAKE_1]\nNAME=CENTRE\nCOLOR=35,0,0\nOFF_COLOR=0,0,0\n"));
    CHECK(v2.size() == 2 && v2[0].off && (*v2[0].off)[0] == 50);
    // Its emission: braking COLOR, the lights alone OFF_COLOR, neither the material's own; a light with the lights.
    CHECK(!ac::lamp_emission(v2[0], false, false) && (*ac::lamp_emission(v2[0], true, false))[0] == 200);
    CHECK((*ac::lamp_emission(v2[0], false, true))[0] == 50 && (*ac::lamp_emission(v2[0], true, true))[0] == 200);
    CHECK(!ac::lamp_emission(old[0], false, true) && !ac::lamp_emission(old[1], true, false) && ac::lamp_emission(old[1], false, true));
    ac::CarLamp dim = v2[0];
    dim.color = {10, 0, 0};
    CHECK((*ac::lamp_emission(dim, true, true))[0] == 50); // the brighter of the two
    // Per mesh, the brightest of the lamps lit over it; none lit, none.
    std::vector<std::array<float, 4>> glow;
    ac::lamp_glow({v2[0], v2[1], old[1]}, {{}, {0, 1}, {1}, {2, 0}}, true, false, glow);
    CHECK(glow.size() == 4 && glow[0][3] == 0 && glow[1][3] == 1 && glow[1][0] == 200 && glow[2][0] == 35 && glow[3][0] == 200);
    ac::lamp_glow({v2[0], v2[1], old[1]}, {{}, {0, 1}, {1}, {2, 0}}, false, false, glow);
    CHECK(glow[1][3] == 0 && glow[2][3] == 0 && glow[3][3] == 0);
}

TEST(ac_ambient_shadows) {
    const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    // A car folder of our own: a body picture (red the shade) and one tyre's, and the body's size in the data.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "openac-test-ambient-shadows";
    std::filesystem::create_directories(dir);
    std::vector<gt3r::u32> px(4 * 4, 0xff000000u);
    px[5] = 0xff0000b4u; // red 180 inside
    gt3r::write_host_file((dir / "body_shadow.png").string(), gt3r::encode_png(4, 4, px));
    gt3r::write_host_file((dir / "tyre_2_shadow.png").string(), gt3r::encode_png(4, 4, px));
    const std::map<std::string, std::string> data{{"ambient_shadows.ini", "[SETTINGS]\nWIDTH=0.9\nLENGTH=2.2\n"}};
    std::vector<std::string> notes;
    const ac::AmbientShadows s = ac::read_ambient_shadows(dir.string(), &data, notes);
    std::filesystem::remove_all(dir);
    CHECK(notes.empty() && s.model.meshes.size() == 2 && s.body == 0 && s.tyres[2] == 1 && s.tyres[0] == -1);
    CHECK(near(s.width, 0.9f) && near(s.length, 2.2f));
    CHECK(near(s.model.bounds_max[0], 0.9f) && near(s.model.bounds_min[2], -2.2f));
    // Black, the red as alpha; blended.
    CHECK(s.model.textures[0].rgba[5] == 0xb4000000u && s.model.textures[0].rgba[0] == 0);
    CHECK(s.model.meshes[0].primitives[0].flags == gt3r::scene::kAlphaBlend);
    // The picture's top at the car's front (+z), its left at -x.
    const gt3r::scene::Vertex& v = s.model.meshes[0].vertices[1]; // (-x, +z)
    CHECK(v.uv[0] == 0 && v.uv[1] == 0);

    // The ground under four wheels: a plane rising 0.1 m a metre forward, 0.25 m under the model's y 0 at its middle.
    std::array<gt3r::render::Vec3, 4> middles{{{0.7f, 0.3f, 1.2f}, {-0.7f, 0.3f, 1.2f}, {0.7f, 0.3f, -1.2f}, {-0.7f, 0.3f, -1.2f}}};
    std::array<float, 4> below{};
    for (size_t c = 0; c < 4; ++c) below[c] = middles[c].y - (-0.25f + 0.1f * middles[c].z);
    const ac::GroundPlane g = ac::ground_under(middles, below);
    CHECK(near(g.y0, -0.25f) && near(g.az, 0.1f) && near(g.ax, 0));
    const gt3r::render::Vec3 p = ac::tyre_shadow_at(g, middles[0], 0).transform_point({0, 0, 0});
    CHECK(near(p.x, 0.7f) && near(p.z, 1.2f) && near(p.y, -0.25f + 0.12f + ac::kShadowLift));
}

TEST(ac_track_layout_files_in_any_case) {
    // A Windows game's track: its layout f1's models in models_F1.ini, a model named in another case than its file's.
    const std::filesystem::path root = gt3r::test::temp_dir("layout-case") / "tracks" / "street";
    std::filesystem::create_directories(root / "f1" / "data");
    std::filesystem::create_directories(root / "F1" / "Extension");
    std::filesystem::create_directories(root / "data");
    const auto put = [](const std::filesystem::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; };
    put(root / "models.ini", "[MODEL_0]\nFILE=base.kn5\n");
    put(root / "models_F1.ini", "[MODEL_0]\nFILE=base.kn5\n[MODEL_1]\nFILE=f1/extension/Sponsors.KN5\n");
    put(root / "base.kn5", "x");
    put(root / "F1" / "Extension" / "sponsors.kn5", "x");
    const auto t = ac::track_layout(root.string(), "f1");
    CHECK(t && t->models.size() == 2 && t->models[1].file == "F1/Extension/sponsors.kn5");
    const auto plain = ac::track_layout(root.string(), "");
    CHECK(plain && plain->models.size() == 1);
}

TEST(thin_parts_sorted_last) {
    // A tower's face (a 20 x 100 m quad) and a stay (a 0.4 m square tube 80 m long, leaning half up) in one mesh: the
    // stay's triangles end its indices; a street lamp's upright post would not count, nor a level rail.
    gt3r::scene::Mesh mesh;
    const auto vertex = [&](float x, float y, float z) {
        gt3r::scene::Vertex v{};
        v.pos[0] = x, v.pos[1] = y, v.pos[2] = z;
        mesh.vertices.push_back(v);
        return gt3r::u32(mesh.vertices.size() - 1);
    };
    const auto quad = [&](gt3r::u32 a, gt3r::u32 b, gt3r::u32 c, gt3r::u32 d) { mesh.indices.insert(mesh.indices.end(), {a, b, c, a, c, d}); };
    quad(vertex(0, 0, 0), vertex(20, 0, 0), vertex(20, 100, 0), vertex(0, 100, 0));
    const auto rod = [&](float x0, float y0, float z0, float x1, float y1, float z1) {
        gt3r::u32 e[2][4];
        for (int end = 0; end < 2; ++end)
            for (int k = 0; k < 4; ++k) {
                const float dx = (k & 1) ? 0.2f : -0.2f, dz = (k & 2) ? 0.2f : -0.2f;
                e[end][k] = end ? vertex(x1 + dx, y1, z1 + dz) : vertex(x0 + dx, y0, z0 + dz);
            }
        const int ring[4] = {0, 1, 3, 2};
        for (int k = 0; k < 4; ++k) quad(e[0][ring[k]], e[0][ring[(k + 1) % 4]], e[1][ring[(k + 1) % 4]], e[1][ring[k]]);
    };
    rod(40, 0, 10, 40 + 69.3f, 40, 10); // (80 m, half up: 30 degrees)
    const size_t face = 6;
    CHECK(openac::ac::thin_parts_last(mesh) == 24);
    CHECK(mesh.indices.size() == face + 24);
    for (size_t k = 0; k < mesh.indices.size(); ++k) CHECK((mesh.indices[k] < 4) == (k < face)); // (the face's 4 corners first)
    gt3r::scene::Mesh posts = mesh;
    posts.indices.resize(face);
    mesh = posts;
    rod(60, 0, 20, 60, 12, 20);    // an upright post
    rod(0, 0, 30, 80, 2, 30);      // a rail along a road climbing 2.5%
    CHECK(openac::ac::thin_parts_last(mesh) == 0);
    CHECK(openac::ac::thin_listed("bayshore_chunk2_geo_daikoku_baybridge01_") && !openac::ac::thin_listed("any_mesh"));
}
