#pragma once

// Traffic: cars going about their way along a track's traffic lanes (docs/TRAFFIC.md), moved without the cars' physics.
// Each car plans its way a little ahead (the junctions it takes, by their chances), keeps its distance from the car
// ahead on that way (the intelligent driver model: Treiber, Hennecke and Helbing, 2000), and slows for the bends ahead
// by their radius. Its drivers differ: slow, everyday, brisk, and now and then one far faster than the rest; where
// another lane runs beside its own, a driver changes lanes when that pays and is safe (MOBIL: Kesting, Treiber and
// Helbing, 2007), keeping to the road's slow side and passing on the other (Japan's: keep left, pass on the right).
// Around a focus (the player) cars are put on the lanes out of sight ahead and taken away far behind.
//
// Driving together (docs/MULTIPLAYER.md "Traffic"): each car is run by one player's machine, its owner, the nearest
// player's: there it drives as above among everyone's cars; the other machines have it as told (hear(): its place on its
// lane, its speed, its lamps), carried on along its way at its speed until told again. Each machine puts cars on around
// its own player (none near another player), counting everyone's; one of its own cars a player clearly nearer comes to
// is given to that player (given()), and one far from every player is taken away (gone()).

#include "openac/formats/traffic_lanes.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace openac::traffic {

// The cars traffic is drawn as when none are chosen: the first four of a few everyday cars (their folders' names) that
// `has` says are on the disk; without any of those, the first four of `street` (the player's own everyday cars, there);
// without those either, `driven` (the player's car: a drive always has one). Empty only when all three are.
std::vector<std::string> default_cars(const std::function<bool(const std::string&)>& has, const std::vector<std::string>& street = {},
                                      const std::string& driven = {});

// How close together the traffic is, by name: "light", "normal" or "heavy" as Params::spacing (m of lane to a car); any
// other name normal's.
float density_spacing(const std::string& name);

// A kind of driver: how many of the traffic's are of it, and how they drive.
struct Driver {
    float share = 0;          // of the traffic's drivers (weighed against the shares' sum)
    float top_speed = 0;      // m/s, the speed it wants, give or take half of `spread` of it (spread evenly)
    float spread = 0;
    float accel = 2.5f;       // m/s², at most, pulling away
    float headway = 1.5f;     // s, the time gap it keeps to the car ahead
    float cornering = 0.65f;  // its bends taken at v² = g x this x the radius
    // Changing lanes (MOBIL): how much the cars about it count against its own gain (0: not at all, 1: as much); how
    // strongly it keeps to the slow side (m/s² of gain it gives up to go back, and wants on top to leave it); a driver
    // that `weaves` passes on either side and keeps to neither.
    float politeness = 0.3f, keep_slow = 0.3f;
    bool weaves = false;
};

