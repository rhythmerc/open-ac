// Temporal antialiasing's jitter and the sky's reprojection (render/temporal.h).
#include "test_framework.h"

#include "openac/render/forward.h"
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

TEST(frame_size_below_one_is_enlarged_again_by_temporal_antialiasing) {
    const render::FrameSize half = render::frame_size(1680, 1760, 0.5f, true, 8192, 8192);
    CHECK(half.w == 840 && half.h == 880 && half.shown_w == 1680 && half.shown_h == 1760 && half.enlarged());
    const render::FrameSize without = render::frame_size(1680, 1760, 0.5f, false, 8192, 8192);
    CHECK(without.w == 840 && without.h == 880 && without.shown_w == 840 && without.shown_h == 880);
}

TEST(frame_size_of_one_and_above_is_shown_as_drawn) {
    for (const bool temporal : {false, true}) {
        const render::FrameSize one = render::frame_size(1681, 1763, 1.0f, temporal, 8192, 8192); // (odd sizes as they are)
        CHECK(one.w == 1681 && one.h == 1763 && !one.enlarged());
        const render::FrameSize more = render::frame_size(1680, 1760, 1.5f, temporal, 8192, 8192);
        CHECK(more.w == 2520 && more.h == 2640 && !more.enlarged());
        const render::FrameSize most = render::frame_size(1680, 1760, 1.5f, temporal, 4096, 2200); // the shape kept
        CHECK(most.w == 2100 && most.h == 2200 && !most.enlarged());
    }
}

TEST(a_part_of_a_frame_keeps_its_shape_and_even_sides) {
    const render::FrameSize whole{2016, 2112, 2016, 2112};
    CHECK(render::part_of(whole, 1.0f) == whole);
    const render::FrameSize part = render::part_of(whole, 1.0f / 1.2f);
    CHECK(part.w == 1680 && part.h == 1760 && !part.enlarged());
    const render::FrameSize enlarged = render::part_of({1008, 1056, 2016, 2112}, 0.5f);
    CHECK(enlarged.w == 504 && enlarged.h == 528 && enlarged.shown_w == 1008 && enlarged.shown_h == 1056);
    // Upscaled: what is drawn alone, what is shown kept whole.
    const render::FrameSize upscaled = render::part_of(whole, 1.0f / 1.2f, true);
    CHECK(upscaled.w == 1680 && upscaled.h == 1760 && upscaled.shown_w == 2016 && upscaled.shown_h == 2112 && upscaled.enlarged());
    CHECK(render::part_of(whole, 1.0f, true) == whole);
    const render::FrameSize both = render::part_of({1008, 1056, 2016, 2112}, 0.5f, true);
    CHECK(both.w == 504 && both.h == 528 && both.shown_w == 2016 && both.shown_h == 2112);
}

TEST(an_enlarged_frame_reads_its_pictures_sharper_and_jitters_over_more_places) {
    CHECK(render::enlarged_bias(0, 1680, 1680) == 0 && render::enlarged_bias(-0.5f, 1680, 1680) == -0.5f);
    CHECK(render::enlarged_bias(0, 1344, 1680) == -1); // 0.8
    CHECK(std::fabs(render::enlarged_bias(0, 420, 1680) + 2.4f) < 1e-5f); // a quarter
    CHECK(render::temporal_places(1680, 1680) == 8 && render::temporal_places(1344, 1680) == 16);
    CHECK(render::temporal_places(840, 1680) == 32 && render::temporal_places(420, 1680) == 128);
}

TEST(temporal_sharpening_grows_with_the_enlargement) {
    // None at the frame's own size (there it reads worse), half of it at 1.25 times a side, all of it from 1.5.
    CHECK(render::sharpen_strength(1, 1680, 1680) == 0 && render::sharpen_strength(1, 1680, 1344) == 0);
    CHECK(std::fabs(render::sharpen_strength(1, 1344, 1680) - 0.5f) < 1e-5f);
    CHECK(std::fabs(render::sharpen_strength(0.6f, 1120, 1680) - 0.6f) < 1e-5f);
    CHECK(std::fabs(render::sharpen_strength(0.6f, 840, 1680) - 0.6f) < 1e-5f);
    CHECK(render::sharpen_strength(0, 840, 1680) == 0 && render::sharpen_strength(3, 840, 1680) == 1);
    // Fixed: as strong at every size, drawn whole too.
    CHECK(render::sharpen_strength(0.4f, 1680, 1680, false) == 0.4f && render::sharpen_strength(0.4f, 840, 1680, false) == 0.4f);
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

// How far space warp's steady edges look for what may reach over a texel (render/forward.h carried_spread) bounds how
// much the motions of any two things carried with the car differ, as the head turns and moves in it.
TEST(carried_spread_bounds) {
    const int w = 420, h = 440;
    const float near_plane = 0.05f, nearest = near_plane / 0.2f, reach = 9;
    const gr::Mat4 proj = gr::frustum(-1.2f, 0.9f, -1.1f, 1.0f, near_plane, 20000.0f);
    const auto held = [&](const gr::Mat4& head) { return proj * head * gr::inverse(proj); }; // head: this frame's eye -> the last's
    CHECK(render::carried_spread(held(gr::Mat4{}), w, h, reach, nearest) < 0.06f); // (only its margin)
    for (const gr::Mat4& head : {gr::rotate_y(0.03f), gr::translate({0.004f, 0.002f, -0.006f}),
                                 gr::translate({-0.002f, 0.0f, 0.02f}) * gr::rotate_y(-0.05f) * gr::rotate_x(0.02f)}) {
        const gr::Mat4 m = held(head);
        const float bound = render::carried_spread(m, w, h, reach, nearest);
        const auto motion = [&](float x, float y, float d) {
            float c[4];
            for (int r = 0; r < 4; ++r) c[r] = m.at(r, 0) * x + m.at(r, 1) * y + m.at(r, 2) * d + m.at(r, 3);
            return std::pair{(x - c[0] / c[3]) * float(w) / 2, (y - c[1] / c[3]) * float(h) / 2};
        };
        float most = 0;
        unsigned seed = 1;
        const auto random = [&] { return float((seed = seed * 1664525u + 1013904223u) >> 8) / float(1 << 24); };
        for (int n = 0; n < 40000; ++n) {
            const float x = random() * 2 - 1, y = random() * 2 - 1;
            const auto a = motion(x, y, random() * nearest);
            const auto b = motion(x + (random() * 2 - 1) * reach * 2 / w, y + (random() * 2 - 1) * reach * 2 / h, random() * nearest);
            most = std::max(most, std::hypot(a.first - b.first, a.second - b.second));
        }
        CHECK(most <= bound && most > bound * 0.5f);
    }
    // Where a point of the picture was behind the last eyes there is none: everything is looked at.
    CHECK(render::carried_spread(held(gr::rotate_y(3.1f)), w, h, reach, nearest) > 1000);
}
