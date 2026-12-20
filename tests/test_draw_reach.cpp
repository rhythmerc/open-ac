// Which of a track's meshes are drawn, by our own rule (render/draw_reach.h).
#include "test_framework.h"

#include "openac/render/draw_reach.h"

#include <cmath>

using namespace openac;
namespace gr = gt3r::render;

namespace {

// A flat mesh `x` by `z` metres about `at`, drawn from `lod_in` to `lod_out`.
void piece(gt3r::scene::Model& m, std::vector<render::MeshSurface>& s, gr::Vec3 at, float x, float z, float lod_in, float lod_out) {
    gt3r::scene::Mesh mesh;
    mesh.transform[12] = at.x, mesh.transform[13] = at.y, mesh.transform[14] = at.z;
    for (int k = 0; k < 4; ++k) {
        gt3r::scene::Vertex v{};
        v.pos[0] = (k & 1 ? x : -x) * 0.5f, v.pos[2] = (k & 2 ? z : -z) * 0.5f;
        mesh.vertices.push_back(v);
    }
    m.meshes.push_back(mesh);
    render::MeshSurface surface;
    surface.lod_in = lod_in, surface.lod_out = surface.lod_file = lod_out;
    s.push_back(surface);
}

bool drawn(const gt3r::scene::Model& m, const std::vector<render::MeshSurface>& s, size_t i, gr::Vec3 eye, render::ReachRule rule = {1.2f, true},
           float slack = 0) {
    return render::in_reach(rule, gr::Mat4::from(m.meshes[i].transform), {0, 0, 0}, &s[i], eye, slack);
}

} // namespace

TEST(draw_reach_by_nearest_point) {
    gt3r::scene::Model m;
    std::vector<render::MeshSurface> s;
    piece(m, s, {1000, 0, 0}, 1500, 10, 0, 750); // the road under the car, its middle 740 m ahead
    piece(m, s, {0, 0, 300}, 4, 4, 0, 400);      // a hut
    piece(m, s, {0, 0, 0}, 9000, 9000, 0, 0);    // always drawn
    CHECK(render::measure_reach({{&m, &s, {0, 0, 0}}}) == 2);
    const gr::Vec3 car{260, 1, 0};
    CHECK(!drawn(m, s, 0, car, {1.2f, false}) && drawn(m, s, 0, car)); // (AC's at a headset's FOV, ours)
    CHECK(drawn(m, s, 0, {250 - 520, 0, 0}) && !drawn(m, s, 0, {250 - 530, 0, 0})); // 0.7 of 750 m from its near end
    CHECK(drawn(m, s, 1, {0, 0, 300 - 2 - 279}) && !drawn(m, s, 1, {0, 0, 300 - 2 - 281}) && drawn(m, s, 1, {0, 0, 300 - 2 - 281}, {1.2f, true}, 5));
    CHECK(drawn(m, s, 2, {50000, 0, 0}));
    // What was not measured (a car's, a pack's piece) keeps AC's.
    std::vector<render::MeshSurface> other = s;
    other[0].measured = false;
    CHECK(!drawn(m, other, 0, car));
}

TEST(draw_reach_stand_ins_swap_without_a_gap) {
    // A rail's piece near, and a plainer one far for it and the next, 15 m longer, in another model placed elsewhere.
    gt3r::scene::Model m, far;
    std::vector<render::MeshSurface> s, fs;
    piece(m, s, {0, 0, 0}, 4, 60, 0, 150);
    piece(far, fs, {0, 0, 5}, 4, 75, 145, 800);
    piece(m, s, {400, 0, 0}, 4, 60, 0, 150); // one with none
    CHECK(render::measure_reach({{&m, &s, {10, 0, 0}}, {&far, &fs, {10, 0, 0}}}) == 2);
    CHECK(s[0].reach == 0 && s[1].reach > 0 && fs[0].reach > 0);
    for (float z = 0; z < 600; z += 1) {
        const gr::Vec3 eye{3, 1, z};
        CHECK(drawn(m, s, 0, eye) || drawn(far, fs, 0, eye));
        CHECK(!(drawn(m, s, 0, eye) && drawn(far, fs, 0, eye)) || (z > 140 && z < 160)); // both only about the swap
    }
}

TEST(draw_reach_box_of_a_turned_mesh) {
    const float half[3] = {50, 1, 2};
    const gr::Mat4 m = gr::translate({10, 0, 20}) * gr::rotate_y(3.14159265f / 2); // its long side along z
    CHECK(std::fabs(render::box_distance(m, {0, 0, 0}, half, {10, 0, 100}) - 30) < 1e-3f);
    CHECK(std::fabs(render::box_distance(m, {0, 0, 0}, half, {22, 0, 40}) - 10) < 1e-3f);
    CHECK(render::box_distance(m, {0, 0, 0}, half, {11, 0.5f, 60}) == 0);
}