struct Params {
    // A car placed with a top speed of its own (place()) drives as these say, and changes lanes as an everyday driver.
    float accel = 2.5f;           // m/s², at most, pulling away
    float comfortable_brake = 3;  // m/s², the braking a driver plans for (behind another car)
    float hard_brake = 8.5f;      // m/s², the most a car brakes
    // Bends: taken at v² = g x `cornering` x the radius (a driver's own `cornering` instead); approached braking at
    // `bend_brake`.
    float cornering = 0.65f, bend_brake = 1.5f;
    float headway = 1.5f;         // s, the time gap kept to the car ahead
    // The drivers of the cars the traffic puts on: slow (a lorry's pace), everyday, brisk, and a few far faster.
    std::vector<Driver> drivers = {
        // share, top speed, spread, accel, headway, cornering, politeness, keep_slow, weaves
        {0.15f, 72 / 3.6f, 0.12f, 1.4f, 1.9f, 0.60f, 0.5f, 0.55f, false},
        {0.50f, 90 / 3.6f, 0.16f, 2.2f, 1.5f, 0.65f, 0.3f, 0.35f, false},
        {0.30f, 110 / 3.6f, 0.16f, 2.9f, 1.2f, 0.72f, 0.2f, 0.15f, false},
        {0.05f, 150 / 3.6f, 0.26f, 3.8f, 0.8f, 0.85f, 0.0f, 0.0f, true},
    };
    // Lanes: which side is the slow one (Japan's left; false: the right), and how much slower a driver is content to go
    // for each lane beside it on the fast side (a weaving driver: not at all).
    bool keep_left = true;
    float slow_lane = 0.06f;
    // Changing lanes: the gain (m/s²) it must bring, and the most the car it pulls in front of may have to brake for it;
    // how long the indicator blinks first (s: a driver's own, from this to twice it; a weaving driver's half); how long
    // the change takes (s, at a standstill and from 30 m/s on, in proportion between); how long after one before the next
    // is weighed (s).
    float change_gain = 0.2f, change_brake = 4;
    float change_signal = 1.0f;
    float change_time_slow = 4.0f, change_time_fast = 2.6f;
    float change_rest = 4;
    // Lanes beside each other: another lane's point going the same way (within 30 degrees), between these across (m)
    // and within a metre up or down. The lane beside must stay beside at least `change_run` m on to be changed onto, and
    // no change is begun within `change_before_junction` m before a junction the car has decided on.
    float beside_near = 2.5f, beside_far = 5.5f;
    float change_run = 250, change_before_junction = 30;
    float standstill_gap = 3;     // m, bumper to bumper, stopped
    float car_length = 4.5f;      // m
    float look_ahead = 250;       // m, how far a car plans its way and looks for bends and cars
    // Around the focus: cars put on the lanes from `spawn_near` to `spawn_far` away, taken away past `despawn`, one for
    // every `spacing` metres of lane within `despawn`, at most `max_cars`. Either changed as it runs (a density changed in
    // the pause screen): more are put on as ever; with fewer wanted, the farthest it put on itself past `spawn_near` taken
    // away, one each half a second.
    float spawn_near = 400, spawn_far = 800, despawn = 1000;
    // The first time (nothing on the roads yet, the drive just started): from this near, out to `despawn`, all at once.
    float first_near = 60;
    float spacing = 120;
    int max_cars = 60;
};

// Others the traffic keeps behind and changes lanes round, as it does the player's car: a wreck, a loose car.
struct Obstacle {
    std::array<float, 3> position{}, velocity{};
};

// Another player driving together, as this machine knows their car.
struct OtherPlayer {
    int id = 0;
    std::array<float, 3> position{}, velocity{};
};

// What the traffic is put around: the player's place and how it moves. The traffic keeps behind the player's car too
// (`solid`), whichever way it faces: a car whose way ahead passes within 2.2 m of it; and behind `others` alike (solid
// or not). Only the focus puts cars on and takes them away. `players`: the others driving together (their cars kept
// behind as the player's): no car put on near them, ours given to one clearly nearer, ours taken away only far from all.
struct Focus {
    std::array<float, 3> position{}, velocity{};
    bool solid = true;
    std::vector<Obstacle> others;
    std::vector<OtherPlayer> players;
};

struct Car {
    uint32_t id = 0;
    int kind = 0;                        // which of the traffic's cars it is drawn as (a number for the caller to use)
    std::array<float, 3> position{};     // on its lane (or between two, changing): its middle, as high as the lane runs
    std::array<float, 3> forward{0, 0, 1};
    float camber = 0;                    // the road's lean here, radians
    float speed = 0;                     // m/s
    float top_speed = 0;                 // m/s, the speed it wants on a lane with none beside it on the fast side
    float accel = 0;                     // m/s², this step
    TrafficLanes::Signal signal = TrafficLanes::Signal::none;
    bool braking = false;
    bool hazards = false;                // stopped a while after being hit (bump())
    bool spawned = false;                // put on by the traffic around the focus (not place()d by hand)
    double hold_until = 0;               // the traffic's clock till which it stays stopped
    int lane = 0, point = 0;             // the lane point it last passed

    // Its driver: which of Params::drivers (-1: placed with a top speed of its own, driving as the Params say), and how.
    int driver = -1;
    float pull = 2.5f, headway = 1.5f, politeness = 0.3f, keep_slow = 0.35f;
    float grip = 1;                      // its bends' speed against the Params' (the square root of the cornering's ratio)
    float signal_lead = 1;               // s, how long it signals before a lane change
    bool weaves = false;
    // A lane change: the side it is about to change to and when (signalling till then); then, under way, from where it
    // was (`change_from`: against where its new lane's way had it) it comes over from `change_start` to `change_until`.
    int change_to = 0;                   // -1 left, +1 right, 0 none
    double change_at = 0;
    std::array<float, 3> change_from{};
    double change_start = -1, change_until = -1;
    double next_choice = 0;              // the traffic's clock when it next weighs a lane change
    int changes = 0;                     // lane changes it made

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

