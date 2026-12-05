#pragma once
// The wheel's lock, felt through the controllers while the hands turn the motion wheel (docs/FEEL.md): a warning
// over the last degrees before the lock, a click as the hands reach it, then a vibration growing with how far they
// turn past it (the steering stays at the lock).

namespace openac::feel {

struct WheelLockSettings {
    float strength = 1;       // 0..1, all of it
    float warning = 20;       // degrees before the lock where the warning rises
    float rearm = 3;          // degrees back inside the lock before reaching it clicks again
    float warning_amplitude = 0.15f, warning_hz = 80;     // the warning at the lock (rising from nothing)
    float click_amplitude = 1, click_sharpness = 0.5f;    // reaching the lock
    float past_amplitude = 0.25f, past_full = 30, past_hz = 160; // past the lock: from this, full at `past_full` past
};

// What the hands feel this moment: a vibration (amplitude 0..1 at a frequency) and, the moment the lock is reached,
// a click.
struct WheelLockFeel {
    float amplitude = 0, hz = 0;
    bool click = false;
    float click_amplitude = 0, click_sharpness = 0;
};

class WheelLockCue {
public:
    // Each frame: the hands' turn (degrees, right +) and the lock (half the wheel's turn, degrees); `held`: the hands
    // on the wheel (else nothing, and reaching the lock clicks again once they are).
    WheelLockFeel update(float turn, float lock, bool held, const WheelLockSettings& s);

private:
    bool armed_ = true; // reaching the lock clicks
};

} // namespace openac::feel
