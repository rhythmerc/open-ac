// Track packs (docs/STREAMING.md): a track's models cut into squares of the ground and read back.

#include "test_framework.h"

#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/render/forward.h"
#include "openac/stream/cell_choice.h"
#include "openac/stream/picture_blocks.h"
#include "openac/stream/streamed_ground.h"
#include "openac/stream/track_cost.h"
#include "openac/stream/track_pack.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <set>
#include <fstream>

namespace ac = openac::ac;
namespace stream = openac::stream;
using gt3r::Bytes;

namespace {

// A 4x4 DXT1 picture of one 5:6:5 color.
Bytes dxt1(gt3r::u16 color) {
    Bytes b(128 + 8, 0);
    auto put32 = [&](size_t at, gt3r::u32 v) {
        for (int k = 0; k < 4; ++k) b[at + size_t(k)] = gt3r::u8(v >> (8 * k));
    };
    std::memcpy(b.data(), "DDS ", 4);
    put32(4, 124), put32(8, 0x1007), put32(12, 4), put32(16, 4), put32(76, 32), put32(80, 4);
    std::memcpy(b.data() + 84, "DXT1", 4);
    b[128] = gt3r::u8(color), b[129] = gt3r::u8(color >> 8);
    return b;
}

ac::Kn5::Node transform(const std::string& name, int parent, float x, float y, float z, float sx = 1) {
    ac::Kn5::Node n;
    n.name = name, n.parent = parent;
    n.matrix = {sx, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    return n;
}

// A strip of road along x from x0 to x1 (in its node's frame), from z 1 to 5, a quad every `step` metres.
ac::Kn5::Node strip(const std::string& name, int parent, float x0, float x1, float step, gt3r::u32 material, float lod_out) {
    ac::Kn5::Node n;
    n.kind = ac::Kn5::Node::Mesh, n.name = name, n.parent = parent, n.material = material, n.lod_out = lod_out;
    for (float x = x0; x < x1 - 1e-3f; x += step) {
        const gt3r::u16 v = gt3r::u16(n.vertices.size());
        for (const auto& [px, pz] : {std::pair{x, 1.0f}, {x, 5.0f}, {x + step, 1.0f}, {x + step, 5.0f}}) {
            ac::Kn5::Vertex vx{};
            vx.pos[0] = px, vx.pos[2] = pz, vx.normal[1] = 1;
            n.vertices.push_back(vx);
        }
        for (gt3r::u16 i : {0, 1, 2, 2, 1, 3}) n.indices.push_back(gt3r::u16(v + i));
    }
    return n;
}

ac::Kn5::Material material(const std::string& name, const std::string& picture) {
    ac::Kn5::Material m;
    m.name = name, m.shader = "ksPerPixel";
    m.values["ksDiffuse"] = {0.4f, 0, 0, 0};
    m.values["ksEmissive"] = {0, 1, 2, 3};
    if (!picture.empty()) m.textures["txDiffuse"] = picture;
    return m;
}

void write(const std::filesystem::path& p, const Bytes& b) {
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}

// A track of two models: `road.kn5`, a road 100 m long under a node moved 1000 m along x (its pieces cut every 10 m
// square), a mirrored copy of a short piece, a physical mesh and the grid's first place; `sky.kn5`, a backdrop drawn at
// any distance (kept whole), with the same picture as the road's under another name and another picture under the
// road's picture's name.
std::filesystem::path small_track(const std::string& name) {
    const std::filesystem::path root = gt3r::test::temp_dir(name) / "tracks" / "strip";
    std::filesystem::create_directories(root / "data");
    ac::Kn5 road;
    road.textures.push_back({"Asphalt.dds", dxt1(0x1234)});
    road.materials = {material("asphalt", "asphalt.dds"), material("phys", "")};
    road.nodes.push_back(transform("root", -1, 0, 0, 0));
    road.nodes.push_back(transform("moved", 0, 1000, 0, 0));
    road.nodes.push_back(strip("road", 1, 0, 100, 5, 0, 500)); // node 2
    road.nodes.push_back(transform("mirrored", 0, 0, 0, 0, -1));
    road.nodes.push_back(strip("mirror_bit", 3, 0, 5, 5, 0, 500));
    ac::Kn5::Node phys = strip("1ROAD", 1, 0, 20, 20, 1, 0);
    phys.visible = false;
    road.nodes.push_back(phys);
    road.nodes.push_back(transform("AC_START_0", 0, 1005, 0, 0));
    road.nodes.push_back(strip("marker", 6, 0, 1, 1, 0, 0)); // a place's marker: left out
    ac::Kn5 sky;
    sky.textures.push_back({"other.dds", dxt1(0x1234)});  // the road's picture again
    sky.textures.push_back({"asphalt.dds", dxt1(0x00ff)}); // another under the same name
    sky.materials = {material("backdrop", "other.dds"), material("dark", "asphalt.dds")};
    sky.nodes.push_back(transform("root", -1, 0, 0, 0));
    sky.nodes.push_back(strip("backdrop", 0, -5000, 5000, 5000, 0, 0));
    sky.nodes.push_back(strip("dark", 0, 0, 5, 5, 1, 0));
    write(root / "road.kn5", ac::write_kn5(road));
    write(root / "sky.kn5", ac::write_kn5(sky));
    std::ofstream(root / "models.ini") << "[MODEL_0]\nFILE=road.kn5\nPOSITION=0,0,0\n[MODEL_1]\nFILE=sky.kn5\nPOSITION=0,0,0\n"
                                      "[MODEL_2]\nFILE=never.kn5\nPOSITION=0,0,0\n"; // (named, never there)
    return root;
}

} // namespace

TEST(kn5_written_reads_back) {
    ac::Kn5 m;
    m.textures.push_back({"a.dds", dxt1(0x1234)});
    m.materials = {material("one", "a.dds")};
    m.nodes.push_back(transform("root", -1, 0, 0, 0));
    m.nodes.push_back(transform("moved", 0, 3, 4, 5));
    m.nodes.push_back(strip("road", 1, 0, 10, 5, 0, 300));
    m.nodes.push_back(strip("other", 0, 0, 5, 5, 0, 0));
    const ac::Kn5 r = ac::Kn5::parse(ac::write_kn5(m));
    CHECK(r.textures.size() == 1 && r.textures[0].name == "a.dds" && r.textures[0].data == m.textures[0].data);
    CHECK(r.materials.size() == 1 && r.materials[0].values == m.materials[0].values && r.materials[0].textures == m.materials[0].textures);
    CHECK(r.nodes.size() == 4);
    CHECK(r.nodes[2].parent == 1 && r.nodes[3].parent == 0 && r.nodes[1].matrix == m.nodes[1].matrix);
    CHECK(r.nodes[2].indices == m.nodes[2].indices && r.nodes[2].vertices.size() == 8 && r.nodes[2].lod_out == 300);
    CHECK(r.world(2)[12] == 3);
}

// A headset's tall view takes no road away that AC's cockpit shows (the Nordschleife's asph-gr9: drawn to 750 m, its
// near end 1 m off from 630 m); a streamed track's scale, and a view narrower than the cockpit's, are their own.
TEST(headset_draw_distances) {
    namespace render = openac::render;
    render::MeshSurface road;
    road.lod_out = 750;
    CHECK(!road.drawn_at(render::lod_scale_for(96) * 630));
    CHECK(road.drawn_at(render::headset_lod_scale(96, false) * 630) && road.drawn_at(render::headset_lod_scale(96, false) * 1050));
    CHECK(!road.drawn_at(render::headset_lod_scale(96, false) * 1080));
    CHECK(render::headset_lod_scale(96, true) == render::lod_scale_for(96) && render::headset_lod_scale(40, false) == 0.5f);
}

TEST(track_pack_cuts_and_reads_back) {
    const std::filesystem::path root = small_track("pack-cut");
    const std::string path = (root.parent_path() / "strip.pack").string();
    stream::PackOptions opt;
    opt.cell = 10;
    opt.blocks = {}; // (no blocks: the cells counted)
    const stream::PackBuilt b = stream::build_track_pack(root.string(), path, opt);
    CHECK(b.sources == 2);
    CHECK(b.pictures == 2 && b.pictures_shared == 1); // the road's picture stored once
    CHECK(b.meshes == 3 && b.whole == 2);             // road, mirror bit, 1ROAD cut; the sky's two whole
    CHECK(b.left_out == 1);                           // the place's marker
    CHECK(b.triangles == 40 + 2 + 2 + 4 + 2);
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr);
    if (!pack) return;
    CHECK(pack->fresh(root.string()));
    CHECK(pack->cell_size() == 10);
    CHECK(pack->places().size() == 1 && pack->places()[0].place.name == "AC_START_0" && pack->places()[0].place.position()[0] == 1005);
    // The road: x 1000 .. 1100, a cell every 10 m, two quads each (the 1ROAD's 20 m quad in the cell of its middle).
    int road_cells = 0, whole = 0;
    gt3r::u64 tris = 0;
    for (size_t i = 0; i < pack->cells().size(); ++i) {
        const auto& c = pack->cells()[i];
        tris += c.triangles;
        if (c.whole) {
            ++whole;
            CHECK(pack->sources()[c.source].file == "sky.kn5" && c.pieces == 2);
            continue;
        }
        if (c.x >= 100) {
            ++road_cells;
            CHECK(c.reach == 500);
        }
    }
    CHECK(road_cells == 10 && whole == 1 && tris == b.triangles);
    // A cell read: its pieces in the model's frame, the middle of the whole road, its own materials and pictures.
    for (size_t i = 0; i < pack->cells().size(); ++i) {
        const auto& c = pack->cells()[i];
        if (c.whole || c.x != 104) continue;
        const stream::TrackPack::CellModel m = pack->read_cell(i, true);
        CHECK(m.model.nodes.size() == 2 && m.model.nodes[1].name == "road" && m.model.nodes[1].parent == 0);
        CHECK(m.model.nodes[1].indices.size() == 12 && m.model.nodes[1].vertices.size() == 8); // (two quads of their own)
        CHECK(c.lo[0] == 1040 && c.hi[0] == 1050);
        for (const auto& v : m.model.nodes[1].vertices) CHECK(v.pos[0] >= 1040 && v.pos[0] <= 1050);
        CHECK(std::fabs(m.middles[1][0] - 1050) < 1e-3f);
        CHECK(m.model.materials.size() == 1 && m.model.materials[0].name == "asphalt");
        CHECK(m.model.materials[0].values.at("ksEmissive") == (std::array<float, 4>{0, 1, 2, 3}));
        CHECK(m.model.textures.size() == 1 && m.model.textures[0].data == dxt1(0x1234));
    }
    // The sky's two pictures named apart: the dark one is not the road's.
    for (size_t i = 0; i < pack->cells().size(); ++i) {
        if (!pack->cells()[i].whole) continue;
        const stream::TrackPack::CellModel m = pack->read_cell(i, true);
        for (const auto& mt : m.model.materials)
            if (mt.name == "dark") CHECK(mt.textures.at("txDiffuse") == "asphalt.dds~1");
        for (const auto& t : m.model.textures)
            if (t.name == "asphalt.dds~1") CHECK(t.data == dxt1(0x00ff));
    }
    // The mirrored bit: at -x, its triangles turned back to face up as drawn.
    for (size_t i = 0; i < pack->cells().size(); ++i) {
        const auto& c = pack->cells()[i];
        if (c.whole || c.x != -1) continue;
        const stream::TrackPack::CellModel m = pack->read_cell(i, false);
        CHECK(m.model.nodes.size() == 2 && m.model.textures.size() == 1 && m.model.textures[0].data.empty());
        const auto& n = m.model.nodes[1];
        const float* a = n.vertices[n.indices[0]].pos;
        const float* bb = n.vertices[n.indices[1]].pos;
        const float* cc = n.vertices[n.indices[2]].pos;
        const float e1[3] = {bb[0] - a[0], bb[1] - a[1], bb[2] - a[2]}, e2[3] = {cc[0] - a[0], cc[1] - a[1], cc[2] - a[2]};
        const float up = e1[2] * e2[0] - e1[0] * e2[2]; // the face's normal, its y
        const ac::Kn5::Node& orig = strip("x", 0, 0, 5, 5, 0, 0);
        const float* oa = orig.vertices[orig.indices[0]].pos;
        const float* ob = orig.vertices[orig.indices[1]].pos;
        const float* oc = orig.vertices[orig.indices[2]].pos;
        const float o1[3] = {ob[0] - oa[0], 0, ob[2] - oa[2]}, o2[3] = {oc[0] - oa[0], 0, oc[2] - oa[2]};
        CHECK((up > 0) == (o1[2] * o2[0] - o1[0] * o2[2] > 0));
        CHECK(n.vertices[0].pos[0] <= 0);
    }
    // Changed models: not fresh; a model gone (the track sent with its pack alone): the pack stands for it.
    {
        std::ofstream(root / "sky.kn5", std::ios::app) << "x";
        CHECK(!pack->fresh(root.string()));
        std::filesystem::remove(root / "sky.kn5");
        CHECK(pack->fresh(root.string()));
    }
}

