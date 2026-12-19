// The track's shade (light/track_shade.h): what places see of the sky and of the sunlit ground, in small made scenes.
#include "openac/light/cabin.h"
#include "openac/light/look.h"
#include "openac/light/track_shade.h"
#include "test_framework.h"

#include <cmath>

using namespace openac;
using gt3r::render::Vec3;
namespace scene = gt3r::scene;

namespace {

// A rectangle from `o` along a and b (its front along a x b), cut in pieces of no more than 4 m.
void add_quad(scene::Model& m, Vec3 o, Vec3 a, Vec3 b, gt3r::u32 flags = 0) {
    const auto length = [](Vec3 v) { return std::sqrt(gt3r::render::dot(v, v)); };
    const int na = std::max(1, int(std::ceil(length(a) / 4))), nb = std::max(1, int(std::ceil(length(b) / 4)));
    Vec3 n = gt3r::render::cross(a, b);
    n = n * (1 / length(n));
    scene::Mesh mesh;
    for (int j = 0; j <= nb; ++j)
        for (int i = 0; i <= na; ++i) {
            const Vec3 p = o + a * (float(i) / float(na)) + b * (float(j) / float(nb));
            scene::Vertex v;
            v.pos[0] = p.x, v.pos[1] = p.y, v.pos[2] = p.z, v.normal[0] = n.x, v.normal[1] = n.y, v.normal[2] = n.z;
            mesh.vertices.push_back(v);
        }
    for (int j = 0; j < nb; ++j)
        for (int i = 0; i < na; ++i) {
            const gt3r::u32 q = gt3r::u32(j * (na + 1) + i), w = gt3r::u32(na + 1);
            for (const gt3r::u32 k : {q, q + 1, q + w, q + 1, q + w + 1, q + w}) mesh.indices.push_back(k);
        }
    scene::Primitive p;
    p.index_count = gt3r::u32(mesh.indices.size()), p.flags = flags;
    mesh.primitives.push_back(p);
    m.meshes.push_back(std::move(mesh));
}

scene::Model ground() {
    scene::Model m;
    add_quad(m, {-150, 0.3f, -150}, {0, 0, 300}, {300, 0, 0}); // (up)
    return m;
}

light::TrackShade shade_of(const scene::Model& m) {
    light::TrackShade s;
    s.add(m, {0, 0, 0});
    s.finish();
    return s;
}

constexpr Vec3 kUp{0, 1, 0};

} // namespace

TEST(track_shade_in_the_open) {
    const light::TrackShade s = shade_of(ground());
    const auto flat = s.seen({0, 0.3f, 0}, kUp);
    CHECK(flat.sky > 0.99f && flat.ground < 0.01f);
    // A wall sees half of the ground and all the sky it can; what faces down, the ground alone.
    const auto wall = s.seen({0, 3, 0}, {1, 0, 0});
    CHECK(wall.sky > 0.95f && std::fabs(wall.ground - 0.5f) < 0.08f);
    CHECK(s.seen({0, 6, 0}, {0, -1, 0}).ground > 0.95f);
    // Nothing gathered: the open.
    CHECK(light::TrackShade{}.seen({0, 0, 0}, kUp) == (light::TrackShade::Seen{1, 0}));
}

TEST(track_shade_in_a_tunnel) {
    scene::Model m = ground();
    // 100 m of it along z, 12 m wide, 6 high.
    add_quad(m, {-6, 0, -50}, {0, 6, 0}, {0, 0, 100});  // its left wall (facing +x)
    add_quad(m, {6, 0, -50}, {0, 0, 100}, {0, 6, 0});   // its right
    add_quad(m, {-6, 6.4f, -50}, {12, 0, 0}, {0, 0, 100}); // its ceiling (facing down)
    add_quad(m, {-6, 7.4f, -50}, {0, 0, 100}, {12, 0, 0}); // the earth over it (up)
    const light::TrackShade s = shade_of(m);
    const auto deep = s.seen({0, 0.3f, 0}, kUp), mouth = s.seen({0, 0.3f, 49}, kUp), out = s.seen({0, 0.3f, 90}, kUp);
    CHECK(deep.sky < 0.05f && deep.ground < 0.1f);
    CHECK(mouth.sky > 0.2f && mouth.sky < 0.8f && out.sky > 0.97f);
    CHECK(s.seen({0, 7.4f, 0}, kUp).sky > 0.97f); // (on top)
}

TEST(track_shade_of_leaves_and_buried_walls) {
    scene::Model m = ground();
    add_quad(m, {-20, 8.5f, -20}, {0, 0, 40}, {40, 0, 0}, scene::kAlphaTest); // one layer of leaves
    add_quad(m, {60, 8.5f, -20}, {0, 0, 40}, {40, 0, 0}, scene::kAlphaBlend); // glass hides nothing
    const light::TrackShade s = shade_of(m);
    const float under = s.seen({0, 0.3f, 0}, kUp).sky;
    CHECK(under > 0.15f && under < 0.6f); // (half straight up, less the more the way to the sky slants)
    CHECK(s.seen({80, 0.3f, 0}, kUp).sky > 0.9f);
    // Leaves throw back less than a wall there would.
    scene::Model wall = ground(), hedge = ground();
    add_quad(wall, {3.2f, 0, -20}, {0, 0, 40}, {0, 6, 0}), add_quad(hedge, {3.2f, 0, -20}, {0, 0, 40}, {0, 6, 0}, scene::kAlphaTest);
    CHECK(shade_of(hedge).seen({0, 0.3f, 0}, kUp).ground < 0.5f * shade_of(wall).seen({0, 0.3f, 0}, kUp).ground);
    // A wall's foot 4 m down in the earth is lit as the wall at the ground.
    const auto foot = s.seen({-80, -3.7f, 0}, {1, 0, 0}), above = s.seen({-80, 0.8f, 0}, {1, 0, 0});
    CHECK(std::fabs(foot.sky - above.sky) < 0.1f && std::fabs(foot.ground - above.ground) < 0.15f);
}

TEST(track_shade_painted) {
    scene::Model m = ground();
    for (scene::Vertex& v : m.meshes[0].vertices) v.pos[0] -= 1000;
    light::TrackShade s;
    CHECK(s.paint(m, {1000, 0, 0}) == 0 && m.meshes[0].vertices[0].color == 0xffffffffu);
    s.add(m, {1000, 0, 0});
    s.finish();
    CHECK(s.paint(m, {1000, 0, 0}, 3) == m.meshes[0].vertices.size());
    // In the open, over nothing: as left white.
    const scene::Vertex& v = m.meshes[0].vertices[m.meshes[0].vertices.size() / 2];
    CHECK((v.color & 0xff) > 250 && (v.color >> 8 & 0xff) > 250 && v.color >> 16 == 0xffff);
}

TEST(track_shade_ground_light) {
    render::Lighting l;
    l.sun = {0, 1, 0}, l.sun_color = {1, 0.9f, 0.8f}, l.sun_strength = 2, l.ambient = {0.1f, 0.1f, 0.2f};
    CHECK(light::ground_light(l, 0.2f).x == 0); // (linear light alone)
    l.linear = true;
    const Vec3 noon = light::ground_light(l, 0.2f);
    CHECK(std::fabs(noon.x - 0.2f * 1.6f) < 1e-3f && noon.x > noon.y);
    l.sun = {1, 0.1f, 0};
    CHECK(light::ground_light(l, 0.2f).x < noon.x);
    CHECK(render::Lighting{}.shade_depth == 0 && !light::Look::vanilla().track_shade && !light::Look::enhanced().track_shade);
}
