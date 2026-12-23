#pragma once
// A car driven over a Ground: a rigid body on four suspended wheels, an engine through a clutch and gearbox to the
// driven wheels, brakes, aerodynamics, and the body's own contacts with the ground and walls. A fixed step
// (kStep). docs/PHYSICS.md says what each part does with the car's numbers (CarSpec) and which choices are ours.

#include "openac/sim/aids.h"
#include "openac/sim/car_spec.h"
#include "openac/sim/math.h"
#include "openac/sim/track_collision.h"

#include <array>
#include <optional>
#include <string_view>

namespace openac::sim {

struct Controls {
    double throttle = 0, brake = 0; // 0..1
    double steer = 0;               // -1 full left .. 1 full right
    double clutch = 0;              // 0..1: the pedal down
    double handbrake = 0;
    int shift = 0;                  // +1 up, -1 down (for one step; down from neutral into reverse only below 1 m/s); with auto_shift, ignored
    // A gear chosen outright, as an H-pattern shifter or a recorded drive chooses it: -1 reverse, 0 neutral, 1.. forward
    // (past the top: the top), at once and with no time out of gear; kKeepGear: none. Over shift and auto_shift.
    static constexpr int kKeepGear = -99;
    int select_gear = kKeepGear;
    bool auto_shift = true;
    bool auto_clutch = true;        // false: the clutch engages by the pedal alone (1 - clutch), never by itself
    bool reverse = false;           // with auto_shift: held, reverse from below 1 m/s; let go, neutral until the throttle
    bool horn = false;              // held (heard, not felt: the car's sound reads it)
};

struct WheelState {
    V3 hub;                     // world
    bool contact = false;
    int surface = -1;
    double travel = 0;          // m from the suspension's design position, + up
    double travel_speed = 0;
    double deflection = 0;      // m, the tire's
    double load = 0;            // N
    double omega = 0;           // rad/s, + rolling forward
    double turn = 0;            // rad, its turn so far (for drawing)
    double steer = 0;           // rad, + left
    double slip_ratio = 0, slip_angle = 0; // -, rad
    // The slips over those of peak grip: along (+ driving, - braking) and across (the slip angle's sign); their
    // combined size is 1 at the peak of grip.
    double peak_x = 0, peak_y = 0;
    double camber = 0;          // rad against the ground, + its top leaning out
    double fx = 0, fy = 0;      // N: along its heading, to its left
    double trail = 0;           // m: the front tires', the tire's own (pneumatic) and the steering axis's (mechanical)
    double aligning = 0;        // N m about the steering axis, + turning the wheel left (the front tires)
};

struct CarState {
    V3 position;                // the center of gravity, world
    V3 velocity;
    Quat rotation;              // body to world
    V3 angular_velocity;        // world
    double engine_omega = 0;    // rad/s
    int gear = 0;               // -1 reverse, 0 neutral, 1.. forward
    double clutch = 0;          // engagement 0..1
    double shift_time = 0;      // s the last shift is out of gear, the gear it goes to already in `gear`
    double boost = 0;
    double time = 0;
    double steering_torque = 0; // N m at the steering wheel from the front tires' aligning, + turning it right
    std::array<WheelState, 4> wheels; // LF, RF, LR, RR
    // The body against the ground or a wall: whether it touches this step, where (world), the touching points' fastest
    // slide along what they touch (m/s), and the strongest hit since `clear_impact` (the fastest approach of a point
    // that was not touching the step before, m/s; 0 none) with the angle between the car's travel and the surface's
    // normal there (degrees).
    bool body_touching = false;
    V3 body_point;
    double body_slide = 0;
    double impact = 0, impact_angle = 0;
    V3 impact_point;
    // Of those, what was another car's (touched()): the ground and walls touching it this step, another car touching it,
    // where and how fast it slides along it (m/s), and whether the strongest hit was another car's.
    bool ground_touching = false, car_touching = false, impact_by_car = false;
    V3 car_point;
    double car_slide = 0;
    double rpm() const { return engine_omega * 60 / 6.283185307179586; }
};

// The slip of a tire's peak grip over the tangent of FRICTION_LIMIT_ANGLE, at its reference load, warm and at its ideal
// pressure (measured in the game: docs/PHYSICS.md "Tires").
inline constexpr double kPeakSlip = 1.01;

// What rolling costs a tire at a load (N) and speed (m/s): a force against it (N).
double rolling_resistance(const TyreSpec& t, double load, double v);

class CarSim {
public:
    static constexpr double kStep = 1.0 / 500;
    static constexpr double kAcStep = 1.0 / 333.33; // the game's own step, measured: what its per-step numbers are per
    // At rest, the car is held: its level speed under kPinSpeed (m/s) with the engine not driving the wheels (no gear, the
    // clutch out, or the throttle under 0.05), its level speed and its turn about the vertical die with a time
    // constant of kPinTime (s), by a force at most its weight. On a slope it creeps downhill at the slope's pull × that
    // time (8 mm/s on 20%); the engine's drive or a hit lets it go.
    static constexpr double kPinSpeed = 0.1, kPinTime = 0.004;
    static constexpr double kSpentRevs = 0.99; // of the engine's top rpm: where the automatic gearbox shifts up whatever UP says
    CarSim(CarSpec spec, const Ground& ground);