// A mesh drawn at any distance is kept in the always-loaded cell but cut by its triangles' count across the ground, so
// each part is culled on its own; one no wider than a cell, and a skinned one, stay one piece.
TEST(track_pack_cuts_meshes_drawn_at_any_distance) {
    const std::filesystem::path root = gt3r::test::temp_dir("pack-whole") / "tracks" / "far";
    std::filesystem::create_directories(root);
    ac::Kn5 m;
    m.textures.push_back({"a.dds", dxt1(0x1234)});
    m.materials = {material("backdrop", "a.dds")};
    m.nodes.push_back(transform("root", -1, 0, 0, 0));
    m.nodes.push_back(strip("backdrop", 0, -5000, 5000, 5, 0, 0)); // 4000 triangles, 10 km across
    m.nodes.push_back(strip("dense", 0, 0, 5, 0.002f, 0, 0));      // 5000 triangles, 5 m across
    write(root / "far.kn5", ac::write_kn5(m));
    std::ofstream(root / "models.ini") << "[MODEL_0]\nFILE=far.kn5\nPOSITION=0,0,0\n";
    const std::string path = (root.parent_path() / "far.pack").string();
    stream::PackOptions opt;
    opt.cell = 10;
    opt.blocks = {}; // (no blocks: the cells counted)
    const stream::PackBuilt b = stream::build_track_pack(root.string(), path, opt);
    CHECK(b.whole == 2 && b.meshes == 0 && b.triangles == 9000);
    // Drawn only: kept whole (always loaded), in cells by the square under each piece's middle (the backdrop's quarters,
    // x -3750 .. 3750, and the dense strip, x 2.5).
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr && pack->cells().size() == 5);
    if (!pack) return;
    int backdrop = 0, dense = 0;
    std::set<gt3r::u32> backdrop_meshes; // the mesh each piece was cut from: one
    gt3r::u32 triangles = 0;
    for (size_t c = 0; c < pack->cells().size(); ++c) {
        const auto& cell = pack->cells()[c];
        CHECK(cell.whole && cell.pieces == 1);
        triangles += cell.triangles;
        const stream::TrackPack::CellModel cm = pack->read_cell(c, false);
        for (size_t i = 1; i < cm.model.nodes.size(); ++i) {
            const ac::Kn5::Node& n = cm.model.nodes[i];
            float lo = 1e30f, hi = -1e30f;
            for (const auto& v : n.vertices) lo = std::min(lo, v.pos[0]), hi = std::max(hi, v.pos[0]);
            CHECK(n.lod_out == 0);
            CHECK(cell.x == int(std::floor(0.5f * (lo + hi) / 10)));
            if (n.name == "backdrop") backdrop_meshes.insert(cm.meshes[i]);
            if (n.name == "backdrop") {
                ++backdrop;
                CHECK(n.indices.size() == 3000 && hi - lo <= 2505); // a quarter of it
                CHECK(std::fabs(cm.middles[i][0]) < 1e-3f);          // drawn as the whole mesh is, from its middle
            } else {
                ++dense;
                CHECK(n.indices.size() == 15000);
            }
        }
    }
    CHECK(triangles == 9000);
    CHECK(backdrop == 4 && dense == 1 && backdrop_meshes.size() == 1);
}