    // Driving together: whose machine runs it (-1: ours, stepped here; else that player's, carried on as told), when it
    // was last told (the traffic's clock), and what told it moved it by, blended out (m, from `heard_at`).
    int owner = -1;
    double heard = 0, heard_at = 0;
    std::array<float, 3> heard_error{};
    // Ours: something the others should hear of at once (a lane change begun, onto another lane, braking, hazards, a
    // signal); cleared by the caller once told.
    bool news = false;
    uint32_t told_key = 0; // (what news is weighed against)
};

// A car as its owner tells the others (wire-neutral: net/traffic_wire.h packs it). Its driver only when given.
struct Told {
    uint32_t id = 0;
    int point = 0;       // the lane point it last passed (the traffic's own numbering, the same lanes everywhere)
    float along = 0;     // m past it, along its way
    float speed = 0;     // m/s
    bool braking = false, hazards = false;
    TrafficLanes::Signal signal = TrafficLanes::Signal::none;
    // A lane change under way: where it came from against its new lane, how far through (0..1) and how long it takes.
    bool changing = false;
    std::array<float, 3> change_from{};
    float change_done = 0, change_span = 0;
    // Given to another player: its driver, to drive on as it did.
    int driver = -1;
    float top_speed = 0, pull = 2.5f, headway = 1.5f, politeness = 0.3f, keep_slow = 0.35f, grip = 1, signal_lead = 1;
    bool weaves = false;
};

class Traffic {
public:
    // `first_id`: the ids it gives its cars start after it (driving together: each player's own, the player's number
    // times 2^24, so no two machines give one id).
    explicit Traffic(const TrafficLanes& lanes, Params params = {}, uint32_t seed = 1, uint32_t first_id = 0);

    // Moves the cars on by `dt` seconds; with a focus, puts cars on and takes them away around it.
    void step(double dt, const Focus* focus = nullptr);
    // A car put on lane `lane`'s point `point` at `speed`: with a top speed `top` of its own (driving as the Params say),
    // or (0) one of the drivers, by their shares; its id.
    uint32_t place(int lane, int point, float speed, float top = 0);
    // Car `id` taken out of the traffic at once.
    void remove(uint32_t id);
    // Car `id` hit: its speed along its way now `speed`; if it was a hit (`stop`), it stops and stays stopped, hazards on,
    // 1 to 3 s (AssettoServer's defaults), then drives on.
    void bump(uint32_t id, float speed, bool stop);
    void clear() { cars_.clear(), filled_ = false; }

    // Driving together. Car `c` (ours) as told to the others, `driver` with its driver (given to another player).
    Told tell(const Car& c, bool driver = false) const;
    // A car of player `owner`'s as told `age` s ago (the time since it was told, by the session's clock): put on or set
    // where it is now. Its owner -1: given to us, from here on ours (its driver as told).
    void hear(const Told& t, int owner, double age);
    // Our cars given to another player at the last steps (each with whom), and those taken away (gone far from every
    // player): for the caller to tell; emptied by the call.
    std::vector<std::pair<int, Told>> given();
    std::vector<uint32_t> gone();
    // Our cars to tell the others: all of them, or those with news since the last; their news cleared.
    std::vector<Told> to_tell(bool all);
    const Car* car(uint32_t id) const;
    // Cars of another player not told of in this long are dropped (their owner gone, or out of reach), s.
    static constexpr double kHeardFor = 3;
    // A player gone: their cars ours from here on (each a driver of its own, as one put on).
    void adopt(int owner);
    // Car `id` taken out (remove()) and not put back by what is told of it for a while (told before it went).
    void forget(uint32_t id);
    // The lanes, as a number every machine with the same lanes gets (lane points' count and places).
    uint32_t signature() const;

