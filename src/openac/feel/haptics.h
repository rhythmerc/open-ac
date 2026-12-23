#pragma once
// What the hands feel through the controllers, by how the car is steered (docs/FEEL.md "Profiles"): Motion, both
// grips holding the motion wheel; Stick, the controllers' stick steering. Each has its own strengths, and each cue its
// switch and strength (0..1). The wheel's lock and the steering's push belong to the motion wheel alone: a stick has
// no wheel to stop or push against.
//
// As args.txt and the command line carry them: Motion's as `--no-<switch>` and `--<strength> <0..1>` (lock-cue and
// lock-strength, steer-push, push-car-level, push-light, tire-cues and lockup-cue, spin-cue, slide-cue, road-feel and bump-cue, surface-cue,
// impacts and hit-cue, scrape-cue, shift-kick and shift-cue, abs-pulse and abs-cue, rev-limiter and rev-cue), Stick's the same with `stick-`
// before the name (`--no-stick-tire-cues`, `--stick-lockup-cue 0.35`).

#include <string>
#include <vector>

namespace openac::feel {

struct HapticProfile {
    bool lock_cue = true;   // the wheel's lock (feel::WheelLockCue; Motion's alone)
    float lock_strength = 1;
    bool steer_push = true; // the steering's force (feel::steering_push; Motion's alone)
    float steer_push_strength = 0.5f;
    bool push_car_level = true; // the push a share of the car's own torque (feel::CarTorqueLevel; Motion's alone)
    bool push_light = true;     // the push going light past the front tires' grip (feel::push_lightness; Motion's alone)
    float push_light_strength = 0.5f; // how much lighter (SteeringPushSettings::light)
    bool tire_cues = true;  // the tires at their limits (feel::tire_cues)
    float lockup_cue = 0.25f, spin_cue = 0.25f, slide_cue = 0.25f;
    bool road_feel = true;  // the road (feel/road.h)
    float bump_cue = 0.5f, surface_cue = 0.23f;
    bool impacts = true;    // the body's hits and scrapes (feel/impacts.h)
    float hit_cue = 0.5f, scrape_cue = 0.5f;
    bool shift_kick = true; // a kick as a gear goes in (feel/drivetrain.h)
    float shift_cue = 0.5f;
    bool abs_pulse = true;  // the ABS at work, on the brake's hand (feel/drivetrain.h)
    float abs_cue = 0.5f;
    bool rev_limiter = true; // the engine at its top, on the throttle's hand (feel/drivetrain.h)
    float rev_cue = 0.5f;

    bool operator==(const HapticProfile&) const = default;
};

enum class Steering { Motion, Stick };

// Stick's own to start from: no wheel's lock or push; the tires a little stronger (with no steering force, they tell
// the grip), the surfaces too (the road is most of what the hands have of the car).
HapticProfile stick_haptics();

struct Haptics {
    HapticProfile motion, stick = stick_haptics();
    HapticProfile& operator[](Steering s) { return s == Steering::Stick ? stick : motion; }
    const HapticProfile& operator[](Steering s) const { return s == Steering::Stick ? stick : motion; }
    bool operator==(const Haptics&) const = default;
};

// The lines for `h` (each switch's when off, each strength's always).
std::vector<std::string> haptic_args(const Haptics& h);
// Every key haptic_args may write: the strengths' (followed by a value) and the switches'.
const std::vector<std::string>& haptic_value_keys();
const std::vector<std::string>& haptic_switch_keys();
// `a` read into `h` if it is one of them (`next` its value: null when there is none): how many lines it took (0: not
// one of them; a strength without a value is not).
int read_haptic_arg(Haptics& h, const std::string& a, const std::string* next);

} // namespace openac::feel