TEST(track_pack_draws_physical_meshes_at_any_distance_by_square) {
    // A physical backdrop drawn at any distance (rocks one can hit): its ground one whole piece not drawn, its drawing
    // by square (its quarters) as a drawn-only one's, marked a drawn copy and so no ground of its own.
    const std::filesystem::path root = gt3r::test::temp_dir("pack-whole-physical") / "tracks" / "rocky";
    std::filesystem::create_directories(root);
    ac::Kn5 m;
    m.textures.push_back({"a.dds", dxt1(0x1234)});
    m.materials = {material("rock", "a.dds")};
    m.nodes.push_back(transform("root", -1, 0, 0, 0));
    m.nodes.push_back(strip("1ROCK_0", 0, -5000, 5000, 5, 0, 0)); // 4000 triangles, 10 km across
    write(root / "rocky.kn5", ac::write_kn5(m));
    std::ofstream(root / "models.ini") << "[MODEL_0]\nFILE=rocky.kn5\nPOSITION=0,0,0\n";
    const std::string path = (root.parent_path() / "rocky.pack").string();
    stream::PackOptions opt;
    opt.cell = 10;
    opt.blocks = {}; // (the cells counted)
    const stream::PackBuilt b = stream::build_track_pack(root.string(), path, opt);
    CHECK(b.whole == 1 && b.triangles == 4000 && b.physical_triangles == 4000);
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr);
    if (!pack) return;
    int ground = 0, drawn = 0, physical_cells = 0;
    gt3r::u32 ground_triangles = 0, drawn_triangles = 0;
    for (size_t c = 0; c < pack->cells().size(); ++c) {
        const auto& cell = pack->cells()[c];
        physical_cells += cell.physical > 0;
        const stream::TrackPack::CellModel cm = pack->read_cell(c, false);
        for (size_t i = 1; i < cm.model.nodes.size(); ++i) {
            const ac::Kn5::Node& n = cm.model.nodes[i];
            CHECK(n.name == "1ROCK_0"); // (its name kept: configs name it)
            if (!n.visible) {
                ++ground, ground_triangles += gt3r::u32(n.indices.size() / 3);
                CHECK(!(cm.meshes[i] & stream::TrackPack::kDrawnCopy) && cell.x == 0 && cell.physical > 0);
            } else {
                ++drawn, drawn_triangles += gt3r::u32(n.indices.size() / 3);
                CHECK((cm.meshes[i] & stream::TrackPack::kDrawnCopy) && cell.physical == 0);
            }
        }
    }
    CHECK(ground_triangles == 4000 && drawn_triangles == 4000 && drawn == 4 && physical_cells == 1);
}

