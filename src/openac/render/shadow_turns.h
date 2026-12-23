#pragma once
// When the track's shadow maps are drawn again (ForwardRenderer::draw_shadows): each cascade holds the sun's direction and
// the place it was drawn for, its whole basis, so it stays right for what it shows while the sun (or the moon) moves on.
// A map is a step (a quarter of its reach) wider than its reach on every side. It is due again when the eyes have gone most
// of a step from its middle, when the sun has turned past its tolerance, or when the track changed within its reach. Its
// middle is put ahead of the eyes, the way they went since the last: they go through it to its far side, 1.7 steps on, and not
// from a grid's cell to the next in each of three directions (near the car at 120 km/h some 6 a second, where that was 11 to
// 19). One a frame at most, in turn, once each has been drawn: a clock running fast costs what a still one does.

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

    // In steps: how far ahead of the eyes a map's middle is put, and how far from it they go before it is drawn again (the
    // rest of the step for the frame or two it may wait for its turn).
    static constexpr float kLead = 0.8f, kLeave = 0.9f;

    struct Cascade {
        bool drawn = false, stale = false;
        bool led = false;         // put ahead of the eyes; else the middle of the step's grid's cell they are in
        gr::Vec3 right, up, sun;
        float middle[3] = {};     // along right, up and sun, metres
        gr::Vec3 eye{0, 0, 0}, way{0, 0, 0}; // where the eyes were, and the way they went (zero: not known)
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
                const bool left = away(c, eye) > kLeave * step;
                if (!c.stale && gr::length(l - c.sun) <= kTurn[i] && !left) continue;
                // (The way anew where they left it, however short: turned about, they leave by the near side at once. For the
                // sun alone the way they had, unless they have gone far enough to tell. Farther than any drive: put there.)
                const gr::Vec3 gone = eye - c.eye;
                const float far = gr::length(gone);
                if (far > 4 * step) c.way = {0, 0, 0};
                else if (far > 0 && (left || far > 0.25f * step)) c.way = gone * (1 / far);
            } else {
                c.way = {0, 0, 0};
            }
            c.drawn = true, c.stale = false, c.sun = l, c.eye = eye;
            c.right = gr::normalize(gr::cross(std::fabs(l.y) > 0.99f ? gr::Vec3{0, 0, 1} : gr::Vec3{0, 1, 0}, l));
            c.up = gr::cross(l, c.right);
            place(c, step);
            next_ = (i + 1) % count;
            out |= 1u << i;
        }
        return out;
    }

private:
    // The farthest along any of a map's directions the eyes are from its middle.
    static float away(const Cascade& c, const gr::Vec3& eye) {
        const gr::Vec3 axes[3] = {c.right, c.up, c.sun};
        float most = 0;
        for (int k = 0; k < 3; ++k) most = std::max(most, std::fabs(gr::dot(eye, axes[k]) - c.middle[k]));
        return most;
    }
    static void place(Cascade& c, float step) {
        const gr::Vec3 axes[3] = {c.right, c.up, c.sun};
        c.led = gr::length(c.way) > 0.5f;
        for (int k = 0; k < 3; ++k)
            c.middle[k] = c.led ? gr::dot(c.eye + c.way * (kLead * step), axes[k]) : (std::floor(gr::dot(c.eye, axes[k]) / step) + 0.5f) * step;
    }
    Cascade cascades_[kMost];
    int next_ = 0;
};

} // namespace openac::render