    // The player's choice of ABS and traction control, and whether each is working in this car by it.
    void set_aids(const Aids& aids);
    const Aids& aids() const { return aids_; }
    bool abs_working() const { return abs_.on; }
    bool traction_control_working() const { return tc_.on; }
    double top_rpm() const { return top_rpm_; } // the limiter, or where the torque has all but died before it
    // The ABS letting a wheel's brake go this step (feel/drivetrain.h: the ABS's pulse).
    bool abs_releasing() const { return abs_.on && (abs_.pass[0] < 1 || abs_.pass[1] < 1 || abs_.pass[2] < 1 || abs_.pass[3] < 1); }

    // At rest over `ground_point` facing `forward` (its level part), on its wheels' design heights, tilted to the
    // ground's slope there.
    void place(const V3& ground_point, const V3& forward, int gear = 0);
    // Its motion as given from here on: m/s, and turning in rad/s about the world's axes.
    void set_motion(const V3& velocity, const V3& turning) { s_.velocity = velocity, s_.angular_velocity = turning; }
    // Its whole state as given: a car another machine runs (another player's, net/car_state.h), drawn and touched here.
    void set_state(const CarState& s) { s_ = s; }
    void step(const Controls& controls);

    const CarState& state() const { return s_; }
    void clear_impact() { s_.impact = 0; }
    const CarSpec& spec() const { return spec_; }
    // For what else touches it (contact.h), between steps: a point of the body's speed, its inverse inertia in the world, an
    // impulse (N s) at a place, and the touch itself told, as the ground's is in CarState. `hit`: it did not touch before.
    V3 velocity_at(const V3& at) const { return s_.velocity + cross(s_.angular_velocity, at - s_.position); }
    M3 inverse_inertia() const;
    void push(const V3& impulse, const V3& at);
    void touched(const V3& at, const V3& normal, double approach, double slide, bool hit);
    double speed() const { return length(s_.velocity); }
    double forward_speed() const;
    // Body to world as a column-major 4x4 with GRAPHICS_OFFSET applied: where the car's model goes.
    std::array<float, 16> model_matrix() const;
    // The center of gravity's height over the ground when the car rests.
    double rest_height() const { return rest_.height; }
    // The road wet (each 0..1: light::RainState's wetness and standing water): every surface's friction times the grip
    // its tyres keep there (sim/wet_grip.h). 0, 0: dry.
    void set_wet(double wetness, double water);
    // The share of the friction an axle's tyres (0 the front, 1 the rear) keep on the road as wet as it is set, or a kerb.
    double grip_left(size_t axle, bool kerb = false) const { return (kerb ? wet_kerb_ : wet_grip_)[std::min<size_t>(axle, 1)]; }
    // Wheel i's tire at a temperature (C) and pressure (psi) of its own, in the place of a warm one at its best.
    void set_tyre_state(size_t i, double temperature, double pressure);
    // The air's velocity about it, m/s in the world (sim/wind.h Wind::at): its wings meet the car's motion less it. Zero:
    // still air.
    void set_wind(const V3& air) { wind_ = air; }
    const V3& wind() const { return wind_; }

private:
    struct Corner {
        V3 design;              // the hub at the design position, body frame
        const AxleSpec* axle;
        SteeringAxis axis;      // the front's (all 0 at the rear)
        double static_load;     // N
        bool front, left;
        Kinematics lean;        // its axle's lean by travel
    };
    // The wheel's camber against the ground (rad, + its top leaning out): its axle by its travel and steer, and the body's.
    double camber(size_t i, const M3& body, const V3& ground_normal) const;
    // A spring's force at a travel, never less than none, and its damper's at a speed.
    double pneumatic_trail(const TyreSpec& t, double deflection, double slip) const;
    double spring_force(const SpringSpec& a, double travel) const;
    double damper_force(const SpringSpec& a, double speed) const;
    // What the tire of corner i carries at a travel, but for the damper and the bar: its hub, its spring, and its axle's
    // heave spring at the mean of this travel and the other wheel's (last) `other`.
    double support(size_t i, double travel, double other) const;
    // What the arms add to it, from the tire's force the step before (Kinematics::out, ahead), and with the body leaning
    // (rolled, pitched) what that force along the ground does along the body's own up.
    double carried(size_t i) const;
    std::array<double, 4> lifts_{}; // N: that force's part along the body's up
    // The car standing still on level ground: each axle's travel, the center of gravity's height and the nose's pitch (rad, + up).
    struct Rest {
        std::array<double, 2> travel{};
        double height = 0, pitch = 0;
    };
    Rest rest_;
    void find_rest();
    // Longitudinal and lateral force, the peak forces given, at slips over the peaks'.
    void tyre_force(const TyreSpec& t, double dx, double dy, double sx, double sy, double& fx, double& fy) const;
    void shift_logic(const Controls& c);
    std::array<double, 4> drive_share() const; // each wheel's share of the drive
    double auto_engagement(double rpm) const;  // the automatic clutch's, by the engine's speed
    double gear_ratio(int gear) const;         // engine turns to a wheel's, the final drive in it; 0 in neutral
    double gear_rpm(int gear) const;           // the engine's rpm the car's speed over the ground makes in a gear
    double wheel_rpm(int gear) const;          // the one the driven wheels' spin makes
    double engine_torque(double throttle, double rpm);