namespace {

// A flat square of ground `side` metres wide at (x, z), a vertex every metre (its inside free to simplify).
ac::Kn5::Node patch(const std::string& name, float x, float z, int side, gt3r::u32 material, float lod_out) {
    ac::Kn5::Node n;
    n.kind = ac::Kn5::Node::Mesh, n.name = name, n.parent = 0, n.material = material, n.lod_out = lod_out;
    for (int j = 0; j <= side; ++j)
        for (int i = 0; i <= side; ++i) {
            ac::Kn5::Vertex v{};
            v.pos[0] = x + float(i), v.pos[2] = z + float(j), v.normal[1] = 1;
            v.uv[0] = float(i) / float(side), v.uv[1] = float(j) / float(side);
            n.vertices.push_back(v);
        }
    for (int j = 0; j < side; ++j)
        for (int i = 0; i < side; ++i) {
            const auto at = [&](int a, int b) { return gt3r::u16(b * (side + 1) + a); };
            for (const gt3r::u16 k : {at(i, j), at(i, j + 1), at(i + 1, j), at(i + 1, j), at(i, j + 1), at(i + 1, j + 1)}) n.indices.push_back(k);
        }
    return n;
}

} // namespace

TEST(track_pack_makes_levels_of_cells) {
    const std::filesystem::path root = gt3r::test::temp_dir("pack-levels") / "tracks" / "hills";
    std::filesystem::create_directories(root);
    ac::Kn5 m;
    m.textures.push_back({"a.dds", dxt1(0x1234)});
    m.materials = {material("ground", "a.dds"), material("bushes", "a.dds")};
    m.materials[1].shader = "ksTree";
    m.nodes.push_back(transform("root", -1, 0, 0, 0));
    m.nodes.push_back(patch("ground", 0, 0, 60, 0, 5000));  // 7200 triangles, one cell
    m.nodes.push_back(patch("bushes", 0, 70, 12, 1, 5000)); // 288, foliage: kept as it is
    write(root / "hills.kn5", ac::write_kn5(m));
    std::ofstream(root / "models.ini") << "[MODEL_0]\nFILE=hills.kn5\nPOSITION=0,0,0\n";
    const std::string path = (root.parent_path() / "hills.pack").string();
    stream::PackOptions opt;
    const stream::PackBuilt b = stream::build_track_pack(root.string(), path, opt);
    CHECK(b.levels >= 1);
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr && pack->cells().size() == 1);
    if (!pack || pack->cells().size() != 1) return;
    const auto& c = pack->cells()[0];
    CHECK(c.triangles == 7488 && !c.levels.empty());
    float error = 0;
    for (const auto& l : c.levels) {
        CHECK(l.error > error && l.triangles < c.triangles);
        error = l.error;
    }
    CHECK(std::fabs(c.levels[0].error - 400 * opt.level_angle) < 1e-4f);
    // Its first level: the ground simplified, its edges where they were (the cell's seams); the bushes as they were.
    const stream::TrackPack::CellModel cm = pack->read_cell(0, false, 1);
    CHECK(cm.model.nodes.size() == 3 && cm.middles.size() == 3);
    for (size_t i = 1; i < cm.model.nodes.size(); ++i) {
        const ac::Kn5::Node& n = cm.model.nodes[i];
        if (n.name == "bushes") {
            CHECK(n.indices.size() == 288 * 3);
            continue;
        }
        CHECK(n.name == "ground" && n.indices.size() / 3 < 7200 / 4 && n.lod_out == 5000);
        int corners = 0;
        for (const auto& v : n.vertices) corners += (v.pos[0] == 0 || v.pos[0] == 60) && (v.pos[2] == 0 || v.pos[2] == 60);
        CHECK(corners == 4);
        std::set<int> edge; // the vertices along its edge z 0: all kept
        for (const auto& v : n.vertices)
            if (v.pos[2] == 0) edge.insert(int(v.pos[0]));
        CHECK(edge.size() == 61);
    }
    bool threw = false;
    try {
        pack->read_cell(0, false, int(c.levels.size()) + 1);
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
    // Chosen by the error a pixel allows where the eyes are: none with no pixel's angle, the first from where 400 m
    // of them reach one pixel, the cell as it is near.
    const std::vector<stream::Placed> models = {{0, {}}};
    stream::CellChoice choice;
    auto level_at = [&](double x) {
        const auto w = stream::wanted_cells(*pack, models, {x, 0, 30}, {}, choice);
        return w.empty() ? -1 : w[0].level;
    };
    CHECK(level_at(-1000) == 0);
    choice.pixel = opt.level_angle;
    CHECK(level_at(-30) == 0);
    CHECK(level_at(-420) == 1);
    CHECK(stream::level_for(c, 1e9) == int(c.levels.size()));
}

