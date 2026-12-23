#pragma once
// A car's physics numbers, read from its data files (data.acd, else its data folder): what the simulation (car_sim.h)
// takes. Each key's meaning: docs/formats/assetto_corsa.md "Physics keys"; what the simulation does with it:
// docs/PHYSICS.md. Keys a file lacks keep the value below and are named in `notes`.

#include "openac/base/types.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace openac::sim {

using Lut = std::vector<std::pair<float, float>>;

struct TyreSpec {
    std::string name;
    float radius = 0.3f, width = 0.2f;
    float angular_inertia = 1.5f;       // kg m², rim, tire and disc
    float rate = 250000;                // N/m, the tire's vertical stiffness
    float damp = 500;                   // N s/m
    float dx_ref = 1.2f, dy_ref = 1.2f; // grip at the reference load
    float fz0 = 2500;                   // N, the reference load
    float ls_expx = 0.85f, ls_expy = 0.85f;
    float friction_limit_angle = 8;     // degrees: the slip angle of peak grip
    float falloff_level = 0.85f, falloff_speed = 4;
    float cx_mult = 1;
    float flex_gain = 0;                // the peak's slips' growth with load, a share per FZ0 past the first
    float camber_gain = 0.1f, dcamber0 = 1, dcamber1 = -10;
    float rolling_resistance_0 = 10, rolling_resistance_1 = 0.001f, rolling_resistance_slip = 4000;
    float relaxation_length = 0.07f;
    float speed_sensitivity = 0;        // the grip lost by the tread's sliding: over 1 + this x its speed (m/s)
    // The grip and the slip of its peak by the tire's pressure (psi) and temperature (C): used where its state is known
    // (CarSim::set_tyre_state), as the reference harness's; a drive's are taken warm, at their best.
    float pressure_ideal = 0, pressure_d_gain = 0, pressure_flex_gain = 0, pressure_rr_gain = 0;
    Lut performance;                    // temperature -> grip (THERMAL_*'s PERFORMANCE_CURVE)
};

// A spring and its damper: a corner's (at its wheel), or an axle's heave spring (on its wheels' mean travel).
struct SpringSpec {
    float spring_rate = 50000, progressive_rate = 0; // N/m; its growth N/m per m
    float rod_length = 0;   // m: how far the spring is pressed at the design position (ROD_LENGTH)
    float bump_stop_rate = 50000, bumpstop_up = 0.08f, bumpstop_dn = 0.1f, packer_range = 0.1f;
    float damp_bump = 3000, damp_rebound = 4000;     // N s/m
    float damp_fast_bump = 3000, damp_fast_bump_threshold = 0.1f;
    float damp_fast_rebound = 4000, damp_fast_rebound_threshold = 0.14f;
};

struct AxleSpec : SpringSpec { // its corners' springs (wheel rates)
    float track = 1.5f;     // m
    float basey = -0.25f;   // m: the wheel's center below the center of gravity, at rest
    float hub_mass = 40;    // kg per corner
    // suspensions.ini [HEAVE_FRONT] / [HEAVE_REAR]: a third spring and damper between the axle's two wheels, on their
    // mean travel, its force at each.
    bool has_heave = false;
    SpringSpec heave;
    float static_camber = 0; // degrees
    float toe_out = 0;       // m: the tie rod longer than its hardpoints put it
    float arb = 0;           // N/m
    std::string type;        // DWB, STRUT, AXLE, ML
    // The steering axis: its upper and lower points from the wheel's center (m: x inboard, y up, z forward): the
    // upper ball joint (DWB: WBTYRE_TOP) or the strut's top (STRUT: STRUT_CAR), and the lower ball joint
    // (WBTYRE_BOTTOM). Absent (has_axis false) for the other types or without the keys.
    bool has_axis = false;
    std::array<float, 3> axis_top{}, axis_bottom{};
    // The chassis's ends of the lower and the upper wishbone (WBCAR_BOTTOM_*, WBCAR_TOP_*), front and rear, in the same
    // frame. A strut's upper ones are unused.
    bool has_arms = false;
    std::array<float, 3> arm_bottom_front{}, arm_bottom_rear{}, arm_top_front{}, arm_top_rear{};
    // The tie rod's ends: on the wheel's carrier (WBTYRE_STEER, in the axis's frame) and on the rack or the chassis
    // (WBCAR_STEER).
    bool has_tie = false;
    std::array<float, 3> tie_wheel{}, tie_car{};
    TyreSpec tyre;
};

