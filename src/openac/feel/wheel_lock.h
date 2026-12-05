#pragma once
// The wheel's lock, felt through the controllers while the hands turn the motion wheel (docs/FEEL.md), as a push
// felt while the hands turn away from the middle, with how fast, and nothing while they hold still or turn back; on
// the hand on the side they turn to (the other a little):
// - over the last degrees before the lock, rising straight from nothing to the push at the lock;
// - past the lock, growing from there with how far past (the steering stays at the lock).
// A click on both as the hands reach the lock. (Within the lock, the push is to come from the rack's force.)

namespace openac::feel {

struct WheelLockSettings {
    float strength = 1;       // 0..1, all of it
    float warning = 20;       // degrees before the lock where the push rises (0: none: straight to the lock's)
    float rearm = 3;          // degrees back inside the lock before reaching it clicks again
    float click_amplitude = 1, click_sharpness = 0.5f; // reaching the lock
    float lock_amplitude = 0.25f, past_full = 30;      // the push at the lock, full this far past it
    float hz = 80;
    // Degrees a second away from the middle: felt from `speed_least`, full at `speed_full` (rising as the square root
    // between: a slow turn still pushes).
    float speed_least = 10, speed_full = 90;
    float other_hand = 0.5f;  // the other hand's share: both hands meet the resistance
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