    const std::vector<Car>& cars() const { return cars_; }
    const Params& params() const { return params_; }
    Params& params() { return params_; }
    size_t points() const { return points_.size(); }
    // The traffic's own idea of how many cars there should be around the focus, at the last step.
    int wanted() const { return wanted_; }
    // The most it would want anywhere (each cell of its grid's middle a focus), without `max_cars`: as many as it can draw.
    int most_wanted() const;
    // How many lanes end on another lane without being joined on, and go on onto it.
    int ends_carried_on() const { return ends_carried_on_; }
    // Lane points with a lane beside them that may be changed onto, and the lane changes made so far.
    size_t points_beside() const { return points_beside_; }
    size_t lane_changes() const { return lane_changes_; }
    // Which way the lanes' right is: from the junctions' signals (the votes for up x forward pointing right, and left)
    // when they agree clearly, else from the side the oncoming lanes are on (the fast lanes' side): the lane points
    // whose nearest lane coming the other way is on the side up x forward points to, and on the other.
    int handed_votes_right() const { return votes_right_; }
    int handed_votes_left() const { return votes_left_; }
    int oncoming_cross() const { return oncoming_cross_; }
    int oncoming_other() const { return oncoming_other_; }
    bool cross_is_right() const { return cross_is_right_; }
    // Lanes beside car `c` on the fast side (Params::keep_left), one after another (up to 3); 0: the fast lane.
    int lanes_faster(const Car& c) const;
    int lanes_slower(const Car& c) const; // (and on the slow side)

private:
    struct Point {
        std::array<float, 3> position{};
        float camber = 0;
        float bend_speed = 0; // m/s, the most here for the bend (its radius smoothed over its neighbours)
        float limit = 0;      // m/s, the road's speed limit here (0: none)
        int lane = 0, index = 0;
        int next = -1;        // the point after it on its lane (or the joined end, or the first for a loop); -1 none
        int prev = -1;
        int first_branch = -1, branches = 0; // its junctions in branches_
        // The lanes beside it going its way (a point of each, nearest across), and how far on each stays beside (m);
        // -1: none.
        int left = -1, right = -1;
        float run_left = -1, run_right = -1;
        uint8_t faster = 0, slower = 0; // lanes beside it on the fast and slow sides, one after another (up to 3)
    };
    struct Branch {
        int to = 0;
        float chance = 1;
        int junction = 0;
    };
    // Who is about a place on a lane: the nearest car ahead and behind it (gaps bumper to bumper, speeds).
    struct Around {
        double ahead_gap = 1e9, behind_gap = 1e9;
        float ahead_speed = 0, behind_speed = 0;
        const Car* behind = nullptr;  // the one behind, a traffic car (else the player or an obstacle, or none)
        bool beside = false;          // a car there now, side by side
    };

    void plan(Car& c);
    double gap_ahead(const Car& c, float& leader_speed) const;
    float bend_brake(const Car& c) const;
    float want_speed(const Car& c) const;
    // The most car `c` goes at `point`: its bend's speed, and with a speed limit there its driver's speed scaled from an
    // everyday driver's (90 km/h) to the limit.
    float most_at(const Car& c, int point) const;
    float idm(const Car& c, float v, float v0, double gap, float lead_v) const;
    Around around(int point, double along, const Car* self) const;
    void choose_lane(Car& c, float gap_now, float lead_now);
    void change_lane(Car& c);
    void find_beside();
    void pose(Car& c) const;
    void roll_driver(Car& c);
    void spawn_around(const Focus& f, double dt);
    float roll();

    const TrafficLanes& lanes_;
    Params params_;
    std::vector<Point> points_;
    std::vector<Branch> branches_;
    std::vector<int> lane_first_; // each lane's first point
    std::vector<Car> cars_;
    uint32_t next_id_ = 1;
    std::vector<std::pair<int, Told>> given_;
    std::vector<uint32_t> gone_;
    std::vector<std::pair<uint32_t, double>> forgotten_; // (ids, when)
    void hand_over(const Focus& f);
    uint64_t rng_;
    int wanted_ = 0;
    double time_ = 0; // s, the traffic's clock
    int ends_carried_on_ = 0;
    size_t points_beside_ = 0, lane_changes_ = 0;
    int votes_right_ = 0, votes_left_ = 0, oncoming_cross_ = 0, oncoming_other_ = 0;
    bool cross_is_right_ = false; // up x forward points to the lane's right (in the tracks' world it points left)
    double spawn_wait_ = 0;
    bool filled_ = false; // the first time's cars put on
    double step_ = 1.5; // m, the lanes' points apart on average
    // Points by place: a grid of 100 m cells over X and Z, for putting cars on.
    float grid_x0_ = 0, grid_z0_ = 0;
    int grid_w_ = 0, grid_h_ = 0;
    std::vector<int> cell_first_, cell_points_;
    // Which cars are heading for each point (filled each step).
    std::vector<int> heading_first_, heading_next_;
    // The player's car (when solid) and the obstacles, this step.
    std::vector<Obstacle> stand_ins_;
};

} // namespace openac::traffic