// An uncompressed 32-bit DDS of w x h texels (memory order B, G, R, A), each `texel(x, y)` as 0xAARRGGBB.
template <class F>
Bytes dds32(gt3r::u32 w, gt3r::u32 h, F texel) {
    Bytes b(128 + size_t(w) * h * 4, 0);
    auto put32 = [&](size_t at, gt3r::u32 v) {
        for (int k = 0; k < 4; ++k) b[at + size_t(k)] = gt3r::u8(v >> (8 * k));
    };
    std::memcpy(b.data(), "DDS ", 4);
    put32(4, 124), put32(8, 0x100f), put32(12, h), put32(16, w), put32(76, 32), put32(80, 0x41), put32(88, 32);
    put32(92, 0x00ff0000), put32(96, 0x0000ff00), put32(100, 0x000000ff), put32(104, 0xff000000);
    for (gt3r::u32 y = 0; y < h; ++y)
        for (gt3r::u32 x = 0; x < w; ++x) put32(128 + (size_t(y) * w + x) * 4, texel(x, y));
    return b;
}

TEST(track_pack_prepares_pictures_for_each_alpha_test) {
    // One 8 x 8 picture, its rows opaque and clear in turn, four colours by quarter: drawn by an alpha-tested material
    // (threshold 0.6) in one cell and an opaque one in another.
    const std::filesystem::path root = gt3r::test::temp_dir("pack-astc") / "tracks" / "leaves";
    std::filesystem::create_directories(root);
    const auto colour = [](gt3r::u32 x, gt3r::u32 y) { return x < 4 ? (y < 4 ? 0xc02040u : 0x20c040u) : (y < 4 ? 0x2040c0u : 0xc0c020u); };
    ac::Kn5 m;
    m.textures.push_back({"leaf.dds", dds32(8, 8, [&](gt3r::u32 x, gt3r::u32 y) { return colour(x, y) | (y % 2 ? 0u : 0xff000000u); })});
    ac::Kn5::Material tested = material("leaves", "leaf.dds");
    tested.alpha_tested = true;
    tested.values["ksAlphaRef"] = {0.6f, 0, 0, 0};
    m.materials = {tested, material("board", "leaf.dds")};
    m.nodes.push_back(transform("root", -1, 0, 0, 0));
    m.nodes.push_back(strip("leaves", 0, 0, 5, 5, 0, 500));
    m.nodes.push_back(strip("board", 0, 20, 25, 5, 1, 500));
    write(root / "leaves.kn5", ac::write_kn5(m));
    std::ofstream(root / "models.ini") << "[MODEL_0]\nFILE=leaves.kn5\nPOSITION=0,0,0\n";

    const std::string path = (root.parent_path() / "leaves.headset.pack").string();
    stream::PackOptions opt;
    opt.cell = 10, opt.astc = true, opt.originals = false, opt.threads = 2;
    const stream::PackBuilt b = stream::build_track_pack(root.string(), path, opt);
    CHECK(b.forms == 2);
    CHECK(!std::filesystem::exists(path + ".first") && !std::filesystem::exists(path + ".part"));
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr);
    if (!pack) return;
    CHECK(pack->pictures().size() == 1 && pack->pictures()[0].size == 0); // (its file left out)
    bool threw = false;
    try {
        pack->read_picture(0);
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
    const int ref = stream::alpha_key(0.6f);
    const stream::TrackPack::Form* plain = pack->form(0, -1);
    const stream::TrackPack::Form* cover = pack->form(0, ref);
    CHECK(plain && cover && !pack->form(0, stream::alpha_key(0.5f)));
    if (!plain || !cover) return;
    // 8 x 8 down to 1 x 1: four levels, 4 + 1 + 1 + 1 blocks.
    CHECK(plain->width == 8 && plain->height == 8 && plain->levels == 4 && plain->size == 7 * 16);
    const Bytes pb = pack->read_form(*plain), cb = pack->read_form(*cover);
    const ac::Picture top = stream::astc_picture(pb.data(), pb.size(), 8, 8);
    int worst = 0;
    for (gt3r::u32 y = 0; y < 8; ++y)
        for (gt3r::u32 x = 0; x < 8; ++x) {
            const gt3r::u32 want = colour(x, y), got = top.rgba[size_t(y) * 8 + x];
            for (int k = 0; k < 3; ++k) // (ours R, G, B in memory order; the colour as 0xRRGGBB)
                worst = std::max(worst, std::abs(int((got >> (8 * k)) & 255) - int((want >> (16 - 8 * k)) & 255)));
            worst = std::max(worst, std::abs(int(got >> 24) - (y % 2 ? 0 : 255)));
        }
    CHECK(worst <= 8);
    // Halved, every texel is half covered (alpha 128): under 0.6 as is (within the blocks' error), lifted over it where
    // the cover is kept.
    const ac::Picture plain_half = stream::astc_picture(pb.data() + 64, pb.size() - 64, 4, 4);
    const ac::Picture cover_half = stream::astc_picture(cb.data() + 64, cb.size() - 64, 4, 4);
    CHECK(std::abs(int(plain_half.rgba[5] >> 24) - 128) <= 8);
    CHECK(int(cover_half.rgba[5] >> 24) > 153);

    // An alpha test it was not prepared for: the nearest threshold's, one without only for one without.
    CHECK(pack->nearest_form(0, stream::alpha_key(0.1f)) == cover && pack->nearest_form(0, -1) == plain && !pack->nearest_form(1, -1));

    // The track's CSP config gives the leaves another threshold and the board one: prepared for those too, as the
    // config's switch may be off.
    std::filesystem::create_directories(root / "extension");
    std::ofstream(root / "extension" / "ext_config.ini") << "[SHADER_REPLACEMENT_0]\nMATERIALS=leaves\nPROP_0=ksAlphaRef, 0.35\n"
                                                            "[SHADER_REPLACEMENT_1]\nMATERIALS=board\nBLEND_MODE=ALPHA_TEST\nPROP_0=ksAlphaRef, 0.2\n";
    const std::string with_config = (root.parent_path() / "leaves.config.pack").string();
    CHECK(stream::build_track_pack(root.string(), with_config, opt).forms == 4);
    const auto changed = stream::TrackPack::open(with_config);
    CHECK(changed != nullptr);
    if (changed)
        for (const float a : {-1.0f, 0.6f, 0.35f, 0.2f}) CHECK(changed->form(0, stream::alpha_key(a)) != nullptr);
}

