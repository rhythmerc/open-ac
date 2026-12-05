#pragma once
// The wheel's lock, felt through the controllers while the hands turn the motion wheel (docs/FEEL.md), as a push
// felt while the hands move into it: a warning over the last degrees before the lock and, past it, a vibration
// growing with how far they turn past it, each with how fast they turn towards (or past) it, and nothing while they
// hold still; on the hand on the side they turn to (the other a little). A click on both as the hands reach the lock
// (the steering stays at the lock past it).

namespace openac::feel {

struct WheelLockSettings {
    float strength = 1;       // 0..1, all of it
    float warning = 20;       // degrees before the lock where the warning rises
    float rearm = 3;          // degrees back inside the lock before reaching it clicks again
    float warning_amplitude = 0.08f; // the warning at the lock, turning at full speed (rising from nothing)
    float click_amplitude = 1, click_sharpness = 0.5f; // reaching the lock
    float past_amplitude = 0.25f, past_full = 30;      // past the lock, turning at full speed: from this, full this far past
    float hz = 80;            // the warning's and past the lock's
    float speed_least = 10, speed_full = 120; // degrees a second towards the lock: felt from, full at
    float other_hand = 0.2f;  // the other hand's share
};

// What the hands feel this moment: a vibration on each (amplitude 0..1, left and right, at a frequency) and, the
// moment the lock is reached, a click on both.
struct WheelLockFeel {
    float amplitude[2] = {}, hz = 0;
    bool click = false;
    float click_amplitude = 0, click_sharpness = 0;
};

class WheelLockCue {
public:
    // Each frame, `dt` seconds after the last: the hands' turn (degrees, right +) and the lock (half the wheel's turn,
    // degrees); `held`: the hands on the wheel (else nothing, and reaching the lock clicks again once they are).
    WheelLockFeel update(float turn, float lock, bool held, double dt, const WheelLockSettings& s);

private:
    bool armed_ = true; // reaching the lock clicks
    bool was_held_ = false;
    float last_ = 0;     // the last frame's |turn|
    float speed_ = 0;    // how fast |turn| grows, degrees a second (smoothed)
};

} // namespace openac::feel
