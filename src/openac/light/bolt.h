#pragma once
// A lightning bolt's shape (docs/RAIN.md "Storms"): the channel of a strike to the ground, drawn by the renderer
// (render::BoltLook) while it is lit. A tortuous main channel from the clouds' floor down to the ground, made by
// recursive midpoint displacement (each segment's middle moved aside by a share of its length, level after level: the
// same roughness at every scale, as a channel is), with thinner branches forking downwards off its upper part and
// fading out towards their tips (the stepped leader's, lit by the first return stroke only).
//
// Ours: the method is the textbook fractal one; the numbers chosen by eye against photographs of cloud-to-ground strikes.

#include "render/math3d.h"

#include <cstdint>
#include <vector>

namespace openac::light {

namespace gr = gt3r::render;

struct BoltSegment {
    gr::Vec3 a, b;           // its ends, world (a the upper)
    float light_a = 1, light_b = 1; // its brightness at each, 0..1 (a branch's falls to 0 at its tip)
};

struct Bolt {
    std::vector<BoltSegment> main;     // top to ground, kMainLevels levels: 2^levels segments
    std::vector<BoltSegment> branches; // each branch's in turn, top down
};

constexpr int kMainLevels = 6;       // 64 segments
constexpr int kBranchLevels = 4;     // 16 a branch
constexpr int kMostBranches = 5;     // and up to one fork of 8 off each
constexpr int kMostBoltSegments = (1 << kMainLevels) + kMostBranches * ((1 << kBranchLevels) + (1 << (kBranchLevels - 1)));

// The bolt from `top` (on the clouds' floor) down to `ground`, its shape from `seed` (the same each time).
Bolt make_bolt(const gr::Vec3& top, const gr::Vec3& ground, uint32_t seed);

} // namespace openac::light
