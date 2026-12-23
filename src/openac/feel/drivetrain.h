#pragma once
// The drivetrain felt through the controllers (docs/FEEL.md), automatic gearbox or manual:
// - the shift kick: a gear going in, from one forward gear to another, as a short knock on both hands as the clutch
//   takes hold again (CarState::shift_time after the shift), firmer under throttle (more of the engine's torque coming
//   back at once). Into or out of neutral and reverse: none.
// - the ABS pulse: the ABS letting a wheel's brake go (CarSim::abs_releasing), as regular knocks on the brake's hand
//   (the left: its trigger brakes), as strong as how much of the time it does.

namespace openac::feel {

struct ShiftKickSettings {
    float strength = 0.5f;  // 0..1
    float most = 0.8f;      // the kick's amplitude at full strength and full throttle
    float coasting = 0.5f;  // its share of that with the throttle shut
};

struct ShiftKick {
    float amplitude = 0;  // 0: none
    double delay = 0;     // s from now until it is felt
};

// Each frame: the gear now (-1 reverse, 0 neutral, 1.. forward), the throttle (0..1), the time the clutch is out at a
// shift (s), and whether the kick is felt.
class ShiftWatch {
public:
    ShiftKick update(int gear, double throttle, double clutch_out, bool on, const ShiftKickSettings& s);
    void reset() { last_ = kNone; }

private:
    static constexpr int kNone = -99;
    int last_ = kNone;
};

struct AbsPulseSettings {
    float strength = 0.5f; // 0..1
    float most = 0.6f;     // the knocks' amplitude at full strength, the ABS letting go kFull of the time or more
    static constexpr float kFull = 0.33f;
    static constexpr double kFall = 0.15; // s: the pulse fading once the ABS stops letting go
};

// Each frame: the share of the frame's physics steps the ABS let a brake go (0..1), the frame's time (s), and whether
// it is felt: the knocks' amplitude (0: none), up at once and fading over kFall.
class AbsPulse {
public:
    float update(double share, double dt, bool on, const AbsPulseSettings& s);
    void reset() { level_ = 0; }

private:
    float level_ = 0;
};

} // namespace openac::feel
