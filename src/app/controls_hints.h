#pragma once
// The headset's first-drive hints (docs/DRIVING.md "Hints"): beside the steering wheel's 10 and 2 o'clock, a controller
// each, and what to do with it. First "Hold grips and turn to steer", each controller's grip lit: a controller fades
// while its grip is held and comes back when it is let go; both held, the steering hint is done for good. Then, only
// while both grips hold the wheel, Brake at 10 o'clock and Throttle at 2, their triggers lit: each done for good at its
// trigger's first press. What is shown and how faded, frame by frame; the pictures and their places are the app's.

namespace openac::app {

class ControlsHints {
public:
    struct Input {
        float grip[2] = {};       // each grip's squeeze (0 left, 1 right), 0..1
        bool wheel_held = false;  // both grips hold the wheel
        double brake = 0, throttle = 0; // the triggers' (0..1)
    };
    // How much each shows now (0 gone .. 1 whole).
    struct Shown {
        float steer_line = 0;   // "Hold grips and turn to steer"
        float steer[2] = {};    // each controller, its grip lit
        float pedal[2] = {};    // each controller, its trigger lit, with Brake (left) or Throttle (right)
    };
    static constexpr float kGripped = 0.6f; // a grip held (as the wheel's: xr_input)
    static constexpr float kPressed = 0.3f; // a trigger pressed
    static constexpr float kFadeIn = 0.25f, kFadeOut = 0.12f; // s, a whole fade
    static constexpr float kPedalWait = 0.6f; // s from the steering hint's end to the pedals' (its fade out, then a beat)

    ControlsHints() = default;
    explicit ControlsHints(bool on) { if (!on) steer_done_ = pedal_done_[0] = pedal_done_[1] = true, since_steer_ = kPedalWait; }

    void update(const Input& in, double dt);
    const Shown& shown() const { return shown_; }
    // Every hint done (none will show again this drive): the tutorial has been seen.
    bool done() const { return steer_done_ && pedal_done_[0] && pedal_done_[1]; }
    bool showing() const;

private:
    bool steer_done_ = false;
    double since_steer_ = 0; // s since the steering hint was done
    bool pedal_done_[2] = {};
    Shown shown_;
};

} // namespace openac::app
