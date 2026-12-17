// The headset's first-drive hints (src/app/controls_hints.h).
#include "test_framework.h"

#include "controls_hints.h"

using openac::app::ControlsHints;

namespace {

void run(ControlsHints& h, const ControlsHints::Input& in, double seconds) {
    for (int i = 0; i < int(seconds * 72); ++i) h.update(in, 1.0 / 72);
}

} // namespace

// A grip held fades its controller and letting go brings it back; both held, the steering hint is gone for good. Then
// the pedals' hints show, a beat later, only while the wheel is held, each gone at its trigger's first press.
TEST(controls_hints_follow_the_hands) {
    ControlsHints h(true, false);
    ControlsHints::Input in;
    run(h, in, 0.5);
    CHECK(h.shown().steer_line == 1 && h.shown().steer[0] == 1 && h.shown().steer[1] == 1 && h.shown().pedal[0] == 0);
    in.grip[1] = 1;
    run(h, in, 0.5);
    CHECK(h.shown().steer[0] == 1 && h.shown().steer[1] == 0 && h.shown().steer_line == 1);
    in.grip[1] = 0;
    run(h, in, 0.5);
    CHECK(h.shown().steer[1] == 1);
    in.brake = 1; // (before steering is learned: not the brake's lesson)
    run(h, in, 0.1);
    in.brake = 0;
    in.grip[0] = in.grip[1] = 1, in.wheel_held = true;
    run(h, in, 0.4);
    CHECK(h.shown().steer_line == 0 && h.shown().steer[0] == 0 && h.shown().steer[1] == 0); // (out quicker than in)
    CHECK(h.shown().pedal[0] == 0 && h.shown().pedal[1] == 0); // (a beat first)
    run(h, in, 0.5);
    CHECK(h.shown().pedal[0] == 1 && h.shown().pedal[1] == 1);
    in.grip[0] = in.grip[1] = 0, in.wheel_held = false; // hands off: the steering hint stays gone, the pedals' wait
    run(h, in, 0.5);
    CHECK(h.shown().steer_line == 0 && h.shown().steer[0] == 0 && h.shown().pedal[0] == 0 && h.shown().pedal[1] == 0);
    in.grip[0] = in.grip[1] = 1, in.wheel_held = true, in.throttle = 1;
    run(h, in, 0.5);
    CHECK(h.shown().pedal[0] == 1 && h.shown().pedal[1] == 0 && !h.done());
    in.throttle = 0, in.brake = 0.5;
    run(h, in, 0.5);
    CHECK(h.shown().pedal[0] == 0 && h.done() && !h.showing());
    ControlsHints off(false, false);
    run(off, {}, 0.5);
    CHECK(off.done() && !off.showing());
}

// A manual gearbox: after the steering, B and A's hint, gone at the first change of gear (either), then the pedals'. A
// player who has seen the rest gets the gears' alone, once the wheel is held.
TEST(controls_hints_teach_the_gears) {
    ControlsHints h(true, true);
    ControlsHints::Input in;
    in.shifted = true; // (before steering is learned: not the gears' lesson)
    run(h, in, 0.2);
    in.shifted = false;
    in.grip[0] = in.grip[1] = 1, in.wheel_held = true;
    run(h, in, 1);
    CHECK(h.shown().steer_line == 0 && h.shown().shift == 1 && h.shown().pedal[0] == 0 && h.shown().pedal[1] == 0);
    in.grip[0] = in.grip[1] = 0, in.wheel_held = false; // (only while the wheel is held)
    run(h, in, 0.3);
    CHECK(h.shown().shift == 0 && !h.shift_done());
    in.grip[0] = in.grip[1] = 1, in.wheel_held = true;
    run(h, in, 0.3);
    in.shifted = true;
    h.update(in, 1.0 / 72);
    in.shifted = false;
    run(h, in, 0.4);
    CHECK(h.shift_done() && h.shown().shift == 0 && h.shown().pedal[1] == 0 && !h.basics_done()); // (a beat first)
    run(h, in, 0.5);
    CHECK(h.shown().pedal[0] == 1 && h.shown().pedal[1] == 1);

    ControlsHints later(false, true);
    in = {};
    run(later, in, 1);
    CHECK(!later.showing() && later.basics_done() && !later.done()); // (hands off: nothing)
    in.grip[0] = in.grip[1] = 1, in.wheel_held = true;
    run(later, in, 0.5);
    CHECK(later.shown().shift == 1 && later.shown().steer_line == 0 && later.shown().steer[0] == 0);
    in.shifted = true;
    later.update(in, 1.0 / 72);
    in.shifted = false;
    run(later, in, 1);
    CHECK(later.done() && !later.showing());
}