// The steering axis's geometry at a wheel of `radius` (docs/PHYSICS.md): its caster (its top leaning back, rad), its
// kingpin inclination (its top leaning in, rad), and where it meets the ground against the contact patch: the
// mechanical trail (m, + ahead of the patch) and the scrub radius (m, + inboard of it). All 0 without an axis.
struct SteeringAxis {
    double caster = 0, kingpin = 0, trail = 0, scrub = 0;
};
SteeringAxis steering_axis(const AxleSpec& a, double radius);

// How a left wheel's axle leans as its suspension moves, worked out from the hardpoints (docs/PHYSICS.md "Camber"): at
// `kPoints` travels evenly from the lower stop to the upper, the wheel's axle (a unit vector along its left, body frame,
// pointing straight ahead) and the axis it steers about. A right wheel's is its mirror. An axle beam's leans by the
// difference of its two wheels' travels instead (`beam`).
struct Kinematics {
    static constexpr int kPoints = 25;
    double from = 0, step = 0.01;
    std::array<std::array<double, 3>, kPoints> axle{}, steering{};
    // How the place under the wheel moves out (+ a left wheel's left) and ahead for each meter of travel: with the hub's
    // carrier, as the side force and the brakes push on it, and the wheel's center alone, as the drive does. By these the
    // arms carry a share of the tire's force past the spring (roll centers, anti-dive and anti-squat).
    std::array<double, kPoints> out{}, ahead{}, ahead_driven{};
    bool beam = false;
    // The way a left wheel heads (rad, + left) at each travel with the rack at kRacks places evenly from -rack to rack
    // (m, + to the car's left), by its tie rod: the steering, its toe and its bump steer. A right wheel's is the mirror
    // of a left one's with the rack the other way. Without a tie rod (`tie` false) none.
    static constexpr int kRacks = 17;
    bool tie = false;
    double rack = 0;
    std::array<std::array<double, kRacks>, kPoints> heading{};
    double heading_at(double travel, double rack_at, bool left) const;
};
Kinematics suspension_kinematics(const AxleSpec& a, double rack = 0); // (`rack`: the most the rack moves each way, m)

// How a shift goes (drivetrain.ini [GEARBOX], [AUTOCLUTCH], [AUTOBLIP]; docs/PHYSICS.md "Shifts"), in seconds from its start.
struct ShiftSpec {
    float up_time = 0.12f, down_time = 0.12f; // out of gear
    float cut_time = 0;                       // the throttle shut at a shift up; 0: not
    // The automatic clutch at a shift: let out until the first time, held out to the second, in again by the third.
    struct Profile {
        bool on = false;
        std::array<float, 3> at{};
        double engagement(double t) const;
    } clutch_up, clutch_down;
    // The throttle at a shift down: up to blip_level by the first time, held to the second, shut by the third.
    std::array<float, 3> blip{};
    float blip_level = 0;
    bool clutch_always = false, blip_always = false; // the car's own, whatever the player's clutch (FORCED_ON, ELECTRONIC)
    double blip_at(double t) const;
};

struct TurboSpec {
    float max_boost = 0, wastegate = 0, reference_rpm = 3000, lag_up = 0.99f, lag_down = 0.99f, gamma = 1;
};

// A differential: how much torque it may carry between its two sides before they part (N m): its preload, plus its lock
// fraction of the torque coming in (power while it drives, coast while it brakes). All 0: open.
// An electronic aid of electronics.ini ([ABS], [TRACTION_CONTROL]): `present` (PRESENT) the car's own, fitted at the
// factory; its numbers are listed by many cars that have none. docs/PHYSICS.md "Electronics".
struct AidSpec {
    bool listed = false;    // its section is in the files
    bool present = false;   // PRESENT
    bool active = false;    // ACTIVE
    float slip_ratio_limit = 0.1f; // SLIP_RATIO_LIMIT
    float rate_hz = 0;      // RATE_HZ: how often it decides
    float min_speed_kmh = 0; // MIN_SPEED_KMH (traction control): it acts only above it
    std::vector<float> levels; // CURVE's table: a level's slip ratio limit, by level (none: SLIP_RATIO_LIMIT alone)
};

// The electronic differential lock ([EDL]): a brake on the faster of an axle's two driven wheels, growing with how much
// faster it turns (0: the same, 1: twice the slower's speed) from none at the dead zone to all of its torque at the most.
struct EdlSpec {
    bool on = false; // PRESENT and ACTIVE
    struct Side {
        float dead_zone = 0, max_spin = 1, torque = 0; // -, -, N m
        double brake(double faster) const;
    } power, coast;
};

