#pragma once
// The eyes' exposure (docs/LIGHTING.md "Exposure"; Look::exposure, in linear light): how many stops brighter or darker the
// eyes' picture is drawn, following how bright the world ahead of the car is. Metered from the reflection map, which has
// the world about the car without the car itself (a dark cabin does not count), in a window about the way the car points
// or the head looks; or from what the eyes see, the cabin too. By day and by night each with its own curve, aim and limits,
// blended as the one turns into the other.

#include <vector>

#include "render/math3d.h"

namespace openac::light {

struct ExposureTuning {
    float strength = 0.5f;           // the share of the way to `target` it goes (0: none; 1: every place as bright)
    float target = -1.8f;            // the light ahead drawn as it is: the base-2 logarithm of its mean (1: the display's white)
    float darkest = 1, lightest = 1.75f; // the most stops down and up
    float window = 25;               // the window's reach about the way ahead, degrees (its weight a third there)
    float seconds = 1.2f;            // about how long it takes to follow (two thirds of the way); half that to a brighter place
    bool by_head = true;            // the window about the way the head looks, not the way the car points
    bool by_eyes = false;            // met in the eyes' own picture, the cabin and all, about the way the head looks (not the reflection map)
    // How the brightest is bent short of white (render/shaders/expose.glsl): from 0.6 up, white at 4; the same with what was
    // white held white; or a film-like curve over the whole picture, ACES's or AgX's; or ACES's without its toe, which would take the
    // night's dark to black (AcesNight). Set: the player's Tonemapping's (toned()); None: what is past white cut off.
    enum class Curve { Set = -2, None = -1, Soft = 0, White, Aces, Agx, AcesNight };
    static constexpr const char* kCurveNames[] = {"soft", "white", "aces", "agx", "aces-night"};
    static constexpr int kCurves = 5;
    Curve curve = Curve::Set;
    float punch = 1; // AgX's contrast and saturation, 0 .. 2 by 0.2: 0 its own, 1 its "Punchy" look, more past it
    float hue = 0.8f; // ACES's, by day and night: how far a bright colour keeps its hue (0: as ACES has it, reds going orange; 1: all of it)
    // How far ACES's toe, which takes the dark to black, is let up where there is dark ahead (0: never; 1: as below). By the
    // darker half of what is ahead (Exposure::shade_stops), whole from kShaded stops: a forest's or a shaded hill's dark is seen
    // into. And further, up to kFurther times that, as the picture itself is brightened less than kShaded: a road into the sun has
    // a bright sky ahead, and the woods beside it at their darkest.
    float shade = 1;
    static constexpr float kShaded = 0.8f, kFurther = 3, kFurtherBy = 4.5f; // (kFurtherBy: a stop less)
    float toe_let_up(float stops, float shade_stops) const; // 0 .. kFurther
    // By night (Look::night_exposure, and the curve with it or without): the night's levels are its look, so it is drawn
    // even where they are met alone, a lit place a little darker, and nothing much brighter; slower, for lamps going by.
    struct Night {
        float strength = 0.25f, target = -8.5f; // (even at an unlit circuit, the headlamps on, met in the map)
        float darkest = 1, lightest = 0.5f;
        float seconds = 2.5f;
        Curve curve = Curve::Set;
        bool operator==(const Night&) const = default;
    } night;
    // This with the curves not chosen by hand the player's Tonemapping's (Look::filmic): Filmic ACES's, by night without its toe;
    // Neutral the white held, which by night, nothing brightened, leaves the light as it is.
    ExposureTuning toned(bool filmic) const;
    // The curve as expose.glsl takes it, `far` (0 .. 1) of the way from the light as it is.
    static float shader_curve(Curve curve, float punch, float far);
    // The same at the night's share of the light, `at_night` (0: day .. 1): the day's (if `by_day`) going to the night's,
    // each by way of the light as it is where they are not the same (but ACES's toe goes as the night comes).
    float shader_curve_at(float at_night, bool by_day) const;
    // The curves the shader needs (expose.glsl kCurves), of one toned(): 1 << each, 32 ACES without its toe (with ACES's 4).
    // By day the day's alone (each curve a shader can bend costs it on every pixel); from the first of the dusk the night's
    // with it. `by_day` as shader_curve_at's: without the day's, the night's set all day.
    int curves_at(float at_night, bool by_day) const;
    bool operator==(const ExposureTuning&) const = default;
};

// How bright the world is about the way `ahead`: the mean of the light's base-2 logarithm over a cube map's texels (`side`
// x `side` each of +x -x +y -y +z -z, rows from the top as the GPU has them; linear light), by the window's weight.
// The very dark counts as `black`: a tunnel's mouth does not decide by day (kBlack), and by night the lit and the unlit still differ.
inline constexpr float kBlack = 0.0005f, kNightBlack = 0.00003f;
// `shade`, when given: the same of the window's darker half alone.
float metered(const std::vector<gt3r::render::Vec3>& texels, int side, const gt3r::render::Vec3& ahead, float window, float black = kBlack,
              float* shade = nullptr);

// The same of a picture one eye saw: `side` x `side` texels, rows from the top, linear light as shown (after unexposed), seen
// from `eye` through `world_from_clip`; the window about `ahead`, the way the head looks.
float metered_eye(const std::vector<gt3r::render::Vec3>& texels, int side, const gt3r::render::Mat4& world_from_clip,
                  const gt3r::render::Vec3& eye, const gt3r::render::Vec3& ahead, float window, float black = kBlack, float* shade = nullptr);
// The light that render/shaders/expose.glsl's exposed(light, gain, curve) shows as `shown`: so that the eyes' picture tells
// the world's light and not the exposure's own. What the curve cut off at white is met as the least that would be.
gt3r::render::Vec3 unexposed(const gt3r::render::Vec3& shown, float gain, float curve, float toe = 0);

class Exposure {
public:
    void meter(float log2_light, float log2_shade) { light_ = log2_light, shade_ = log2_shade, met_ = true; }
    // Follows the last light met, `seconds` on; the first at once. `by_day`, `by_night`: how much each counts (0: off, or
    // not its time; the two at most 1 together).
    void step(double seconds, const ExposureTuning& tuning, float by_day = 1, float by_night = 0);
    float stops() const { return stops_; }
    // The day's stops were all as dark as the darker half of what is ahead (ExposureTuning::toe_let_up).
    float shade_stops() const { return shade_stops_; }
    float light() const { return light_; } // the last met
    float shade() const { return shade_; }
    bool met() const { return met_; }

private:
    float light_ = 0, shade_ = 0, stops_ = 0, shade_stops_ = 0;
    bool met_ = false, begun_ = false;
};

} // namespace openac::light