TEST(track_pack_refuses_other_files) {
    const std::filesystem::path dir = gt3r::test::temp_dir("pack-refuse");
    write(dir / "junk.pack", Bytes(64, 7));
    std::string why;
    CHECK(stream::TrackPack::open((dir / "junk.pack").string(), &why) == nullptr && !why.empty());
    CHECK(stream::TrackPack::open((dir / "none.pack").string(), &why) == nullptr);
}

TEST(streamed_ground_casts_over_the_cells_in) {
    using openac::sim::V3;
    std::vector<openac::sim::Surface> surfaces;
    openac::sim::read_surfaces("[SURFACE_0]\nKEY=ROAD\nFRICTION=1\n", surfaces);
    auto quad = [&](double x0, double x1, double y) {
        auto g = std::make_shared<openac::sim::TrackCollision>(surfaces);
        g->add_triangle({x0, y, 0}, {x1, y, 0}, {x0, y, 10}, 0, 1);
        g->add_triangle({x1, y, 0}, {x1, y, 10}, {x0, y, 10}, 0, 1);
        g->build();
        return g;
    };
    stream::StreamedGround ground(surfaces, 8);
    ground.add(1, quad(0, 10, 0), {0, 0, 0}, {10, 0, 10});
    ground.add(2, quad(10, 20, 1), {10, 1, 0}, {20, 1, 10});
    CHECK(ground.size() == 2 && ground.triangles() == 4);
    const auto a = ground.cast({5, 5, 5}, {0, -1, 0}, 10), b = ground.cast({15, 5, 5}, {0, -1, 0}, 10);
    CHECK(a && std::fabs(a->point.y) < 1e-9 && a->mesh == 1);
    CHECK(b && std::fabs(b->point.y - 1) < 1e-9);
    CHECK(!ground.cast({25, 5, 5}, {0, -1, 0}, 10));
    CHECK(ground.nothing_in({30, -1, 0}, {40, 2, 10}) && !ground.nothing_in({5, -1, 2}, {6, 1, 3}));
    ground.remove(2);
    CHECK(!ground.cast({15, 5, 5}, {0, -1, 0}, 10) && ground.cast({5, 5, 5}, {0, -1, 0}, 10));
}

// A wall's surface is the cells' last, WALL (TrackCollision adds it to the surfaces it is given): the streamed ground's
// table has it too. Without it a wheel or the body against a barrier on a streamed track read a surface past the
// table's end, its friction whatever lay there: on SRP the car flew off or went to NaN at the barriers.
TEST(streamed_ground_knows_the_walls) {
    using openac::sim::V3;
    std::vector<openac::sim::Surface> surfaces;
    openac::sim::read_surfaces("[SURFACE_0]\nKEY=ROAD\nFRICTION=1\n", surfaces);
    auto g = std::make_shared<openac::sim::TrackCollision>(surfaces);
    const int wall = g->surface_of_name("1WALL_LEFT");
    CHECK(wall == 1 && g->surface(wall).wall);
    g->add_triangle({0, 0, 0}, {0, 2, 0}, {0, 0, 10}, wall, 1); // a wall across x = 0
    g->add_triangle({0, 2, 0}, {0, 2, 10}, {0, 0, 10}, wall, 1);
    g->build();
    stream::StreamedGround ground(surfaces, 8);
    ground.add(1, g, {0, 0, 0}, {0, 2, 10});
    const auto hit = ground.cast({-1, 1, 5}, {1, 0, 0}, 2);
    CHECK(hit && hit->surface == wall);
    if (hit) {
        const openac::sim::Surface& s = ground.surface(hit->surface);
        CHECK(s.wall && s.key == "WALL" && std::fabs(s.friction - 0.3f) < 1e-6f && !s.valid_track);
    }
    CHECK(ground.surface(0).key == "ROAD");
    // A number neither knows: the wall's, not memory past the table.
    CHECK(ground.surface(57).wall && ground.surface(-3).wall && g->surface(57).wall);
}