    CarSpec spec_;
    const Ground& ground_;
    CarState s_;
    // The body's points against the ground and walls, body frame (docs/PHYSICS.md "Body contacts"), the box they are in,
    // and which touched the step before.
    static constexpr size_t kBodyPoints = 18;
    std::array<V3, kBodyPoints> body_points_{};
    V3 body_lo_, body_hi_;
    std::array<bool, kBodyPoints> body_was_touching_{};
    void find_body_points();
    std::array<Corner, 4> corners_{};
    M3 inertia_, inertia_inv_;
    static constexpr double kNoShift = 1e9;
    double shift_wait_ = 0;              // s still out of gear
    double since_shift_ = kNoShift;      // s from the last shift's start
    bool blips_ = false;                 // the last shift down blows the throttle open
    int shift_way_ = 0;                  // +1 up, -1 down; 0 from neutral or reverse
    double top_rpm_ = 0; // the limiter, or where the torque has all but died before it
    double last_clutch_torque_ = 0; // N m the clutch carried the step before (+ the engine driving)
    // An aid at work: its slip ratio limit, how often it decides, and what it decided last (ABS: each wheel's brake let
    // through; traction control: the throttle let through).
    struct AidState {
        bool on = false;
        double limit = 0.1, period = 0, min_speed = 0, wait = 0;
        std::array<double, 4> pass{1, 1, 1, 1};
    };
    Aids aids_;
    AidState abs_, tc_;
    double wetness_ = 0, water_ = 0;
    std::array<double, 4> tyre_grip_{1, 1, 1, 1}, tyre_peak_{1, 1, 1, 1}, tyre_roll_{1, 1, 1, 1}; // set_tyre_state's: x the
    // grip, x the peak's slip, x the rolling resistance
    V3 wind_;
    std::array<double, 2> wet_grip_{1, 1}, wet_kerb_{1, 1}; // each axle's (front, rear), on a road and on a kerb
};

} // namespace openac::sim
