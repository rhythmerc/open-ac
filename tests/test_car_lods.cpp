// The LODs made for cars that come without what a headset needs (app/car_lod_files.h), kept beside their models. The cars
// are the tests' own small files.

#include "test_framework.h"

#include "car_lod_files.h"

#include "base/file.h"
#include "openac/formats/ac/kn5_write.h"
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
