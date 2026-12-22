#pragma once
// The eyes' exposure (docs/LIGHTING.md "Exposure"; Look::exposure, in linear light): how many stops brighter or darker the
// eyes' picture is drawn, following how bright the world ahead of the car is. Metered from the reflection map, which has
// the world about the car without the car itself (a dark cabin does not count), in a window about the way the car points
// (looking about changes nothing), or by choice the way the head looks.

#include <vector>

#include "render/math3d.h"

namespace openac::light {

struct ExposureTuning {
    float strength = 0.5f;           // the share of the way to `target` it goes (0: none; 1: every place as bright)
    float target = -3.3f;            // the light ahead drawn as it is: the base-2 logarithm of its mean (1: the display's white)
    float darkest = 1, lightest = 1.75f; // the most stops down and up
    float window = 25;               // the window's reach about the way ahead, degrees (its weight a third there)
    float seconds = 1.2f;            // about how long it takes to follow (two thirds of the way); half that to a brighter place
    bool by_head = false;            // the window about the way the head looks, not the way the car points
    bool by_eyes = false;            // met in the eyes' own picture, the cabin and all, about the way the head looks (not the reflection map)
    // How the brightest is bent short of white (render/shaders/expose.glsl): from 0.6 up, white at 4; the same with what was
    // white held white; or a film-like curve over the whole picture, ACES's or AgX's (a trial).
    enum class Curve { Soft, White, Aces, Agx };
    static constexpr const char* kCurveNames[] = {"soft", "white", "aces", "agx"};
    static constexpr int kCurves = 4;
    Curve curve = Curve::Soft;
    float punch = 1; // AgX's contrast and saturation, 0 .. 2 by 0.2: 0 its own, 1 its "Punchy" look, more past it
    // The curve as expose.glsl takes it, `far` (0 .. 1) of the way from the light as it is.
    float shader_curve(float far) const;
    bool operator==(const ExposureTuning&) const = default;
};

// How bright the world is about the way `ahead`: the mean of the light's base-2 logarithm over a cube map's texels (`side`
// x `side` each of +x -x +y -y +z -z, rows from the top as the GPU has them; linear light), by the window's weight.
float metered(const std::vector<gt3r::render::Vec3>& texels, int side, const gt3r::render::Vec3& ahead, float window);

// The same of a picture one eye saw: `side` x `side` texels, rows from the top, linear light as shown (after unexposed), seen
// from `eye` through `world_from_clip`; the window about `ahead`, the way the head looks.
float metered_eye(const std::vector<gt3r::render::Vec3>& texels, int side, const gt3r::render::Mat4& world_from_clip,
                  const gt3r::render::Vec3& eye, const gt3r::render::Vec3& ahead, float window);
// The light that render/shaders/expose.glsl's exposed(light, gain, curve) shows as `shown`: so that the eyes' picture tells
// the world's light and not the exposure's own. What the curve cut off at white is met as the least that would be.
gt3r::render::Vec3 unexposed(const gt3r::render::Vec3& shown, float gain, float curve);

class Exposure {
public:
    void meter(float log2_light) { light_ = log2_light, met_ = true; }
    // Follows the last light met, `seconds` on; the first at once.
    void step(double seconds, const ExposureTuning& tuning);
    float stops() const { return stops_; }
    float light() const { return light_; } // the last met
    bool met() const { return met_; }

private:
    float light_ = 0, stops_ = 0;
    bool met_ = false, begun_ = false;
};

} // namespace openac::light
