// The LODs made for cars that come without what a headset needs (app/car_lod_files.h), kept beside their models. The cars
// are the tests' own small files.

#include "test_framework.h"

#include "car_lod_files.h"

#include "base/file.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/render/shadow_mesh.h"
#include "openac/stream/pack_jobs.h"

#include <cmath>
#include <filesystem>
#include <fstream>

namespace ac = openac::ac;
namespace app = openac::app;
namespace fs = std::filesystem;

namespace {

// A car of `sheets` gently waved sheets of 100 x 100 quads (20,000 triangles each), a metre across, behind one another.
void write_car(const fs::path& folder, int sheets) {
    ac::Kn5 m;
    ac::Kn5::Material mt;
    mt.name = "paint", mt.shader = "ksPerPixel";
    m.materials = {mt};
    ac::Kn5::Node root;
    root.name = "root", root.parent = -1, root.matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    m.nodes.push_back(root);
    for (int s = 0; s < sheets; ++s) {
        ac::Kn5::Node n;
        n.kind = ac::Kn5::Node::Mesh, n.name = "sheet" + std::to_string(s), n.parent = 0, n.material = 0, n.lod_out = 500;
        for (int j = 0; j <= 100; ++j)
            for (int i = 0; i <= 100; ++i) {
                ac::Kn5::Vertex v{};
                v.pos[0] = i / 100.0f - 0.5f, v.pos[1] = j / 100.0f, v.pos[2] = 1 + 0.1f * float(s) + 0.002f * std::sin(v.pos[0] * 6);
                v.normal[2] = -1;
                n.vertices.push_back(v);
            }
        for (int j = 0; j < 100; ++j)
            for (int i = 0; i < 100; ++i) {
                const gt3r::u16 a = gt3r::u16(j * 101 + i), b = gt3r::u16(a + 1), c = gt3r::u16(a + 101), d = gt3r::u16(a + 102);
                n.indices.insert(n.indices.end(), {a, c, b, b, c, d});
            }
        m.nodes.push_back(n);
    }
    fs::create_directories(folder);
    gt3r::write_host_file((folder / "car.kn5").string(), ac::write_kn5(m));
}

size_t triangles(const ac::Kn5& m) {
    size_t n = 0;
    for (const ac::Kn5::Node& node : m.nodes) n += node.indices.size() / 3;
    return n;
}

} // namespace

