#pragma once
// The drivetrain felt through the controllers (docs/FEEL.md), automatic gearbox or manual:
// - the shift kick: a gear going in, from one forward gear to another, as a short knock on both hands as the clutch
//   takes hold again (CarState::shift_time after the shift), firmer under throttle (more of the engine's torque coming
//   back at once). Into or out of neutral and reverse: none.
// - the ABS pulse: the ABS letting a wheel's brake go (CarSim::abs_releasing), as regular knocks on the brake's hand
//   (the left: its trigger brakes), as strong as how much of the time it does.
// - the rev limiter: the engine at its top with the throttle open, as a quick stutter on the throttle's hand (the right),
//   until a gear up or a lifted throttle ends it.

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

struct RevLimitSettings {
    float strength = 0.5f; // 0..1
    float most = 0.7f;     // the stutter's amplitude at full strength
    static constexpr double kUnder = 50;        // rpm under the top where it starts (the HUD's limiter the same)
    static constexpr double kThrottle = 0.1;    // the least throttle
    static constexpr double kHold = 0.06;       // s it goes on past the last moment at the top (the engine bounces off it)
    static constexpr double kFall = 0.05;       // s fading after that
};

// Each frame: the engine's rpm and its top (the limiter, or where its torque dies before it; 0: none), the throttle,
// the frame's time (s), and whether it is felt: the stutter's amplitude (0: none).
class RevLimit {
public:
    float update(double rpm, double top, double throttle, double dt, bool on, const RevLimitSettings& s);
    void reset() { since_ = 1e9; }

private:
    double since_ = 1e9; // s since the engine was at its top
};

} // namespace openac::feel
