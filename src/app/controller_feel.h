#pragma once
// What the hands feel through the controllers while driving (docs/FEEL.md): the wheel's lock (feel::WheelLockCue),
// one parametric stream a hand (feel::ParametricStream), both hands alike. Where the runtime has no parametric
// vibration, the plain vibration stands in (an amplitude; the click a short full one).

#if GT3R_XR

#include "openac/feel/parametric_stream.h"
#include "openac/feel/wheel_lock.h"
#include "xr/xr_session.h"

namespace openac::app {

class ControllerFeel {
public:
    // Each frame. `held`: the hands on the motion wheel and driving; `lock`: half the wheel's turn, degrees.
    void update(gt3r::xr::Session& session, float turn, float lock, bool held, const feel::WheelLockSettings& s);
    // Everything stopped (the vibration test takes the controllers; the panel opens).
    void stop(gt3r::xr::Session& session);

private:
    feel::WheelLockCue lock_;
    feel::ParametricStream stream_[2];
    bool asked_[2] = {};
    gt3r::xr::Session::HapticParametric parametric_[2];
    bool plain_on_[2] = {};
    double last_ = 0; // the last update's time (s)
};

} // namespace openac::app

#endif // GT3R_XR