TEST(wanted_cells_by_the_eyes_and_the_cars) {
    const std::filesystem::path root = small_track("pack-want");
    const std::string path = (root.parent_path() / "strip.pack").string();
    stream::PackOptions opt;
    opt.cell = 10;
    opt.blocks = {}; // (the cells themselves: track_pack_blocks_* for blocks)
    stream::build_track_pack(root.string(), path, opt);
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr);
    if (!pack) return;
    const std::vector<stream::Placed> models = {{0, {}}, {1, {}}};
    // Measured from their mesh's middle: the road's pieces are seen from within 500 m of x 1050, eyes at x 1700 see
    // none, at 1500 all.
    stream::CellChoice choice;
    choice.margin = 100, choice.mesh_middles = true;
    auto count = [&](const std::vector<stream::Wanted>& w, bool whole) {
        int n = 0;
        for (const auto& x : w) n += pack->cells()[x.cell].whole == whole;
        return n;
    };
    const auto far = stream::wanted_cells(*pack, models, {1700, 0, 0}, {}, choice);
    CHECK(count(far, true) == 1 && count(far, false) == 0); // the sky alone
    const auto near = stream::wanted_cells(*pack, models, {1500, 0, 0}, {}, choice);
    CHECK(count(near, false) == 10); // the road's ten (the mirrored bit's mesh middle, x -2.5, is too far)
    // A car at x 1005 far from the eyes: the ground under it (the 1ROAD's cells, 100 and 101) first.
    const auto car = stream::wanted_cells(*pack, models, {5000, 0, 0}, {{1005, 0, 3}}, choice);
    CHECK(car.size() == 3 && car[0].ground && car[1].ground);
    CHECK(pack->cells()[car[0].cell].x == 100 && car[0].distance == 0);
    // Each piece from its own (in its cell, 10 m): at x 1655 the cells from x 1050 on, nearest first.
    choice.mesh_middles = false;
    const auto own = stream::wanted_cells(*pack, models, {1655, 0, 0}, {}, choice);
    CHECK(count(own, false) == 5);
    const auto first = std::find_if(own.begin(), own.end(), [&](const stream::Wanted& w) { return !pack->cells()[w.cell].whole; });
    CHECK(first != own.end() && pack->cells()[first->cell].x == 109);
}

TEST(track_cost_from_headers) {
    const std::filesystem::path root = small_track("track_cost");
    const std::vector<stream::LayoutCost> layouts = stream::track_cost(root.string());
    CHECK(layouts.size() == 1 && layouts[0].layout.empty());
    const stream::LayoutCost& l = layouts[0];
    // Three pictures (two by the same name in another case, each its own), 4 x 4 each; the meshes' counts as written.
    CHECK(l.models.size() == 2 && l.pictures == 3 && l.texels == 48 && l.unknown_pictures == 0); // (never.kn5: not there)
    CHECK(l.meshes == 6 && l.triangles == 40 + 2 + 2 + 2 + 4 + 2 && l.vertices == 104);
    CHECK(l.rgba_bytes() == 48 * 4 * 4 / 3 && l.astc_bytes() == 48 * 4 / 3);
    CHECK(l.readable);
    // Pictures taken to 2 x 2 at most.
    CHECK(stream::track_cost(root.string(), 2)[0].texels == 12);
    // Not a model.
    write(root / "junk.kn5", Bytes{'n', 'o', 'p', 'e', 0, 0, 0, 0, 0, 0});
    const stream::ModelCost junk = stream::model_cost((root / "junk.kn5").string());
    CHECK(!junk.readable && !junk.why.empty() && junk.bytes == 10);
}

TEST(made_levels_thin_foliage_keeping_its_cover) {
    // 400 cards a metre square (two triangles each, apart) in a 20 x 20 m grid, and one crossed pair sharing an edge.
    ac::Kn5::Node bush;
    bush.kind = ac::Kn5::Node::Mesh;
    auto quad = [&](float x, float z) {
        const auto v0 = gt3r::u16(bush.vertices.size());
        for (int k = 0; k < 4; ++k) {
            ac::Kn5::Vertex v{};
            v.pos[0] = x + float(k & 1), v.pos[1] = float(k >> 1), v.pos[2] = z;
            bush.vertices.push_back(v);
        }
        for (int i : {0, 1, 2, 1, 3, 2}) bush.indices.push_back(gt3r::u16(v0 + i));
    };
    for (int i = 0; i < 20; ++i)
        for (int j = 0; j < 20; ++j) quad(float(i) * 1.5f, float(j) * 1.5f);
    auto area = [](const ac::Kn5::Node& n) {
        double a = 0;
        for (size_t t = 0; t + 2 < n.indices.size(); t += 3) {
            const float* p0 = n.vertices[n.indices[t]].pos;
            const float* p1 = n.vertices[n.indices[t + 1]].pos;
            const float* p2 = n.vertices[n.indices[t + 2]].pos;
            const double u[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]}, w[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
            const double c[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
            a += std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]) / 2;
        }
        return a;
    };
    // Near (a pixel of a centimetre): every card as it is.
    const ac::Kn5::Node near = stream::thin_foliage(bush, 0.01f);
    CHECK(near.indices.size() == bush.indices.size() && near.vertices.size() == bush.vertices.size());
    // A card half as wide as kFoliageCardPixels: a quarter kept (each twice the size), covering about as much.
    const ac::Kn5::Node far = stream::thin_foliage(bush, 2 / stream::kFoliageCardPixels);
    const size_t cards = far.indices.size() / 6;
    CHECK(cards > 70 && cards < 130);
    CHECK(far.vertices.size() == cards * 4); // (only the kept cards' vertices)
    CHECK(std::fabs(area(far) / area(bush) - 1) < 0.25);
    // Farther: fewer still (about the least share), and each among the nearer level's (by where they are).
    const ac::Kn5::Node farther = stream::thin_foliage(bush, 1.0f);
    CHECK(farther.indices.size() / 6 < cards && double(farther.indices.size() / 6) >= 0.6 * stream::kFoliageLeast * 400);
    std::set<std::pair<int, int>> kept;
    auto middle = [](const ac::Kn5::Node& n, size_t c) {
        float x = 0, z = 0;
        for (int k = 0; k < 4; ++k) x += n.vertices[c * 4 + size_t(k)].pos[0] / 4, z += n.vertices[c * 4 + size_t(k)].pos[2] / 4;
        return std::pair<int, int>{int(std::lround(x * 10)), int(std::lround(z * 10))};
    };
    for (size_t c = 0; c < cards; ++c) kept.insert(middle(far, c));
    bool among = true;
    for (size_t c = 0; c < farther.indices.size() / 6; ++c) among = among && kept.count(middle(farther, c));
    CHECK(among);
    // A crossed pair sharing vertices is one card: kept or left whole.
    ac::Kn5::Node pair;
    pair.kind = ac::Kn5::Node::Mesh;
    for (int k = 0; k < 4; ++k) {
        ac::Kn5::Vertex v{};
        v.pos[0] = float(k & 1), v.pos[1] = float(k >> 1);
        pair.vertices.push_back(v);
    }
    for (int i : {0, 1, 2, 1, 3, 2}) pair.indices.push_back(gt3r::u16(i));
    const size_t n = stream::thin_foliage(pair, 1.0f).indices.size();
    CHECK(n == 0 || n == 6);
}

