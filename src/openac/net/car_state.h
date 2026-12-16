#pragma once
// A player's car as the other machines know it (docs/MULTIPLAYER.md "The players' cars"): its state as its own machine
// sends it 30 times a second, and where the others draw it now, predicted from the newest state by its age on the session
// clock, the change each new one brings blended out.

#include "openac/sim/car_sim.h"
#include "openac/sim/contact.h"

#include "base/bytes.h"

#include <array>
#include <optional>
#include <vector>

namespace openac::net {

// What a car's machine sends of it.
struct CarSnapshot {
    double time = 0; // ms on the session clock, when it was taken
    sim::V3 position, velocity, angular_velocity;
    sim::Quat rotation;
    double steer = 0, throttle = 0, brake = 0, clutch = 0, handbrake = 0; // the driver's
    int gear = 0;
    double rpm = 0, boost = 0;
    bool lights = false, horn = false;
    struct Wheel {
        double omega = 0;  // rad/s
        double travel = 0; // m
        double steer = 0;  // rad
        double load = 0;   // N
        double slip_ratio = 0, slip_angle = 0;
        int surface = -1;  // the track's surface (the same track on every machine)
        bool contact = false;
    };
    std::array<Wheel, 4> wheels;
};

// Its bytes, 103: positions as floats (a millimetre 10 km out), the rest in fixed steps fine enough for
// drawing and sound (docs/MULTIPLAYER.md has the table).
constexpr size_t kSnapshotBytes = 103;
gt3r::Bytes pack(const CarSnapshot& s);
std::optional<CarSnapshot> unpack(gt3r::ByteSpan d);

// The snapshot of a car as it is now.
CarSnapshot snapshot(const sim::CarSim& car, const sim::Controls& controls, bool lights, double time);

// Another player's car where it is now.
class RemoteCar {
public:
    // How long a state is carried on by its speed, at most (s): a car not heard from longer stands where that left it.
    static constexpr double kCarryMax = 0.5;
    // A new state's difference from what was shown blends out with this time constant (s); one further off than kSnapAt
    // (m) is taken at once.
    static constexpr double kBlend = 0.05, kSnapAt = 5;

    // A snapshot that came at `now` (session ms). An older one than the newest is dropped.
    void receive(const CarSnapshot& s, double now);
    bool known() const { return have_; }
    const CarSnapshot& newest() const { return newest_; }
    // The car's state at session time `t` (ms): moved on from the newest state by its velocities, plus what is left of
    // the last blend and what touches here did to it. Its wheels' turn accumulates from call to call.
    sim::CarState at(double t);
    // A touch here changed its speed at session time `t` (touch_remote). Kept on top of what it is carried on by until a
    // state of its own machine's taken kNudgeKept after the touch comes (which has that machine's own answer to it): else
    // it would stand like a wall against ours for the touch's few steps.
    static constexpr double kNudgeKept = 30; // ms
    void nudge(const sim::V3& velocity, const sim::V3& turning, double t);

private:
    struct Pose {
        sim::V3 position;
        sim::Quat rotation;
    };
    Pose carried(double t) const; // the newest state moved on to t
    bool have_ = false;
    CarSnapshot newest_;
    sim::V3 error_position_;
    sim::Quat error_rotation_; // shown = error * carried
    double error_at_ = 0;
    std::array<double, 4> turn_{};
    double last_t_ = 0;
    struct Nudge {
        double time;
        sim::V3 velocity, turning;
    };
    std::vector<Nudge> nudges_;
    sim::V3 nudged_; // the nudges' travel so far
};

// One physics step's touch between our car and another player's as predicted (`theirs`, its state set from
// RemoteCar::at): the two parted as any two cars are (sim::solve), but only ours keeps what that did; theirs is its own
// machine's to part, and is set again from the prediction. `hit`: the touch is told to our car as a hit (its first after
// a while). The touch's approach, m/s (0: none; below 0: they don't touch).
// `remote`: theirs, which keeps what the touch did to it (RemoteCar::nudge) at session time `t` (ms).
double touch_remote(sim::CarSim& mine, sim::CarSim& theirs, RemoteCar& remote, double t, bool hit);

} // namespace openac::net
