#pragma once
// When the track's shadow maps are drawn again (ForwardRenderer::draw_shadows): each cascade holds the sun's direction and
// the grid cell it was drawn for, its whole basis, so it stays right for what it shows while the sun (or the moon) moves on.
// It is due again when the eyes leave its cell, when the sun has turned past its tolerance, or when the track changed
// within its reach. One a frame at most, in turn, once each has been drawn: a clock running fast costs what a still one does.

#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace openac {
namespace gr = gt3r::render;
}

namespace openac::render {

class ShadowTurns {
public:
    static constexpr int kMost = 3;
    // How far the sun turns before a cascade is drawn again, radians: the shadow of something 20 m up moves 2, 4 and 10 cm
    // (texels of 1.5, 7 and 37 cm).
    static constexpr float kTurn[kMost] = {0.001f, 0.002f, 0.005f};
    // Past this the light has jumped (the clock set by hand, the moon for the sun): all of them at once.
    static constexpr float kJump = 0.05f;

    struct Cascade {
        bool drawn = false, stale = false;
        gr::Vec3 right, up, sun;
        long long cell[3] = {};
    };

    void forget() { for (Cascade& c : cascades_) c = {}; }                            // what they hold is wrong
    void stale(int i) { cascades_[i].stale = true; }                                  // and this still mostly right
    const Cascade& at(int i) const { return cascades_[i]; }

    // The cascades to draw this frame, a bit each, taken as drawn: at() is what to draw them for.
    unsigned due(const gr::Vec3& eye, const gr::Vec3& sun, const float* reach, int count) {
        const gr::Vec3 l = gr::normalize(sun);
        bool all = true;
        for (int i = 0; i < count; ++i) {
            if (cascades_[i].drawn && gr::length(l - cascades_[i].sun) > kJump) cascades_[i].drawn = false;
            all = all && cascades_[i].drawn;
        }
        unsigned out = 0;
        const int first = next_;
        for (int n = 0; n < count; ++n) {
            const int i = (first + n) % count;
            Cascade& c = cascades_[i];
            const float step = reach[i] * 0.25f;
            if (c.drawn) {
                if (all && out) continue;
                long long now[3];
                cell(c, eye, step, now);
                if (!c.stale && gr::length(l - c.sun) <= kTurn[i] && std::equal(now, now + 3, c.cell)) continue;
            }
            c.drawn = true, c.stale = false, c.sun = l;
            c.right = gr::normalize(gr::cross(std::fabs(l.y) > 0.99f ? gr::Vec3{0, 0, 1} : gr::Vec3{0, 1, 0}, l));
            c.up = gr::cross(l, c.right);
            cell(c, eye, step, c.cell);
            next_ = (i + 1) % count;
            out |= 1u << i;
        }
        return out;
    }

private:
    static void cell(const Cascade& c, const gr::Vec3& eye, float step, long long* out) {
        const gr::Vec3 axes[3] = {c.right, c.up, c.sun};
        for (int k = 0; k < 3; ++k) out[k] = (long long)std::floor(gr::dot(eye, axes[k]) / step);
    }
    Cascade cascades_[kMost];
    int next_ = 0;
};

} // namespace openac::render