TEST(track_pack_blocks_stand_for_far_cells) {
    // The road's ten 10 m cells in blocks of 40 m (three: 4, 4 and 2 cells), drawn from 30 m off.
    const std::filesystem::path root = small_track("pack-blocks");
    const std::string path = (root.parent_path() / "strip.pack").string();
    stream::PackOptions opt;
    opt.cell = 10, opt.blocks = {{40, 30, {}}};
    const stream::PackBuilt b = stream::build_track_pack(root.string(), path, opt);
    CHECK(b.blocks == 3);
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr);
    if (!pack) return;
    size_t members = 0;
    for (size_t i = 0; i < pack->cells().size(); ++i) {
        const stream::TrackPack::Cell& c = pack->cells()[i];
        if (!c.is_block()) continue;
        CHECK(c.physical == 0 && c.members.size() >= 2);
        for (const gt3r::u32 m : c.members) {
            CHECK(pack->cells()[m].block == i && !pack->cells()[m].is_block());
            ++members;
        }
    }
    CHECK(members == 10);
    std::vector<stream::Placed> models;
    for (size_t s = 0; s < pack->sources().size(); ++s) models.push_back({gt3r::u32(s), {}});
    // 300 m to the side: the blocks in the road's cells' place.
    const openac::sim::V3 far{1050, 0, 300};
    auto wanted = stream::wanted_cells(*pack, models, far, {});
    size_t blocks = 0, cut = 0;
    for (const stream::Wanted& w : wanted) {
        const stream::TrackPack::Cell& c = pack->cells()[w.cell];
        blocks += c.is_block(), cut += c.block != ~0u;
    }
    CHECK(blocks == 3 && cut == 0);
    // At the road's start: the first block's square too near, its members wanted; the others' blocks.
    wanted = stream::wanted_cells(*pack, models, {1001, 0, 2}, {});
    blocks = cut = 0;
    for (const stream::Wanted& w : wanted) {
        const stream::TrackPack::Cell& c = pack->cells()[w.cell];
        blocks += c.is_block(), cut += c.block != ~0u;
    }
    CHECK(blocks == 2 && cut == 4);
    // Blocks off: the cells as they are.
    stream::CellChoice none;
    none.blocks = false;
    blocks = 0;
    for (const stream::Wanted& w : stream::wanted_cells(*pack, models, far, {}, none)) blocks += pack->cells()[w.cell].is_block();
    CHECK(blocks == 0);
    // A limit: nothing drawn past it (the sky's backdrop, kept whole, included).
    stream::CellChoice near;
    near.limit = 100;
    CHECK(stream::wanted_cells(*pack, models, {1050, 0, 2000}, {}, near).empty());
}

TEST(track_pack_blocks_in_levels) {
    // Blocks of 20 m from 15 m (five, two cells each), and of 40 m from 30 m over them (two: the last 40 m square holds
    // one block of the level below, nothing to join).
    const std::filesystem::path root = small_track("pack-block-levels");
    const std::string path = (root.parent_path() / "strip.pack").string();
    stream::PackOptions opt;
    opt.cell = 10, opt.blocks = {{20, 15, {}}, {40, 30, {}}};
    CHECK(stream::build_track_pack(root.string(), path, opt).blocks == 7);
    const auto pack = stream::TrackPack::open(path);
    CHECK(pack != nullptr);
    if (!pack) return;
    std::vector<stream::Placed> models;
    for (size_t s = 0; s < pack->sources().size(); ++s) models.push_back({gt3r::u32(s), {}});
    const auto kinds = [&](const openac::sim::V3& eyes, size_t& small, size_t& big, size_t& cut) {
        small = big = cut = 0;
        for (const stream::Wanted& w : stream::wanted_cells(*pack, models, eyes, {})) {
            const stream::TrackPack::Cell& c = pack->cells()[w.cell];
            small += c.block_from == 15, big += c.block_from == 30, cut += c.block != ~0u && !c.is_block();
        }
    };
    size_t small = 0, big = 0, cut = 0;
    kinds({1050, 0, 300}, small, big, cut); // far: the two big ones and the small one in none
    CHECK(big == 2 && small == 1 && cut == 0);
    kinds({1001, 0, 2}, small, big, cut); // at the start: its own cells, the next small block, the last big one and the lone small one
    CHECK(cut == 2 && small >= 1 && big == 1);
    // Each block's members point back at it.
    for (size_t i = 0; i < pack->cells().size(); ++i)
        for (const gt3r::u32 m : pack->cells()[i].members) CHECK(pack->cells()[m].block == i);
}
