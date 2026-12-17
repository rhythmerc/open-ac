#pragma once
// The headset's first-drive hints (docs/DRIVING.md "Hints"): beside the steering wheel's 10 and 2 o'clock, a controller
// each, and what to do with it. First "Hold grips and turn to steer", each controller's grip lit: a controller fades
// while its grip is held and comes back when it is let go; both held, the steering hint is done for good. With the
// manual gearbox, then the right controller with B and A lit, "B Upshift, A Downshift": done at the first change of gear.
// Then Brake at 10 o'clock and Throttle at 2, their triggers lit: each done for good at its trigger's first press. The
// gears' and the pedals' hints show only while both grips hold the wheel, a beat after the one before them is done.
// What is shown and how faded, frame by frame; the pictures and their places are the app's.

namespace openac::app {

class ControlsHints {
public:
    struct Input {
        float grip[2] = {};       // each grip's squeeze (0 left, 1 right), 0..1
        bool wheel_held = false;  // both grips hold the wheel
        bool shifted = false;     // a gear asked for, this frame (B or A, manual)
        double brake = 0, throttle = 0; // the triggers' (0..1)
    };
    // How much each shows now (0 gone .. 1 whole).
    struct Shown {
        float steer_line = 0;   // "Hold grips and turn to steer"
        float steer[2] = {};    // each controller, its grip lit
        float shift = 0;        // the right controller, B and A lit, with what they do
        float pedal[2] = {};    // each controller, its trigger lit, with Brake (left) or Throttle (right)
    };
    static constexpr float kGripped = 0.6f; // a grip held (as the wheel's: xr_input)
    static constexpr float kPressed = 0.3f; // a trigger pressed
    static constexpr float kFadeIn = 0.25f, kFadeOut = 0.12f; // s, a whole fade
    static constexpr float kWait = 0.6f; // s from a hint's end to the next's (its fade out, then a beat)

    ControlsHints() = default;
    // `basics`: the steering's and the pedals' hints; `shift`: the gears' (a manual gearbox's). A player who has seen the
    // basics gets the gears' alone, once the wheel is held.
    ControlsHints(bool basics, bool shift) {
        if (!basics) steer_done_ = pedal_done_[0] = pedal_done_[1] = true, since_steer_ = kWait;
        if (!shift) shift_done_ = true, since_shift_ = kWait;
    }

    void update(const Input& in, double dt);
    const Shown& shown() const { return shown_; }
    bool basics_done() const { return steer_done_ && pedal_done_[0] && pedal_done_[1]; }
    bool shift_done() const { return shift_done_; }
    // Every hint done (none will show again this drive).
    bool done() const { return basics_done() && shift_done_; }
    bool showing() const;

private:
    bool steer_done_ = false, shift_done_ = false;
    bool pedal_done_[2] = {};
    double since_steer_ = 0, since_shift_ = 0; // s since each was done
    Shown shown_;
};

} // namespace openac::app
