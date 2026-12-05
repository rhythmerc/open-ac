#pragma once
// What the hands feel through the controllers while driving (docs/FEEL.md): the wheel's lock (feel::WheelLockCue)
// and the steering's force pushing back (feel::SteeringPush), the stronger of the two on each hand; one parametric
// stream a hand (feel::ParametricStream), both hands alike. Where the runtime has no parametric
// vibration, the plain vibration stands in (an amplitude; the click a short full one).

#if GT3R_XR

#include "openac/feel/parametric_stream.h"
#include "openac/feel/steering_push.h"
#include "openac/feel/wheel_lock.h"
#include "xr/xr_session.h"

namespace openac::app {

class ControllerFeel {
public:
    // Each frame: the hands' turn and half the wheel's turn (degrees), the torque at the steering wheel (N m, + right).
    // `lock_on`, `push_on`: the hands on the motion wheel, driving, and each cue chosen.
    void update(gt3r::xr::Session& session, float turn, float lock, double torque, bool lock_on, bool push_on,
                const feel::WheelLockSettings& s, const feel::SteeringPushSettings& push);
    // Everything stopped (the vibration test takes the controllers; the panel opens).
    void stop(gt3r::xr::Session& session);

private:
    feel::WheelLockCue lock_;
    feel::SteeringPush push_;
    feel::ParametricStream stream_[2];
    bool asked_[2] = {};
    gt3r::xr::Session::HapticParametric parametric_[2];
    bool plain_on_[2] = {};
    double last_ = 0; // the last update's time (s)
};

} // namespace openac::app

#endif // GT3R_XR