TEST(car_lods_built_where_a_car_lacks_them) {
    const fs::path dir = gt3r::test::temp_dir("car-lods");
    const std::string heavy = (dir / "heavy").string(), small = (dir / "small").string(), model = heavy + "/car.kn5";
    write_car(heavy, 18), write_car(small, 1); // 360,000 triangles; 20,000
    app::OtherCarsOptions o;
    o.nearest_level = 1, o.detail = 0.5f; // (the Quest's)
    const std::atomic<bool> go{false}, stop{true};
    const auto quiet = [](float) {};
    app::LodsWanted w = app::lods_wanted(heavy, o);
    CHECK(w.main && w.levels);
    CHECK(!app::lods_wanted(small, o).main && app::lods_wanted(small, o).levels);
    CHECK(!app::light_model(model));
    // Stopped: nothing left behind.
    bool stopped = false;
    try {
        app::build_lods(heavy, o, quiet, stop);
    } catch (const openac::stream::PackStopped&) {
        stopped = true;
    }
    CHECK(stopped && app::lods_wanted(heavy, o).main);
    // Built: under the most, its nodes as they were; then nothing is wanted.
    float last = 0;
    bool rises = true;
    const app::LodsBuilt b = app::build_lods(heavy, o, [&](float s) { rises = rises && s >= last && s <= 1, last = s; }, go);
    CHECK(b.before == 360'000 && b.after > 0 && b.after <= app::kMostTriangles && b.levels == 3 && rises && last == 1);
    const auto light = app::light_model(model);
    CHECK(light && light->nodes.size() == 19 && light->nodes[18].name == "sheet17" && triangles(*light) == b.after);
    CHECK(!app::lods_wanted(heavy, o).any());
    CHECK(app::build_lods(heavy, o, quiet, go).levels == 0);
    // The made models are not taken for the car's own; the levels are those a drive reads.
    int kept = 0;
    CHECK(triangles(app::made_level(model, *light, 7.5f, o.made_levels, kept)) > 0 && kept == 1);
    // Another model in its place: made again.
    write_car(heavy, 19);
    CHECK(!app::light_model(model) && app::lods_wanted(heavy, o).main);
    // A light car has only its lower levels made.
    const app::LodsBuilt s = app::build_lods(small, o, quiet, go);
    CHECK(s.before == 0 && s.levels == 3 && !app::light_model(small + "/car.kn5") && !app::lods_wanted(small, o).any());
}

TEST(car_shadow_mesh_of_its_opaque_meshes) {
    namespace scene = gt3r::scene;
    namespace render = openac::render;
    // A flat sheet of 20 x 20 quads two units across, each quad's vertices its own; its transform doubles it and lifts it.
    const auto sheet = [](gt3r::u32 flags) {
        scene::Mesh m;
        m.transform = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 5, 0, 1};
        for (int j = 0; j < 20; ++j)
            for (int i = 0; i < 20; ++i) {
                const gt3r::u32 v = gt3r::u32(m.vertices.size());
                for (int k = 0; k < 4; ++k) {
                    scene::Vertex x{};
                    x.pos[0] = float(i + (k & 1)) / 10 - 1, x.pos[2] = float(j + (k >> 1)) / 10 - 1, x.uv[0] = float(k);
                    m.vertices.push_back(x);
                }
                for (const gt3r::u32 k : {0u, 2u, 1u, 1u, 2u, 3u}) m.indices.push_back(v + k);
            }
        scene::Primitive p;
        p.index_count = gt3r::u32(m.indices.size()), p.flags = flags;
        m.primitives = {p};
        return m;
    };
    scene::Model model;
    model.meshes = {sheet(0), sheet(scene::kAlphaTest), sheet(scene::kAlphaBlend), sheet(0), sheet(0), sheet(0)};
    std::vector<render::MeshSurface> surfaces(6);
    surfaces[3].casts_shadows = false, surfaces[4].lod_out = 10;
    const scene::Mesh m = render::shadow_mesh(model, surfaces, render::kShadowMeshMoves);
    // The first and the last: a few triangles each, still the whole sheets where they stand.
    CHECK(surfaces[0].in_shadow_mesh && !surfaces[1].in_shadow_mesh && !surfaces[2].in_shadow_mesh && !surfaces[3].in_shadow_mesh &&
          !surfaces[4].in_shadow_mesh && surfaces[5].in_shadow_mesh);
    CHECK(m.lod == render::kShadowMeshLod && m.primitives.size() == 1 && m.primitives[0].index_count == m.indices.size());
    CHECK(m.indices.size() >= 2 * 6 && m.indices.size() <= 2 * 6 * 8 && m.vertices.size() < 100);
    double area = 0;
    float up = 5;
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const float *a = m.vertices[m.indices[t]].pos, *b = m.vertices[m.indices[t + 1]].pos, *c = m.vertices[m.indices[t + 2]].pos;
        area += 0.5 * std::fabs((b[0] - a[0]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[0] - a[0]));
        for (const float* v : {a, b, c}) up = std::max(up, v[1]);
    }
    CHECK(std::fabs(area - 2 * 16.0) < 1e-3);
    CHECK(up == 5);
    // None without surfaces, nor with nothing opaque.
    std::vector<render::MeshSurface> none;
    CHECK(render::shadow_mesh(model, none, 0.003f).indices.empty());
}

TEST(other_cars_levels_nearer_in_a_full_grid) {
    CHECK(app::grid_scale(1, 0.5f) == 1 && app::grid_scale(11, 0.5f) == 1 && app::grid_scale(17, 0.5f) == 0.75f);
    CHECK(app::grid_scale(23, 0.5f) == 0.5f && app::grid_scale(40, 0.5f) == 0.5f && app::grid_scale(23, 1) == 1);
}
