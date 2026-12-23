#pragma once
// What the hands feel through the controllers while driving (docs/FEEL.md): the wheel's lock (feel::WheelLockCue)
// and the steering's force pushing back (feel::steering_push), the stronger of the two on each hand, and the tires at
// their limits (feel::tire_cues), the road (feel/road.h: the front wheels' bumps and the surfaces' textures), and the
// body's hits and scrapes (feel/impacts.h), and the drivetrain's (feel/drivetrain.h: a shift's kick on both hands,
// the ABS's pulse on the brake's, the left, the rev limiter's stutter on the throttle's, the right).
// Where the controller takes waveforms: each hand's cues drawn together (feel::VibrationMix) and queued kAhead ahead
// of what plays; a click (the lock's) as the runtime's parametric click, the waveform held back kClickHold for it (the
// controller plays one event at a time) and started again after; a hit's click the same way, its thump in the mix. Else the push and the lock alone, as one parametric
// stream a hand (feel::ParametricStream), or where there is none the plain vibration (an amplitude; the click a short
// full one).

#if GT3R_XR

#include "openac/feel/drivetrain.h"
#include "openac/feel/impacts.h"
#include "openac/feel/parametric_stream.h"
#include "openac/feel/road.h"
#include "openac/feel/steering_push.h"
#include "openac/feel/tire_cues.h"
#include "openac/feel/torque_levels.h"
#include "openac/feel/vibration_mix.h"
#include "openac/feel/wheel_lock.h"
#include "openac/sim/car_sim.h"
#include "xr/xr_session.h"

#include <vector>

namespace openac::app {

class ControllerFeel {
public:
    static constexpr double kAhead = 0.06;     // s of waveform queued ahead of what plays
    static constexpr double kClickHold = 0.1;  // s the waveform waits for a click (it lands about 60 ms after it is sent)
    // A waveform's amplitude for the same strength as a parametric one (a steady tone at full scale measured three
    // quarters as strong parametric): the push's and the lock's settings were set by feel as parametric.
    static constexpr float kWaveformOfParametric = 0.73f;
    static constexpr float kHitSharpness = 0.5f; // a hit's click (the lock's own: WheelLockSettings)

    // The road's, each frame: the physics steps since the last (Drive::take_wheel_steps), the surface under each front
    // wheel (its vibration's size and spacing: sim::Surface), and whether it is felt.
    struct Road {
        std::vector<feel::WheelStep> steps;
        double step_rate = 500;
        float surface_gain[2] = {}, surface_length[2] = {};
        feel::RoadSettings settings;
        bool on = false;
    };
    // The body's, each frame: its strongest hit since the last (Drive::take_hit: m/s, 0 none) and its scrape now (the
    // touching points' fastest slide, m/s), each with where across the body (-1 right .. 1 left), and whether felt.
    struct Impacts {
        float hit = 0, hit_side = 0;
        bool touching = false;
        float scrape = 0, scrape_side = 0;
        feel::ImpactSettings settings;
        bool on = false;
    };

    // The drivetrain's, each frame: the gear and the throttle (the ABS's from Road::steps), and whether each is felt.
    struct Drivetrain {
        int gear = 0;
        double throttle = 0, top_rpm = 0; // (the engine's top: CarSim::top_rpm)
        feel::ShiftKickSettings shift;
        feel::AbsPulseSettings abs;
        feel::RevLimitSettings revs;
        bool shift_on = false, abs_on = false, revs_on = false;
    };

    // Each frame: the hands' turn and half the wheel's turn (degrees), the car (null: none) and its steering torque levels
    // (feel/torque_levels.h; empty: the push full at SteeringPushSettings::torque_full). `lock_on`, `push_on`,
    // `tires_on`: the hands on the motion wheel, driving, and each cue chosen.
    void update(gt3r::xr::Session& session, float turn, float lock, const openac::sim::CarState* car,
                const feel::TorqueLevels& levels, bool lock_on,
                bool push_on, bool tires_on, const feel::WheelLockSettings& s, const feel::SteeringPushSettings& push,
                const feel::TireCueSettings& tires, const Road& road, const Impacts& impacts, const Drivetrain& drivetrain);
    // Everything stopped (the vibration test takes the controllers; the panel opens).
    void stop(gt3r::xr::Session& session);

private:
    feel::WheelLockCue lock_;
    feel::ShiftWatch shift_;
    feel::AbsPulse abs_;
    feel::RevLimit revs_;
    feel::ParametricStream stream_[2];
    bool asked_[2] = {};
    gt3r::xr::Session::HapticParametric parametric_[2];
    bool plain_on_[2] = {};
    double last_ = 0; // the last update's time (s)
    // The waveform's: each hand's mix, when what it has been given runs to (s, SDL's clock; 0: nothing queued), until
    // when it waits for a click, when it last had something to play.
    feel::VibrationMix mix_[2];
    feel::Bumps bumps_[2];
    std::vector<float> bump_amplitudes_[2];
    double queued_to_[2] = {}, hold_until_[2] = {}, active_until_[2] = {};
    std::vector<float> buffer_;
};

} // namespace openac::app

#endif // GT3R_XR
