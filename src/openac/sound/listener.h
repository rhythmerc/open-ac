#pragma once
// Who hears the sounds: the driver's eyes, the headset's head, a camera; and how a sound placed in the world is heard
// from there across the two ears.

#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace openac::sound {

struct Listener {
    gt3r::render::Vec3 position; // world
    gt3r::render::Vec3 right;    // unit: toward the listener's right ear
    gt3r::render::Vec3 forward{0, 0, 0}; // unit: the way the face looks; none (zero): not known
};

// Each ear's gain for a sound from `toward` (a direction from the listener, world, any length): equal-power across the
// ears by the side it is on (its direction against the ears' right), both 1 straight ahead, above or below; and from
// behind (the face's way known) a little quieter, to 0.71 (3 dB) straight behind: the front and back told apart by
// level alone. Ours, as car_sound's panning (docs/SOUND.md "Where it comes from"), the drop behind by ear.
struct EarGains {
    float left = 1, right = 1;
};
inline EarGains ear_gains(const Listener& ear, const gt3r::render::Vec3& toward) {
    const float length = gt3r::render::length(toward);
    if (length < 1e-6f) return {};
    const gt3r::render::Vec3 d = toward * (1 / length);
    const float side = std::clamp(gt3r::render::dot(d, ear.right), -1.0f, 1.0f);
    const float behind = std::max(0.0f, -gt3r::render::dot(d, ear.forward));
    const float a = (side + 1) * 0.78539816f, level = 1.41421356f * (1 - 0.29f * behind);
    return {std::cos(a) * level, std::sin(a) * level};
}

} // namespace openac::sound
