#pragma once
// A car's ambient shadows: pictures of the shade it casts on the ground whatever the light, which Assetto Corsa draws
// under each car (docs/formats/assetto_corsa.md "Ambient shadows"). body_shadow.png is under the body, its half sides
// data/ambient_shadows.ini's [SETTINGS] WIDTH and LENGTH (m); tyre_0_shadow.png to tyre_3_shadow.png (LF, RF, LR,
// RR) under each wheel, 0.3 m each way from its middle, turned with it. A picture's red is the shade's strength.
#include "openac/base/types.h"
#include "render/math3d.h"
#include "scene/model.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace openac::ac {

struct AmbientShadows {
    // One mesh per picture found, flat at y 0 in the car's frame (the body's around its middle, each tyre's around 0,
    // placed by tyre_shadow_at): black, its alpha the picture's red, blended.
    gt3r::scene::Model model;
    int body = -1;                           // its mesh; -1: no picture
    std::array<int, 4> tyres{-1, -1, -1, -1}; // LF, RF, LR, RR
    float width = 1, length = 1;             // the body's half sides
    bool empty() const { return model.meshes.empty(); }
};

// From the car's folder; `data` its data files (sim::car_data_files), for ambient_shadows.ini.
AmbientShadows read_ambient_shadows(const std::string& folder, const std::map<std::string, std::string>* data,
                                    std::vector<std::string>& notes);

// Where the ground is under a car, in its frame: the plane y = y0 + ax x + az z through its wheels' contacts (least
// squares), from each wheel's middle (the car's frame, as drawn now) and how far below it the ground is.
struct GroundPlane {
    float y0 = 0, ax = 0, az = 0;
    gt3r::render::Mat4 matrix(float lift) const; // the car's frame's y = 0 onto the plane, `lift` m over it
};
GroundPlane ground_under(const std::array<gt3r::render::Vec3, 4>& middles, const std::array<float, 4>& below);

// The shadows' placements in the car's frame (times the car's placement): lifted a little over the ground against
// the road's own unevenness.
constexpr float kShadowLift = 0.02f;
inline gt3r::render::Mat4 body_shadow_at(const GroundPlane& g) { return g.matrix(kShadowLift); }
gt3r::render::Mat4 tyre_shadow_at(const GroundPlane& g, const gt3r::render::Vec3& middle, float steer);

} // namespace openac::ac