struct DiffSpec {
    float power = 0, coast = 0, preload = 0;
};

struct WingSpec {
    std::string name;
    float chord = 1, span = 1, angle = 0, cl_gain = 0, cd_gain = 0;
    std::array<float, 3> position{}; // from the center of gravity
    Lut cl, cd;                      // by angle of attack, degrees
};

// The fuel's mass a litre: Assetto Corsa's, as the game weighs a car (its log: 1100 kg and 30 litres weigh 1122.2).
constexpr float kFuelDensity = 0.74f;

struct CarSpec {
    std::string name;
    float mass = 1200;                       // kg, the fuel in the tank included (car.ini TOTALMASS, and FUEL at its density)
    float fuel = 0;                          // litres in the tank (car.ini [FUEL] FUEL), at [FUELTANK] POSITION: the
                                             // center of gravity and every place measured from it are the car's with it
    std::array<float, 3> inertia_box{1.8f, 1.4f, 4.2f}; // m: width, height, length of the box the inertia is taken from
    std::array<float, 3> graphics_offset{};  // the model from the center of gravity
    std::vector<std::array<float, 3>> hull;  // the body's corners for other cars, from the center of gravity (read_car_hull)
    float graphics_pitch = 0;                // degrees
    float wheelbase = 2.5f, cg_front = 0.5f; // m; the front's share of the weight
    AxleSpec front, rear;
    // Engine.
    Lut torque;                              // rpm -> N m at full throttle, no boost
    Lut throttle;                            // the pedal's travel -> the throttle's opening, both in percent (throttle.lut,
                                             // which no file names: every car of the install has one); empty: the same
    float engine_inertia = 0.1f, idle_rpm = 900, limiter_rpm = 7000;
    float coast_rpm = 7000, coast_torque = 50, coast_non_linearity = 0;
    std::vector<TurboSpec> turbos;
    // Drivetrain.
    // AWD: three differentials, each axle's and the centre's between them (drivetrain.ini [AWD]); AWD2: each axle's,
    // and between them a coupling carrying centre_ramp_torque N m per rad/s the axles' speeds part, at most
    // centre_max_torque ([AWD2]). Both split the torque by awd_front_share.
    enum class Drive { Rwd, Fwd, Awd, Awd2 } drive = Drive::Rwd;
    float awd_front_share = 0.5f;            // (drivetrain.ini [AWD] FRONT_SHARE, in percent)
    DiffSpec diff_front, diff_rear, diff_centre; // each driven axle's differential ([DIFFERENTIAL] on a car of one), the centre's
    float centre_ramp_torque = 0, centre_max_torque = 0;
    AidSpec abs, traction_control; // electronics.ini
    EdlSpec edl;
    std::vector<float> gears;                // forward, first gear first
    float reverse = -3.5f, final_drive = 4;
    float clutch_max_torque = 400, gearbox_inertia = 0.02f;
    float autoclutch_min_rpm = 1200, autoclutch_max_rpm = 2000;
    ShiftSpec shift;
    float shift_up_rpm = 0, shift_down_rpm = 0; // [AUTO_SHIFTER]; 0: from the limiter and idle
    // Brakes.
    float brake_max_torque = 2000, brake_front_share = 0.65f, handbrake_torque = 0;
    // Steering.
    float steer_lock = 400, steer_ratio = 15; // degrees of the steering wheel, center to full; over the front wheels' mean
    float steer_rack = 0; // m the rack goes to the car's left as the wheel turns to full left; 0: by the ratio alone
    std::vector<WingSpec> wings;
    std::vector<std::string> notes;
};

// The data files of a car's folder: data.acd unpacked, else the data folder's files. None when it has neither.
std::optional<std::map<std::string, std::string>> car_data_files(const std::string& folder);
// The numbers from those files (tires: the default compound).
CarSpec read_car_spec(const std::map<std::string, std::string>& files, const std::string& name = {});
// The hull from the car folder's collider.kn5, placed as the car's model is. Without one the spec keeps what read_car_spec
// gave it, a box of INERTIA's size.
void read_car_hull(CarSpec& spec, const std::string& folder);
// The same from such a file's bytes; false, and nothing changed, when it has no body in it.
bool set_car_hull(CarSpec& spec, ByteSpan collider);
// How far the hull reaches ahead of the center of gravity and behind it, and to its wider side, m.
struct CarReach {
    double front = 0, back = 0, side = 0;
};
CarReach car_reach(const CarSpec& spec);

} // namespace openac::sim
