#pragma once

// Traffic: cars going about their way along a track's traffic lanes (docs/TRAFFIC.md), moved without the cars' physics.
// Each car plans its way a little ahead (the junctions it takes, by their chances), keeps its distance from the car
// ahead on that way (the intelligent driver model: Treiber, Hennecke and Helbing, 2000), and slows for the bends ahead
// by their radius. Around a focus (the player) cars are put on the lanes out of sight ahead and taken away far behind.

#include "openac/formats/traffic_lanes.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace openac::traffic {

// The cars traffic is drawn as when none are chosen: the first four of a few everyday cars (their folders' names) that
// `has` says the install has.
std::vector<std::string> default_cars(const std::function<bool(const std::string&)>& has);

// How close together the traffic is, by name: "light", "normal" or "heavy" as Params::spacing (m of lane to a car); any
// other name normal's.
float density_spacing(const std::string& name);

struct Params {
    // A car's own top speed: `top_speed` give or take half of `speed_spread` of it (spread evenly), m/s.
    float top_speed = 80 / 3.6f, speed_spread = 0.15f;
    float accel = 2.5f;           // m/s², at most, pulling away
    float comfortable_brake = 3;  // m/s², the braking a driver plans for (behind another car)
    float hard_brake = 8.5f;      // m/s², the most a car brakes
    // Bends: taken at v² = g x `cornering` x the radius; approached braking at `bend_brake`.
    float cornering = 0.65f, bend_brake = 1.5f;
    float headway = 1.5f;         // s, the time gap kept to the car ahead
    float standstill_gap = 3;     // m, bumper to bumper, stopped
    float car_length = 4.5f;      // m
    float look_ahead = 250;       // m, how far a car plans its way and looks for bends and cars
    // Around the focus: cars put on the lanes from `spawn_near` to `spawn_far` away, taken away past `despawn`, one for
    // every `spacing` metres of lane within `despawn`, at most `max_cars`.
    float spawn_near = 400, spawn_far = 800, despawn = 1000;
    // The first time (nothing on the roads yet, the drive just started): from this near, out to `despawn`, all at once.
    float first_near = 60;
    float spacing = 120;
    int max_cars = 60;
};

// What the traffic is put around: the player's place and how it moves. The traffic keeps behind the player's car too
// (`solid`), whichever way it faces: a car whose way ahead passes within 2.2 m of it.
struct Focus {
    std::array<float, 3> position{}, velocity{};
    bool solid = true;
};

struct Car {
    uint32_t id = 0;
    int kind = 0;                        // which of the traffic's cars it is drawn as (a number for the caller to use)
    std::array<float, 3> position{};     // on its lane: its middle, as high as the lane runs
    std::array<float, 3> forward{0, 0, 1};
    float camber = 0;                    // the road's lean here, radians
    float speed = 0, top_speed = 0;      // m/s
    float accel = 0;                     // m/s², this step
    TrafficLanes::Signal signal = TrafficLanes::Signal::none;
    bool braking = false;
    bool hazards = false;                // stopped a while after being hit (bump())
    double hold_until = 0;               // the traffic's clock till which it stays stopped
    int lane = 0, point = 0;             // the lane point it last passed

    // Its way: the points ahead, from the one it last passed, with the distance of each along the way.
    struct Step {
        int point = 0;
        double odometer = 0;  // its odometer there
        int junction = -1;    // a junction from here that it decided on (taken or not), else -1
        bool taken = false;
    };
    std::vector<Step> way;
    double odometer = 0;      // metres driven
    // The last junction's signal, kept on until this odometer.
    TrafficLanes::Signal signal_after = TrafficLanes::Signal::none;
    double signal_after_until = 0;
};

class Traffic {
public:
    explicit Traffic(const TrafficLanes& lanes, Params params = {}, uint32_t seed = 1);

    // Moves the cars on by `dt` seconds; with a focus, puts cars on and takes them away around it.
    void step(double dt, const Focus* focus = nullptr);
    // A car put on lane `lane`'s point `point` at `speed` (its top speed `top`, or its own when 0); its id.
    uint32_t place(int lane, int point, float speed, float top = 0);
    // Car `id` hit: its speed along its way now `speed`; if it was a hit (`stop`), it stops and stays stopped, hazards on,
    // 1 to 3 s (AssettoServer's defaults), then drives on.
    void bump(uint32_t id, float speed, bool stop);
    void clear() { cars_.clear(), filled_ = false; }

    const std::vector<Car>& cars() const { return cars_; }
    const Params& params() const { return params_; }
    Params& params() { return params_; }
    size_t points() const { return points_.size(); }
    // The traffic's own idea of how many cars there should be around the focus, at the last step.
    int wanted() const { return wanted_; }
    // How many lanes end on another lane without being joined on, and go on onto it.
    int ends_carried_on() const { return ends_carried_on_; }

private:
    struct Point {
        std::array<float, 3> position{};
        float camber = 0;
        float bend_speed = 0; // m/s, the most here for the bend (its radius smoothed over its neighbours)
        int lane = 0, index = 0;
        int next = -1;        // the point after it on its lane (or the joined end, or the first for a loop); -1 none
        int prev = -1;
        int first_branch = -1, branches = 0; // its junctions in branches_
    };
    struct Branch {
        int to = 0;
        float chance = 1;
        int junction = 0;
    };

    void plan(Car& c);
    double gap_ahead(const Car& c, float& leader_speed) const;
    float bend_brake(const Car& c) const;
    void pose(Car& c) const;
    void spawn_around(const Focus& f, double dt);
    float roll();

    const TrafficLanes& lanes_;
    Params params_;
    std::vector<Point> points_;
    std::vector<Branch> branches_;
    std::vector<int> lane_first_; // each lane's first point
    std::vector<Car> cars_;
    uint32_t next_id_ = 1;
    uint64_t rng_;
    int wanted_ = 0;
    double time_ = 0; // s, the traffic's clock
    int ends_carried_on_ = 0;
    double spawn_wait_ = 0;
    bool filled_ = false; // the first time's cars put on
    double step_ = 1.5; // m, the lanes' points apart on average
    // Points by place: a grid of 100 m cells over X and Z, for putting cars on.
    float grid_x0_ = 0, grid_z0_ = 0;
    int grid_w_ = 0, grid_h_ = 0;
    std::vector<int> cell_first_, cell_points_;
    // Which cars are heading for each point (filled each step).
    std::vector<int> heading_first_, heading_next_;
    // The player's car, this step: where, and how fast along the way of the car behind it.
    bool player_ = false;
    std::array<float, 3> player_at_{}, player_velocity_{};
};

} // namespace openac::traffic
