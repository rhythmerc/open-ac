#pragma once
// The road felt through the controllers (docs/FEEL.md), each front wheel's on the hand on its side:
// - bumps: how fast the wheel moves up and down against the body, each physics step, its slow part (the body's own
//   pitch and roll, under 10 Hz) taken away; its size, as quickly as the wheel's movement changes (a kerb's ridges are
//   felt one by one);
// - the surface: a texture from the surface's vibration (sim::Surface: a size, and the spacing of what the tire runs
//   over), at the car's speed over that spacing: slow, as pulses; quick, as a tone.

namespace openac::feel {

struct RoadSettings {
    float bumps = 0.5f, surfaces = 0.5f; // strengths 0..1
    float bumps_most = 0.8f;  // the bumps' amplitude at full strength and the largest
    // m/s of the wheel's quick movement for half the most; smaller ones fall away as the square of their size (the
    // road's ripples stay under the felt floor, a kerb's ridges come through).
    float bumps_knee = 0.4f;
    float surfaces_most = 0.5f; // at a surface's vibration gain 1 (as its square root: kerbs set 0.2 are felt)
    float speed_least = 1, speed_full = 4; // m/s: the surface's texture nothing slower, all from here
};

// One physics step as the controllers take it: the front wheels (left, right), what their bumps are made from; and
// the ABS letting a brake go (feel/drivetrain.h: its pulse).
struct WheelStep {
    float travel_speed[2] = {}; // m/s
    bool contact[2] = {};
    bool abs_release = false;
};

// One wheel's bumps from its suspension's speed, a physics step at a time.
class Bumps {
public:
    // The next step's suspension speed (m/s) at `rate` steps a second, and whether the tire touches: the bumps' size
    // after it (m/s of quick movement).
    float step(double travel_speed, bool contact, double rate);
    float size() const { return size_; }

private:
    double x1_ = 0, x2_ = 0, y1_ = 0, y2_ = 0; // the 10 Hz high-pass's
    double envelope_ = 0;
    float size_ = 0;
};

// The bumps' amplitude for a size, at the settings' strength: most × size² / (size² + knee²).
float bumps_amplitude(float size, const RoadSettings& s);

// A surface's texture at the car's `speed` (m/s): its amplitude and its pace (Hz: pulses up to kPulsesUpTo a second,
// a tone above).
struct SurfaceFeel {
    static constexpr float kPulsesUpTo = 50;
    float amplitude = 0, hz = 0;
};
SurfaceFeel surface_feel(float gain, float length, double speed, const RoadSettings& s);

} // namespace openac::feel
