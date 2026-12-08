// Temporal antialiasing's jitter and the sky's reprojection (render/temporal.h).
#include "test_framework.h"

#include "openac/render/temporal.h"

#include <cmath>
#include <set>
#include <utility>

using namespace openac;
namespace gr = gt3r::render;

namespace {

// Where a point (w 1), or a direction (w 0), is on the screen, -1..1.
std::pair<float, float> on_screen(const gr::Mat4& m, const gr::Vec3& p, float w) {
    float c[4];
    for (int r = 0; r < 4; ++r) c[r] = m.at(r, 0) * p.x + m.at(r, 1) * p.y + m.at(r, 2) * p.z + m.at(r, 3) * w;
    return {c[0] / c[3], c[1] / c[3]};
}

} // namespace

TEST(temporal_jitter_of_an_enlarged_frame_has_sixteen_places) {
    // One in each sixteenth across, all within the pixel, then the same again.
    bool across[16] = {};
    for (unsigned n = 0; n < 16; ++n) {
        float x = 0, y = 0, again_x = 0, again_y = 0;
        render::temporal_jitter(n, x, y, 16);
        CHECK(x >= -0.5f && x < 0.5f && y >= -0.5f && y < 0.5f);
        across[int((x + 0.5f) * 16)] = true;
        render::temporal_jitter(n + 16, again_x, again_y, 16);
        CHECK(again_x == x && again_y == y);
    }
    for (const bool filled : across) CHECK(filled);
}

TEST(temporal_jitter_covers_the_pixel_evenly) {
    std::set<std::pair<float, float>> places;
    float sx = 0, sy = 0;
    int quarter[4] = {};
    for (unsigned n = 0; n < 8; ++n) {
        float x = 0, y = 0;
        render::temporal_jitter(n, x, y);
        CHECK(x >= -0.5f && x < 0.5f && y >= -0.5f && y < 0.5f);
        places.insert({x, y});
        sx += x, sy += y;
        ++quarter[(x >= 0) + 2 * (y >= 0)];
        float again_x = 0, again_y = 0;
        render::temporal_jitter(n + 8, again_x, again_y);
        CHECK(again_x == x && again_y == y);
    }
    CHECK(places.size() == size_t(8));
    CHECK(std::fabs(sx / 8) < 0.1f && std::fabs(sy / 8) < 0.1f); // (the picture as a whole stays where it is)
    for (int q : quarter) CHECK(q >= 1);
}

TEST(temporal_far_reprojection_follows_the_turn_not_the_travel) {
    const gr::Mat4 proj = gr::perspective(1.2f, 1.5f, 0.1f, 5000.0f);
    const gr::Vec3 eye{1200, 40, -900}, last_eye{1198, 40.1f, -899};
    const gr::Mat4 now = proj * gr::look_at(eye, {eye.x + 10, eye.y + 1, eye.z + 2}, {0, 1, 0});
    const gr::Mat4 last = proj * gr::look_at(last_eye, {last_eye.x + 10, last_eye.y + 0.8f, last_eye.z + 2.4f}, {0, 1, 0});
    const gr::Mat4 far = render::far_reprojection(now, eye, last, last_eye);
    const gr::Vec3 ahead{10, 2, 3};
    const auto at = on_screen(now, ahead, 0), was = on_screen(last, ahead, 0);
    for (float depth : {0.0f, 0.3f, 1.0f}) {
        const auto got = on_screen(far, {at.first, at.second, depth}, 1);
        CHECK(std::fabs(got.first - was.first) < 1e-3f && std::fabs(got.second - was.second) < 1e-3f);
    }
    // The eyes' travel alone moves nothing that far.
    const gr::Mat4 moved = proj * gr::look_at(last_eye, {last_eye.x + 10, last_eye.y + 1, last_eye.z + 2}, {0, 1, 0});
    const auto still = on_screen(render::far_reprojection(now, eye, moved, last_eye), {at.first, at.second, 0.5f}, 1);
    CHECK(std::fabs(still.first - at.first) < 1e-3f && std::fabs(still.second - at.second) < 1e-3f);
}
