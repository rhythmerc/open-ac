// The simulation (sim/*): a car's numbers read from its data files, the track's surfaces and ray casts, and a car
// driven on flat ground: settling, launching, braking, turning. The car is put together here (numbers of our own,
// in the range of a small road car); no file of a real car is needed.

#include "small_car.h"
#include "test_framework.h"

#include "openac/sim/car_sim.h"
#include "openac/sim/car_spec.h"
#include "openac/formats/ac/kn5.h"
#include "openac/formats/ac/kn5_write.h"
#include "openac/formats/ac/track.h"
#include "openac/sim/pad_steering.h"
#include "openac/sim/start_place.h"
#include "openac/sim/track_collision.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

using namespace openac;
using namespace openac::sim;

namespace {

CarSpec small_car() { return read_car_spec(small_car_files(), "small"); }

void run(CarSim& car, const Controls& c, double seconds) {
    for (int i = 0, n = int(seconds / CarSim::kStep); i < n; ++i) car.step(c);
}

} // namespace

TEST(sim_car_spec_reads_the_files) {
    const CarSpec c = small_car();
    CHECK(c.notes.empty());
    for (const std::string& n : c.notes) std::printf("  note: %s\n", n.c_str());
    CHECK(c.mass == 1000);
    CHECK(c.front.tyre.name == "Sticky"); // the default compound's sections
    CHECK(c.drive == CarSpec::Drive::Fwd);
    CHECK(c.gears.size() == 5 && c.gears[0] == 3.5f);
    CHECK(c.torque.size() == 6);
    CHECK(c.wings.size() == 1 && c.wings[0].cd.size() == 2);
    CHECK(std::fabs(c.cg_front - 0.6f) < 1e-6f);
    CHECK(c.steer_lock == 450 && c.steer_ratio == 15);
    auto files = small_car_files();
    // A negative ratio (32 of the install's cars) turns the wheels by its size.
    files["car.ini"] = "[CONTROLS]\nSTEER_LOCK=450\nSTEER_RATIO=-16\n";
    CHECK(read_car_spec(files).steer_ratio == 16);
    files = small_car_files();
    files.erase("brakes.ini");
    CHECK(!read_car_spec(files).notes.empty());
}

TEST(sim_surfaces_and_casts) {
    std::vector<Surface> s;
    read_surfaces("[SURFACE_0]\nKEY=ROAD\nFRICTION=1\n[SURFACE_1]\nKEY=GRASS\nFRICTION=0.6\nIS_VALID_TRACK=0\n", s);
    read_surfaces("[SURFACE_0]\nKEY=ROADB\nFRICTION=0.95\n[SURFACE_1]\nKEY=GRASS\nFRICTION=0.5\n"
                  "[SURFACE_2]\nKEY=KERB\nVIBRATION_GAIN=1.0\nVIBRATION_LENGTH=1.5\n", s);
    CHECK(s.size() == 4 && s[3].vibration_gain == 1.0f && s[3].vibration_length == 1.5f && s[0].vibration_gain == 0.0f);
    TrackCollision t(s);
    CHECK(t.surface_of_name("1ROAD") >= 0 && t.surface(t.surface_of_name("1ROAD")).key == "ROAD");
    CHECK(t.surface(t.surface_of_name("12ROADB005")).key == "ROADB"); // the longest key that fits
    CHECK(t.surface(t.surface_of_name("3GRASS")).friction == 0.5f);   // the later file's
    CHECK(t.surface(t.surface_of_name("07WALL002")).wall);
    CHECK(t.surface_of_name("ROAD") < 0);
    CHECK(t.surface_of_name("12") < 0);
    CHECK(t.surface_of_name("1TREE") < 0);
    const int road = t.surface_of_name("1ROAD");
    t.add_triangle({-10, 1, -10}, {10, 1, -10}, {-10, 1, 10}, road);
    t.add_triangle({10, 1, -10}, {10, 1, 10}, {-10, 1, 10}, road);
    t.build();
    const auto hit = t.cast({3, 5, 7}, {0, -1, 0}, 10);
    CHECK(hit && std::fabs(hit->distance - 4) < 1e-9 && hit->normal.y > 0.99 && hit->surface == road);
    CHECK(!t.cast({3, 5, 7}, {0, -1, 0}, 3));
    CHECK(!t.cast({30, 5, 7}, {0, -1, 0}, 10));
}

// A mesh named digits and then a name holding a key further on is physical, as the key it holds; one that goes on
// with a key takes that one.
TEST(sim_mesh_holding_a_key_further_on_is_physical) {
    std::vector<Surface> s;
    read_surfaces("[SURFACE_0]\nKEY=PITS\nIS_PITLANE=1\n[SURFACE_1]\nKEY=CNCPTS\n[SURFACE_2]\nKEY=KERB\n[SURFACE_3]\nKEY=GRAVEL\n", s);
    const TrackCollision t(s);
    CHECK(t.surface_of_name("16CNC_PITS") >= 0 && t.surface(t.surface_of_name("16CNC_PITS")).key == "PITS");
    CHECK(t.surface(t.surface_of_name("06RDGRAVEL008")).key == "GRAVEL");
    CHECK(t.surface(t.surface_of_name("2KERB_PITS")).key == "KERB"); // (the key it goes on with first)
    CHECK(t.surface(t.surface_of_name("3CNCPTS1")).key == "CNCPTS");
    CHECK(t.surface(t.surface_of_name("07WALL002")).wall);
    CHECK(t.surface_of_name("CNC_PITS") < 0); // (no digits)
    CHECK(t.surface_of_name("1TREE") < 0);
}

namespace {

ac::Kn5::Node kn5_place(const std::string& name, float x, float y, float z) {
    ac::Kn5::Node n;
    n.name = name, n.parent = 0;
    n.matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    return n;
}

// A level square of ground from (x0, y, z0) to (x1, y, z1).
ac::Kn5::Node kn5_floor(const std::string& name, float x0, float x1, float y, float z0, float z1) {
    ac::Kn5::Node n;
    n.kind = ac::Kn5::Node::Mesh, n.name = name, n.parent = 0, n.renderable = false;
    for (const auto& [x, z] : {std::pair{x0, z0}, {x0, z1}, {x1, z0}, {x1, z1}}) {
        ac::Kn5::Vertex v{};
        v.pos[0] = x, v.pos[1] = y, v.pos[2] = z, v.normal[1] = 1;
        n.vertices.push_back(v);
    }
    n.indices = {0, 1, 2, 2, 1, 3};
    return n;
}

// A made-up track's model: pit boxes on a floor named 16CNC_PITS (the key PITS further on in its name, as Brands
// Hatch's are), AC_PIT_0 2 m over it; AC_PIT_1 over a gap beside it; a road (1ROAD) further on with the grid's first
// place on it; a timing line's place over the gap, nearer than any.
ac::Kn5 pit_track() {
    ac::Kn5 m;
    ac::Kn5::Material mt;
    mt.name = "phys", mt.shader = "ksPerPixel";
    m.materials = {mt};
    ac::Kn5::Node root;
    root.name = "root";
    m.nodes.push_back(root);
    m.nodes.push_back(kn5_floor("16CNC_PITS", -10, 10, 0, -5, 5));
    m.nodes.push_back(kn5_floor("1ROAD", 40, 80, 0.5f, -5, 5));
    m.nodes.push_back(kn5_place("AC_PIT_0", 0, 2, 0));
    m.nodes.push_back(kn5_place("AC_PIT_1", 25, 2, 0));
    m.nodes.push_back(kn5_place("AC_TIME_0_L", 22, 0, 0));
    m.nodes.push_back(kn5_place("AC_START_0", 60, 0.6f, 0));
    return ac::Kn5::parse(ac::write_kn5(m));
}

} // namespace

// The car put at a pit box 2 m over its floor (a mesh holding the key PITS past the start of its name) stands on the
// floor and stays there.
TEST(sim_car_stands_in_a_pit_box_over_its_floor) {
    std::vector<Surface> s;
    read_surfaces("[SURFACE_0]\nKEY=PITS\nIS_PITLANE=1\n[SURFACE_1]\nKEY=CNCPTS\n", s);
    read_surfaces("[SURFACE_0]\nKEY=ROAD\n", s);
    const ac::Kn5 model = pit_track();
    TrackCollision ground(s);
    std::vector<std::string> notes;
    ground.add_model(model, {0, 0, 0}, notes);
    ground.build();
    CHECK(notes.empty());
    const std::vector<ac::TrackPlace> places = ac::track_places(model);
    const auto pit = std::find_if(places.begin(), places.end(), [](const ac::TrackPlace& p) { return p.name == "AC_PIT_0"; });
    CHECK(pit != places.end());
    const auto at = pit->position();
    const auto hit = ground_under(ground, {at[0], at[1], at[2]});
    CHECK(hit && std::fabs(hit->point.y) < 1e-6 && ground.surface(hit->surface).pitlane);
    if (!hit) return;
    CarSim car(small_car(), ground);
    car.place(hit->point, {0, 0, 1});
    run(car, {}, 2);
    CHECK(std::fabs(car.state().position.y - car.rest_height()) < 0.02);
    for (const WheelState& w : car.state().wheels) CHECK(w.contact);
}

// A starting place with no ground under it gives way to the nearest starting place with ground (a timing line's place
// is not one); one with ground is kept; on no ground at all, none.
TEST(sim_start_without_ground_gives_way_to_the_nearest_with) {
    std::vector<Surface> s;
    read_surfaces("[SURFACE_0]\nKEY=PITS\n[SURFACE_1]\nKEY=ROAD\n", s);
    const ac::Kn5 model = pit_track();
    TrackCollision ground(s);
    std::vector<std::string> notes;
    ground.add_model(model, {0, 0, 0}, notes);
    ground.build();
    const std::vector<ac::TrackPlace> places = ac::track_places(model);
    const auto named = [&](const char* name) {
        return &*std::find_if(places.begin(), places.end(), [&](const ac::TrackPlace& p) { return p.name == name; });
    };
    CHECK(is_start_place("AC_PIT_12") && is_start_place("AC_HOTLAP_START_0") && is_start_place("AC_START_3"));
    CHECK(!is_start_place("AC_TIME_0_L"));
    int looked = 0;
    const auto ready = [&](const V3&) { ++looked; };
    CHECK(start_with_ground(places, *named("AC_PIT_1"), ground, ready) == named("AC_PIT_0"));
    CHECK(looked == 2);
    CHECK(start_with_ground(places, *named("AC_START_0"), ground) == named("AC_START_0"));
    TrackCollision nothing(s);
    nothing.build();
    CHECK(start_with_ground(places, *named("AC_PIT_0"), nothing) == nullptr);
}

TEST(sim_car_settles) {
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 3);
    const CarState& s = car.state();
    CHECK(car.speed() < 0.02);
    CHECK(std::fabs(s.position.y - car.rest_height()) < 0.02);
    const V3 up = s.rotation.matrix().column(1);
    CHECK(up.y > 0.9999);
    for (const WheelState& w : s.wheels) CHECK(w.contact && std::fabs(w.travel) < 0.01);
    double load = 0;
    for (const WheelState& w : s.wheels) load += w.load;
    CHECK(std::fabs(load - 1000 * 9.81) < 50);
    CHECK(s.wheels[0].load > s.wheels[2].load); // 60% on the front
}

namespace {
// A road, and what stands on it, as the model of an open-wheeler (its body 1 m wide, between its wheels) meets it.
struct RailRoad {
    TrackCollision ground{{{"ROAD", 1.0f}}};
    RailRoad() { quad({-20, 0, -50}, {20, 0, -50}, {20, 0, 500}, {-20, 0, 500}, 0); }
    void quad(const V3& a, const V3& b, const V3& c, const V3& d, int surface) { ground.add_triangle(a, b, c, surface), ground.add_triangle(a, c, d, surface); }
    static CarSpec open_wheeler() {
        auto files = small_car_files();
        const std::string wide = "INERTIA=1.7,", narrow = "INERTIA=1.0,";
        files["car.ini"].replace(files["car.ini"].find(wide), wide.size(), narrow);
        return read_car_spec(files, "open");
    }
};
} // namespace

// A kerb 5 cm high under its wheels is rolled onto.
TEST(sim_car_rolls_onto_a_kerb) {
    RailRoad road;
    for (const double x : {-0.725, 0.725}) road.quad({x - 0.1, 0.05, 10}, {x + 0.1, 0.05, 10}, {x + 0.1, 0.05, 500}, {x - 0.1, 0.05, 500}, 0);
    road.ground.build();
    CarSim car(RailRoad::open_wheeler(), road.ground);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 1);
    car.set_motion({0, 0, 20}, {});
    double highest = 0;
    for (int i = 0, n = int(2 / CarSim::kStep); i < n; ++i) car.step({}), highest = std::max(highest, car.state().position.y);
    CHECK(highest > car.rest_height() + 0.03 && highest < car.rest_height() + 0.1);
}

// Thrown at a rail (0.7 m high with a top, or a tall face alone, as the Nordschleife's), its wheels end on their side of
// it (of the tall one never past it), it is not thrown up, and it drives away after. (Its body stopped at its own sides and the wheels went
// through; there they stood on the rail's face, which held the car in it.)
TEST(sim_car_is_not_caught_in_a_rail) {
    for (const bool topped : {true, false})
        for (const double degrees : {10.0, 30.0, 60.0})
            for (const double lean : {0.0, 0.03}) { // (the face leaning over the road by so much of its height)
                RailRoad road;
                const double x = 3, high = topped ? 0.7 : 1.2, over = x - lean * high;
                const int wall = 1;
                road.quad({x, 0, -50}, {over, high, -50}, {over, high, 500}, {x, 0, 500}, wall);
                if (topped) road.quad({over, high, -50}, {over + 0.3, high, -50}, {over + 0.3, high, 500}, {over, high, 500}, wall);
                road.ground.build();
                CarSim car(RailRoad::open_wheeler(), road.ground);
                const double a = degrees * 3.14159265 / 180;
                const V3 way{std::sin(a), 0, std::cos(a)};
                car.place({0, 0, 0}, way);
                run(car, {}, 0.5);
                car.set_motion(way * (topped ? 20 : 30), {}); // (faster at the low one, this car goes over it)
                double rose = 0, past = 0;
                Controls c;
                c.brake = 1;
                for (int i = 0, n = int(5 / CarSim::kStep); i < n; ++i) {
                    car.step(c);
                    rose = std::max(rose, car.state().velocity.y);
                    for (const WheelState& w : car.state().wheels)
                        if (!topped || i == n - 1) past = std::max(past, w.hub.x - x); // (kicked up, one may be over the low rail for a moment)
                }
                CHECK(rose < 4 && past < 0.05 && car.speed() < 0.1);
                double away = 0;
                const CarState rest = car.state();
                for (const int gear : {-1, 1}) {
                    car.set_state(rest);
                    Controls go;
                    go.throttle = 0.5, go.select_gear = gear, go.auto_shift = false;
                    for (int i = 0, n = int(4 / CarSim::kStep); i < n; ++i) car.step(go), go.select_gear = Controls::kKeepGear;
                    away = std::max(away, length(car.state().position - rest.position));
                }
                CHECK(away > 3);
            }
}

namespace {
// A plane rising ahead (+z) by `grade` (rise over run), with one surface: for tests.
class SlopeGround : public Ground {
public:
    explicit SlopeGround(double grade) : grade_(grade) {}
    std::optional<RayHit> cast(const V3& o, const V3& d, double max) const override {
        // y = grade × z: the normal (0, 1, -grade), normalized.
        const V3 n = V3{0, 1, -grade_} / std::sqrt(1 + grade_ * grade_);
        const double dn = dot(d, n);
        if (std::fabs(dn) < 1e-12) return std::nullopt;
        const double t = -dot(o - V3{0, 0, 0}, n) / dn;
        if (t < 0 || t > max) return std::nullopt;
        return RayHit{t, o + d * t, dot(o, n) >= 0 ? n : -n, 0};
    }
    const Surface& surface(int) const override { return s_; }

private:
    double grade_;
    Surface s_{"ROAD"};
};
} // namespace

// Placed facing up a 20% slope with nothing pressed, the car is held, creeping back at the slope's pull × kPinTime
// (8 mm/s); full throttle in neutral (shifting by hand) does not move it; with the throttle in gear it drives away up
// the slope, and let go it rolls to a stop and is held there.
TEST(sim_car_held_at_rest_on_a_slope) {
    const double grade = 0.2, pull = 9.81 * grade / std::sqrt(1 + grade * grade);
    const SlopeGround ground(grade);
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 2);
    const double z0 = car.state().position.z;
    run(car, {}, 4);
    const double creep = (z0 - car.state().position.z) / 4;
    std::printf("  creep on 20%%: %.1f mm/s (pull x kPinTime %.1f)\n", creep * 1000, pull * CarSim::kPinTime * 1000);
    CHECK(creep > 0 && std::fabs(creep - pull * CarSim::kPinTime) < 0.003);
    Controls neutral;
    neutral.auto_shift = false, neutral.throttle = 1;
    run(car, neutral, 2);
    CHECK(car.state().position.z > z0 - 0.1);
    Controls go;
    go.throttle = 0.6;
    run(car, go, 3);
    CHECK(car.forward_speed() > 2 && car.state().position.z > 2);
    run(car, {}, 4);
    const double stopped = car.state().position.z;
    run(car, {}, 3);
    std::printf("  stopped at %.2f m, 3 s later %.3f m back\n", stopped, stopped - car.state().position.z);
    CHECK(stopped - car.state().position.z < 0.05);
}

// Automatic: reverse held engages only near a standstill and the throttle backs the car; let go, the car is in neutral
// and the throttle drives it on forward. Manual: down from neutral into reverse only near a standstill.
TEST(sim_car_reverses_as_the_gearbox_says) {
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 1);
    Controls back;
    back.reverse = true, back.throttle = 0.5;
    run(car, back, 2);
    CHECK(car.state().gear == -1 && car.forward_speed() < -1);
    run(car, {}, 0.1);
    CHECK(car.state().gear == 0);
    Controls stop;
    stop.brake = 1;
    run(car, stop, 3);
    Controls go;
    go.throttle = 0.6;
    run(car, go, 3);
    CHECK(car.state().gear >= 1 && car.forward_speed() > 2);
    run(car, back, 0.5); // too fast to engage: still in a forward gear
    CHECK(car.state().gear >= 1);

    CarSim manual(small_car(), ground);
    manual.place({0, 0, 0}, {0, 0, 1});
    run(manual, {}, 1);
    Controls down;
    down.auto_shift = false, down.shift = -1;
    run(manual, down, CarSim::kStep);
    CHECK(manual.state().gear == -1);
    Controls up;
    up.auto_shift = false, up.shift = 1;
    Controls wait; // (the shift's wait)
    wait.auto_shift = false;
    run(manual, wait, 0.5);
    run(manual, up, CarSim::kStep);
    run(manual, wait, 0.5);
    CHECK(manual.state().gear == 0);
    run(manual, up, CarSim::kStep);
    Controls pull;
    pull.auto_shift = false, pull.throttle = 0.6;
    run(manual, pull, 3);
    CHECK(manual.forward_speed() > 2);
    for (int i = 0; i < 2; ++i) run(manual, down, CarSim::kStep), run(manual, wait, 0.5);
    CHECK(manual.state().gear == 0); // first down to neutral, then not on into reverse at speed
}

TEST(sim_car_launches_and_shifts) {
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 1);
    Controls c;
    c.throttle = 1;
    double t100 = -1;
    int top_gear = 0, shifts = 0, gear = 0;
    for (int i = 0; i < int(30 / CarSim::kStep); ++i) {
        car.step(c);
        top_gear = std::max(top_gear, car.state().gear);
        if (car.state().gear != gear) {
            if (shifts < 12) std::printf("  %.2f s: gear %d -> %d at %.1f km/h, %.0f rpm\n", car.state().time, gear, car.state().gear, car.forward_speed() * 3.6, car.state().rpm());
            CHECK(car.state().gear == gear + 1); // one gear at a time, only up
            gear = car.state().gear, ++shifts;
        }
        if (t100 < 0 && car.forward_speed() >= 100 / 3.6) t100 = car.state().time - 1;
    }
    std::printf("  0-100 km/h %.2f s, after 30 s %.1f km/h in gear %d at %.0f rpm\n", t100, car.forward_speed() * 3.6,
                car.state().gear, car.state().rpm());
    CHECK(t100 > 5 && t100 < 20);
    CHECK(top_gear >= 4 && shifts == top_gear);
    CHECK(car.forward_speed() * 3.6 > 140 && car.forward_speed() * 3.6 < 230);
    const V3 p = car.state().position;
    CHECK(std::fabs(p.x) < 1); // straight
}

// The automatic gearbox gets up its gears however the car's UP sits to its limiter (an install's Supra names 6800 of
// 6800): the tires' slip keeps the car's own speed just short of the limiter, and it once stayed in a low gear there.
// So too with a torque that dies before an UP past it. One gear at a time, and none back down under full throttle.
TEST(sim_automatic_shifts_up_at_the_limiter) {
    const FlatGround ground;
    auto top_gear = [&](const char* up, const char* power) {
        auto files = small_car_files();
        std::string& d = files["drivetrain.ini"];
        d.replace(d.find("UP=6000"), 7, up);
        if (power) files["power.lut"] = power;
        CarSim car(read_car_spec(files, "small"), ground);
        car.place({0, 0, 0}, {0, 0, 1});
        Controls c;
        c.throttle = 1;
        int gear = 0;
        for (int i = 0; i < int(60 / CarSim::kStep); ++i) {
            car.step(c);
            if (car.state().gear == gear) continue;
            CHECK(car.state().gear == gear + 1);
            gear = car.state().gear;
        }
        std::printf("  %s%s: gear %d at %.0f km/h\n", up, power ? ", the torque gone by 6000" : "", gear, car.forward_speed() * 3.6);
        return gear;
    };
    for (const char* up : {"UP=6000", "UP=6450", "UP=6500", "UP=9000"}) CHECK(top_gear(up, nullptr) >= 4);
    CHECK(top_gear("UP=6400", "0|200\n1000|240\n3000|320\n5500|300\n6000|0\n7000|0\n") >= 4);
}

// A front held up by its heave spring alone (its corners' springs and dampers 0): it settles level, and under full
// throttle its wheels keep their load (no spring at all would let them leave the ground and bounce).
TEST(sim_heave_spring_holds_an_axle) {
    auto files = small_car_files();
    std::string& s = files["suspensions.ini"];
    const std::string front = "SPRING_RATE=30000\nBUMP_STOP_RATE=80000\nBUMPSTOP_UP=0.08\nBUMPSTOP_DN=0.12\nDAMP_BUMP=2500\nDAMP_REBOUND=3500\n";
    const size_t at = s.find(front);
    CHECK(at != std::string::npos);
    s.replace(at, front.size(), "SPRING_RATE=0\nBUMP_STOP_RATE=80000\nBUMPSTOP_UP=0.08\nBUMPSTOP_DN=0.12\nDAMP_BUMP=0\nDAMP_REBOUND=0\n");
    s.replace(s.find("0.08502"), 7, "0.04251"); // (the corners' rod presses it; its own does nothing)
    s += "[HEAVE_FRONT]\nROD_LENGTH=0.3\nSPRING_RATE=60000\nBUMPSTOP_UP=0.06\nBUMPSTOP_DN=0.06\nDAMP_BUMP=5000\nDAMP_REBOUND=6000\n";
    const CarSpec spec = read_car_spec(files, "heave");
    CHECK(spec.front.has_heave && !spec.rear.has_heave && spec.front.heave.spring_rate == 60000 && spec.front.spring_rate == 0);
    CHECK(spec.front.heave.bump_stop_rate == 80000); // the corners' without its own
    const FlatGround ground;
    CarSim car(spec, ground);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 3);
    CHECK(std::fabs(car.state().wheels[0].travel) < 0.01 && car.state().rotation.matrix().column(1).y > 0.9999);
    Controls c;
    c.throttle = 1;
    double least = 1e9;
    for (int i = 0; i < int(4 / CarSim::kStep); ++i) {
        car.step(c);
        if (car.state().time > 4.5) least = std::min({least, car.state().wheels[0].load, car.state().wheels[1].load});
    }
    std::printf("  the front wheels' least load under full throttle: %.0f N\n", least);
    CHECK(least > 500);
}

TEST(sim_car_brakes) {
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    Controls c;
    c.throttle = 1;
    while (car.forward_speed() < 100 / 3.6 && car.state().time < 30) car.step(c);
    c = {};
    c.brake = 0.8; // short of locking
    const double z0 = car.state().position.z;
    while (car.speed() > 0.05 && car.state().time < 60) car.step(c);
    const double distance = car.state().position.z - z0;
    std::printf("  100-0 km/h in %.1f m\n", distance);
    CHECK(distance > 30 && distance < 70);
}

TEST(sim_car_turns_the_way_it_is_steered) {
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    Controls c;
    c.throttle = 1;
    while (car.forward_speed() < 50 / 3.6) car.step(c);
    c.throttle = 0.25;
    c.steer = 0.3; // right
    run(car, c, 4);
    const CarState& s = car.state();
    const V3 v = s.velocity;
    const double lateral = std::fabs(s.angular_velocity.y) * car.speed() / 9.81;
    std::printf("  at %.1f km/h: yaw %.2f rad/s, %.2f g\n", car.speed() * 3.6, s.angular_velocity.y, lateral);
    CHECK(s.angular_velocity.y < -0.1); // a right turn: clockwise seen from above
    CHECK(s.position.x < -1);           // to the right of where it started (its left is +X)
    CHECK(lateral < 1.3);
    CHECK(s.rotation.matrix().column(1).y > 0.95); // on its wheels
    CHECK(length(v) > 5);
}

namespace {

// The small car at `kmh`, its rear tires' grip times `rear_grip`, driven straight to that speed.
CarSim pad_car(double kmh, double rear_grip = 1) {
    static const FlatGround ground;
    CarSpec spec = small_car();
    spec.rear.tyre.dx_ref *= float(rear_grip), spec.rear.tyre.dy_ref *= float(rear_grip);
    CarSim car(spec, ground);
    car.place({0, 0, 0}, {0, 0, 1});
    Controls c;
    c.throttle = 1;
    while (car.forward_speed() < kmh / 3.6) car.step(c);
    return car;
}

// The body's slip angle, degrees: + its velocity to the left of its nose.
double body_slip(const CarSim& car) {
    const CarState& s = car.state();
    const V3 b = s.rotation.matrix().transposed() * s.velocity;
    return std::atan2(b.x, std::fabs(b.z)) * 180 / 3.14159265358979;
}

} // namespace

TEST(sim_pad_steering_shapes_and_limits_the_stick) {
    const PadSteering pad;
    CHECK(pad.shaped(0.05) == 0.0 && pad.shaped(0.08) == 0.0);
    CHECK(pad.shaped(0.09) > 0 && pad.shaped(0.09) < 0.01); // no step past the dead zone
    CHECK(std::fabs(pad.shaped(1) - 1) < 1e-12 && std::fabs(pad.shaped(-1) + 1) < 1e-12);
    CHECK(pad.shaped(0.5) < 0.5 && pad.shaped(-0.5) == -pad.shaped(0.5)); // finer near the middle

    // Parked: the stick's range is the full lock, reached smoothly (Advanced Gamepad Assist's rate 0.5).
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    PadSteering steer;
    double out = 0, t = 0, half = 0;
    while (out < 0.99 && t < 3) {
        out = steer.update(1, 1.0 / 72, car), t += 1.0 / 72;
        if (half == 0 && out >= 0.5) half = t;
    }
    std::printf("  parked: half lock in %.2f s, 99%% in %.2f s\n", half, t);
    CHECK(half > 0.05 && half < 0.25);
    CHECK(t > 0.2 && t < 1.2);
}

TEST(sim_pad_steering_options_as_text) {
    PadSteeringOptions o;
    CHECK(read_pad_steering("rate=0.3,predict=0.1", o));
    CHECK(o.steering_rate == 0.3 && o.predict == 0.1 && o.damping == PadSteeringOptions{}.damping);
    PadSteeringOptions back;
    CHECK(read_pad_steering(pad_steering_text(o), back) && back == o);
    CHECK(!read_pad_steering("rate=fast", o) && !read_pad_steering("speed=1", o) && o.steering_rate == 0.3);
    // The one slider at 0.5 is Advanced Gamepad Assist's defaults (ours).
    const PadSteeringOptions mid = PadSteeringOptions::from_strength(0.5, {});
    PadSteeringOptions strong;
    CHECK(read_pad_steering("strength=1,damping=0.1", strong) && std::fabs(strong.self_steer - 0.62) < 1e-9 && strong.damping == 0.1);
    CHECK(std::fabs(mid.self_steer - 0.37) < 1e-9 && std::fabs(mid.limit_reduction - 5) < 1e-9 &&
          std::fabs(mid.countersteer - 0.2) < 1e-9 && std::fabs(mid.target_slip - 0.95) < 1e-9 && std::fabs(mid.rate_at_speed) < 1e-9);
}

TEST(sim_pad_steering_holds_the_front_tires_near_their_peak) {
    // At 80 km/h, the stick held full right for 3 s: through the assist the front tires work near their slip angle of
    // peak grip (8 degrees here); the stick taken as the steering itself turns them well past it.
    double slip[2] = {}, yaw[2] = {};
    for (int assisted = 0; assisted < 2; ++assisted) {
        CarSim car = pad_car(80);
        Controls c;
        c.throttle = 0.3;
        PadSteering pad;
        for (int frame = 0; frame < 3 * 72; ++frame) {
            c.steer = assisted ? pad.update(1, 1.0 / 72, car) : 1.0;
            run(car, c, 1.0 / 72);
        }
        const CarState& s = car.state();
        slip[assisted] = std::fabs(s.wheels[0].slip_angle + s.wheels[1].slip_angle) * 0.5 * 180 / 3.14159265358979;
        yaw[assisted] = s.angular_velocity.y;
        std::printf("  %s: front slip %.1f degrees, yaw %.2f rad/s, %.0f km/h\n", assisted ? "assisted" : "raw stick", slip[assisted],
                    yaw[assisted], car.speed() * 3.6);
    }
    CHECK(slip[1] > 5 && slip[1] < 10);
    CHECK(slip[0] > slip[1] * 1.5);
    CHECK(yaw[1] < -0.2); // turning right
}


TEST(sim_pad_steering_returns_a_wheel_let_go_to_straight) {
    // At 120 km/h, the hands let go of the wheel at 0.05 of its lock: with the stick centered the wheels return to
    // straight ahead and stay there (no swing past it), and the car stops turning.
    CarSim car = pad_car(120);
    Controls c;
    c.throttle = 0.4, c.steer = 0.05;
    for (int frame = 0; frame < 2 * 72; ++frame) run(car, c, 1.0 / 72);
    PadSteering pad;
    pad.release(c.steer);
    double last = c.steer;
    bool monotonic = true;
    for (int frame = 0; frame < 2 * 72; ++frame) {
        c.steer = pad.update(0, 1.0 / 72, car);
        monotonic = monotonic && c.steer >= 0 && c.steer <= last;
        last = c.steer;
        run(car, c, 1.0 / 72);
    }
    std::printf("  let go: steering %.4f, yaw %.3f rad/s after 2 s\n", c.steer, car.state().angular_velocity.y);
    CHECK(monotonic && c.steer < 1e-4);
    CHECK(std::fabs(car.state().angular_velocity.y) < 0.02);
    // The stick moved: the assist again.
    CHECK(pad.update(1, 1.0 / 72, car) != 0);
}


TEST(sim_pad_steering_stick_let_go_settles_straight) {
    // At 120 km/h, the stick at 0.3 for 2 s, then let go: the wheels come back to straight and stay. The self-steer may
    // take them a hair past it as the car stops turning, once: no swinging back and forth, as the stick's middle
    // following the front axle's way did before 2026-12-03. The yaw's look-ahead (`predict`) takes them less past it.
    double past[2] = {};
    for (int predicting = 0; predicting < 2; ++predicting) {
        CarSim car = pad_car(120);
        Controls c;
        c.throttle = 0.4;
        PadSteeringOptions o;
        o.predict = predicting ? 0.4 : 0.0;
        PadSteering pad(o);
        for (int frame = 0; frame < 2 * 72; ++frame) c.steer = pad.update(0.3, 1.0 / 72, car), run(car, c, 1.0 / 72);
        const double held = c.steer;
        double least = 0, late = 0;
        int crossings = 0, side = 1;
        for (int frame = 0; frame < 3 * 72; ++frame) {
            c.steer = pad.update(0, 1.0 / 72, car);
            least = std::min(least, c.steer);
            if (frame >= int(1.5 * 72)) late = std::max(late, std::fabs(c.steer));
            if (std::fabs(c.steer) > 2e-3 && (c.steer > 0 ? 1 : -1) != side) side = -side, ++crossings;
            run(car, c, 1.0 / 72);
        }
        past[predicting] = -least;
        std::printf("  predict %.1f s: held %.4f; let go: past straight by %.4f of the lock, %d crossings, at most %.4f after "
                    "1.5 s, yaw %.3f rad/s after 3 s\n",
                    o.predict, held, -least, crossings, late, car.state().angular_velocity.y);
        CHECK(-least < 0.01); // (a quarter of a degree at the wheels)
        CHECK(crossings <= 1);
        CHECK(late < 5e-3);
        CHECK(std::fabs(car.state().angular_velocity.y) < 0.02);
    }
    CHECK(past[1] < past[0]);
}

TEST(sim_pad_steering_catches_a_slide) {
    // Oversteer (the rear tires' grip cut to 0.7): full stick 0.8 s at 100 km/h, then the stick centered for 5 s.
    // Through the assist the wheels turn into the slide and the car comes back straight; the wheels held straight, it
    // spins. (The self-steer leaves most of a catch to the player: alone it takes some 4 s, the slide reaching ~50
    // degrees; the stick's middle following the front axle's way caught it within 3 s before 2026-12-17.)
    double slip[2] = {}, peak[2] = {};
    for (int assisted = 0; assisted < 2; ++assisted) {
        CarSim car = pad_car(100, 0.7);
        Controls c;
        c.throttle = 0.5;
        PadSteering pad;
        for (int frame = 0; frame < int(0.8 * 72); ++frame) c.steer = pad.update(1, 1.0 / 72, car), run(car, c, 1.0 / 72);
        double most = 0;
        for (int frame = 0; frame < 5 * 72; ++frame) {
            c.steer = assisted ? pad.update(0, 1.0 / 72, car) : 0.0;
            run(car, c, 1.0 / 72);
            most = std::max(most, std::fabs(body_slip(car)));
        }
        slip[assisted] = std::fabs(body_slip(car)), peak[assisted] = most;
        std::printf("  %s: body slip at most %.1f, after 5 s %.1f degrees, yaw %.3f rad/s, %.0f km/h\n",
                    assisted ? "assisted" : "wheels straight", most, slip[assisted], car.state().angular_velocity.y, car.speed() * 3.6);
    }
    CHECK(slip[1] < 2);
    CHECK(peak[0] > 60 && slip[0] > 10); // (spinning still)
    CHECK(peak[1] < peak[0]);
}

TEST(sim_pad_steering_turns_in_while_the_rear_slides) {
    // Oversteer (the rear's grip at 0.8), the stick held full right for 2 s at 100 km/h: the front axle's way swings
    // out of the turn, and the wheels stay turned into it (before 2026-12-17 they followed the front axle's way and
    // turned out of the turn with the stick held in: a sliding car could not be brought round a corner).
    CarSim car = pad_car(100, 0.8);
    Controls c;
    c.throttle = 0.5;
    PadSteering pad;
    double least = 1, most_slip = 0;
    for (int frame = 0; frame < 2 * 72; ++frame) {
        c.steer = pad.update(1, 1.0 / 72, car);
        if (frame > 10) least = std::min(least, c.steer);
        run(car, c, 1.0 / 72);
        most_slip = std::max(most_slip, std::fabs(body_slip(car)));
    }
    std::printf("  full right, rear sliding: steering at least %.3f of the lock, body slip at most %.1f degrees\n", least,
                most_slip);
    CHECK(most_slip > 5); // (it does slide)
    CHECK(least > 0.02);
}

TEST(sim_pad_steering_countersteer_catches_without_overcorrecting) {
    // Oversteer (the rear's grip at 0.8), full right 0.8 s at 100 km/h, then the stick full left (a countersteer) until
    // the car stops rotating, then centered: the slide is caught well before the self-steer alone would (sim_pad_
    // steering_catches_a_slide), without the car snapping into a slide the other way.
    CarSim car = pad_car(100, 0.8);
    Controls c;
    c.throttle = 0.5;
    PadSteering pad;
    for (int frame = 0; frame < int(0.8 * 72); ++frame) c.steer = pad.update(1, 1.0 / 72, car), run(car, c, 1.0 / 72);
    const double entry = body_slip(car);
    double most = 0, other = 0, most_steer = 0, let_go = 0;
    bool countering = true;
    for (int frame = 0; frame < 4 * 72; ++frame) {
        const CarState& s = car.state();
        if (countering && (s.rotation.matrix().transposed() * s.angular_velocity).y >= 0) countering = false, let_go = frame / 72.0;
        c.steer = pad.update(countering ? -1 : 0, 1.0 / 72, car);
        most_steer = std::min(most_steer, c.steer);
        run(car, c, 1.0 / 72);
        most = std::max(most, body_slip(car)), other = std::min(other, body_slip(car)); // (the first slide's is +)
    }
    std::printf("  slide at %.1f degrees; countersteered %.2f s (steering %.3f of the lock at most): the slide at most %.1f, "
                "the other way's %.1f, after 4 s %.1f, yaw %.3f rad/s\n",
                entry, let_go, -most_steer, most, -other, body_slip(car), car.state().angular_velocity.y);
    CHECK(entry > 3);
    CHECK(let_go > 0 && most < 30);
    CHECK(-other < 3);
    CHECK(std::fabs(body_slip(car)) < 2 && std::fabs(car.state().angular_velocity.y) < 0.05);
}

// The steering axis from the hardpoints: through the strut's top and the lower ball joint, leaning back and in; where
// it meets the ground (0.3 m below the wheel's center) against the contact patch.
TEST(sim_steering_axis) {
    const CarSpec c = small_car();
    CHECK(c.front.has_axis && !c.rear.has_axis);
    const SteeringAxis a = steering_axis(c.front, 0.3);
    CHECK(std::fabs(a.caster - std::atan(0.05 / 0.6)) < 1e-6);  // 4.8 degrees
    CHECK(std::fabs(a.kingpin - std::atan(0.05 / 0.6)) < 1e-6);
    CHECK(std::fabs(a.trail - 0.2 * 0.05 / 0.6) < 1e-6);        // 17 mm ahead
    CHECK(std::fabs(a.scrub - (0.05 - 0.2 * 0.05 / 0.6)) < 1e-6); // 33 mm inboard
    CHECK(steering_axis(c.rear, 0.3).trail == 0);
}

// The steering's feel at 60 km/h, the wheel turned slowly to the right: the front tires' aligning pushes it back
// towards the middle, growing with the turn, then falls away before the front tires' grip peaks (their own trail
// goes as their slip nears the peak): the wheel goes light near the limit. Straight ahead, nothing.
TEST(sim_steering_torque_goes_light_at_the_limit) {
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    Controls c;
    c.throttle = 1;
    while (car.forward_speed() < 60 / 3.6) car.step(c);
    c.throttle = 0.3;
    run(car, c, 1);
    CHECK(std::fabs(car.state().steering_torque) < 0.2);
    double most = 0, most_at = 0, last = 0, slip_at_most = 0, force_at_most = 0, most_force = 0;
    std::printf("  steer   N m   front slip  front fy\n");
    for (int i = 0, n = int(6 / CarSim::kStep); i <= n; ++i) {
        c.steer = 0.4 * i / n;
        // Held near 60 km/h.
        const double v = car.forward_speed() * 3.6;
        c.throttle = std::clamp(0.3 + 0.1 * (60 - v), 0.0, 1.0), c.brake = v > 64 ? 0.2 : 0;
        car.step(c);
        const CarState& s = car.state();
        const double torque = s.steering_torque, slip = (s.wheels[0].slip_angle + s.wheels[1].slip_angle) / 2;
        const double fy = s.wheels[0].fy + s.wheels[1].fy;
        if (i % int(0.5 / CarSim::kStep) == 0)
            std::printf("  %4.2f  %5.2f  %5.1f deg  %6.0f N\n", c.steer, torque, slip * 57.29578, fy);
        if (-torque > most) most = -torque, most_at = c.steer, slip_at_most = std::fabs(slip), force_at_most = std::fabs(fy);
        most_force = std::max(most_force, std::fabs(fy));
        last = -torque;
    }
    std::printf("  most %.2f N m at steer %.2f (front slip %.1f deg, %.0f%% of their most force); at the end %.2f\n", most,
                most_at, slip_at_most * 57.29578, 100 * force_at_most / most_force, last);
    CHECK(most > 1);                             // it pushes back (to the left: negative)
    CHECK(slip_at_most < 8 * 3.14159265 / 180);  // before the front tires' peak slip angle
    CHECK(force_at_most < 0.97 * most_force);    // while their force still grows
    CHECK(last < 0.8 * most);                    // lighter past it
}

// A wing's coefficient is downforce when positive, lift when negative: the wheels' load at speed.
TEST(sim_wings_press_the_car_down) {
    auto load_at_speed = [](const char* cl) {
        auto files = small_car_files();
        files["cl.lut"] = cl;
        const FlatGround ground;
        CarSim car(read_car_spec(files, "winged"), ground);
        car.place({0, 0, 0}, {0, 0, 1});
        Controls c;
        c.throttle = 1;
        run(car, c, 12);
        double load = 0;
        for (const WheelState& w : car.state().wheels) load += w.load;
        return std::pair(load, car.speed());
    };
    const auto [none, v0] = load_at_speed("-10|0\n10|0\n");
    const auto [down, v1] = load_at_speed("-10|1\n10|1\n");
    const auto [up, v2] = load_at_speed("-10|-0.5\n10|-0.5\n");
    CHECK(v0 > 25);
    CHECK(std::fabs(none - (9810)) < 60);
    CHECK(std::fabs(down - (9810 + 0.61 * 2 * v1 * v1)) < 80); // chord 1 m x span 2 m
    CHECK(std::fabs(up - (9810 - 0.61 * v2 * v2)) < 80);
}

// Tumbling through the air, a car's wings take energy from it and never give any.
TEST(sim_wings_do_not_drive_a_tumbling_car) {
    auto files = small_car_files();
    files["cl.lut"] = "-10|3\n10|3\n";
    files["cd.lut"] = "-10|0.5\n10|0.5\n";
    const FlatGround ground;
    CarSpec spec = read_car_spec(files, "winged");
    spec.wings[0].position = {0, 0.4f, -1.8f};
    CarSim car(spec, ground);
    car.place({0, 5000, 0}, {0, 0, 1});
    car.set_motion({0, 0, 60}, {2, 1, 3});
    const double g = 9.81, m = spec.mass;
    auto energy = [&] {
        const CarState& s = car.state();
        const V3 w = s.rotation.matrix().transposed() * s.angular_velocity;
        const double x2 = spec.inertia_box[0] * spec.inertia_box[0], y2 = spec.inertia_box[1] * spec.inertia_box[1], z2 = spec.inertia_box[2] * spec.inertia_box[2];
        const double turning = m / 24 * ((y2 + z2) * w.x * w.x + (x2 + z2) * w.y * w.y + (x2 + y2) * w.z * w.z);
        return 0.5 * m * dot(s.velocity, s.velocity) + m * g * s.position.y + turning;
    };
    double last = energy(), most_gain = 0;
    for (int i = 0; i < 3000; ++i) {
        car.step(Controls{});
        const double e = energy();
        most_gain = std::max(most_gain, e - last), last = e;
    }
    CHECK(most_gain < 10); // J
    CHECK(length(car.state().velocity) < 120);
}

namespace {
// Flat ground whose left half (+x) has a surface of `left` friction, the right half the road's: one driven wheel on ice.
class SplitGround : public Ground {
public:
    explicit SplitGround(float left) { s_[1].friction = left; }
    std::optional<RayHit> cast(const V3& o, const V3& d, double max) const override {
        if (std::fabs(d.y) < 1e-12) return std::nullopt;
        const double t = -o.y / d.y;
        if (t < 0 || t > max) return std::nullopt;
        const V3 p = o + d * t;
        return RayHit{t, p, {0, o.y >= 0 ? 1.0 : -1.0, 0}, p.x > 0 ? 1 : 0};
    }
    const Surface& surface(int i) const override { return s_[size_t(std::clamp(i, 0, 1))]; }

private:
    std::array<Surface, 2> s_{Surface{"ROAD"}, Surface{"ICE"}};
};

CarSpec rear_driven(const std::string& diff) {
    auto files = small_car_files();
    std::string& d = files["drivetrain.ini"];
    d.replace(d.find("TYPE=FWD"), 8, "TYPE=RWD");
    d += "[DIFFERENTIAL]\n" + diff;
    return read_car_spec(files, "rwd");
}
} // namespace

// The rear wheels driven with the left one on ice (a tenth of the grip), full throttle in first: an open differential
// gives both the same torque, so the left spins up and the car barely moves; a locking one passes the torque the ice
// cannot take to the right wheel, the more the more it locks, so the wheels part less and the car goes faster (locked
// whole, the right wheel is dragged past its peak with the left: not faster than partly).
TEST(sim_differential_locks_by_its_lock) {
    const SplitGround ground(0.1f);
    struct Run {
        double apart = 0, speed = 0;
    };
    auto launch = [&](const std::string& diff) {
        const CarSpec spec = rear_driven(diff);
        CarSim car(spec, ground);
        car.place({0, 0, 0}, {0, 0, 1});
        run(car, {}, 1);
        Controls c;
        c.throttle = 1, c.auto_shift = false, c.select_gear = 1;
        run(car, c, 1.5);
        const sim::CarState& s = car.state();
        return Run{s.wheels[2].omega - s.wheels[3].omega, car.forward_speed()};
    };
    const Run open = launch("POWER=0\nCOAST=0\nPRELOAD=0\n"), some = launch("POWER=0.3\nCOAST=0.3\nPRELOAD=0\n"),
              locked = launch("POWER=1\nCOAST=1\nPRELOAD=0\n");
    std::printf("  the rear wheels apart (rad/s) and the speed: open %.1f, %.2f m/s; 0.3 %.1f, %.2f; 1.0 %.1f, %.2f\n",
                open.apart, open.speed, some.apart, some.speed, locked.apart, locked.speed);
    CHECK(open.apart > 20);                                    // the wheel on ice spun up
    CHECK(some.apart < open.apart && locked.apart < some.apart);
    CHECK(some.speed > 2 * open.speed && locked.speed > 2 * open.speed);
}

// The electronic differential lock brakes the wheel that spins: with the left one on ice and an open differential, the
// wheels part less with it and the car gets away faster; not PRESENT, it does nothing.
TEST(sim_electronic_differential_brakes_the_spinning_wheel) {
    const SplitGround ground(0.1f);
    auto launch = [&](const std::string& edl) {
        auto files = small_car_files();
        std::string& d = files["drivetrain.ini"];
        d.replace(d.find("TYPE=FWD"), 8, "TYPE=RWD");
        d += "[DIFFERENTIAL]\nPOWER=0\nCOAST=0\nPRELOAD=0\n";
        files["electronics.ini"] = edl;
        CarSim car(read_car_spec(files, "edl"), ground);
        car.place({0, 0, 0}, {0, 0, 1});
        run(car, {}, 1);
        Controls c;
        c.throttle = 1, c.auto_shift = false, c.select_gear = 1;
        run(car, c, 1.5);
        return std::pair{car.state().wheels[2].omega - car.state().wheels[3].omega, car.forward_speed()};
    };
    const std::string keys = "ACTIVE=1\nMAX_SPIN_POWER=0.4\nMAX_SPIN_COAST=0.2\nBRAKE_TORQUE_POWER=600\nBRAKE_TORQUE_COAST=50\n"
                             "DEAD_ZONE_POWER=0.1\nDEAD_ZONE_COAST=0.05\n";
    const auto none = launch(""), off = launch("[EDL]\nPRESENT=0\n" + keys), on = launch("[EDL]\nPRESENT=1\n" + keys);
    std::printf("  the rear wheels apart (rad/s) and the speed: without %.1f, %.2f m/s; with %.1f, %.2f\n", none.first, none.second, on.first, on.second);
    CHECK(off == none);
    CHECK(on.first < 0.8 * none.first && on.second > 1.3 * none.second);
    const EdlSpec::Side side{0.1f, 0.4f, 600};
    CHECK(side.brake(0.05) == 0 && std::fabs(side.brake(0.25) - 300) < 0.1 && std::fabs(side.brake(2) - 600) < 0.1);
}

// FRONT_SHARE is in percent, whatever its size (1 is one percent to the front); AWD2's centre coupling is read.
TEST(sim_awd_front_share_in_percent) {
    auto files = small_car_files();
    std::string& d = files["drivetrain.ini"];
    d.replace(d.find("TYPE=FWD"), 8, "TYPE=AWD2");
    d += "[AWD]\nFRONT_SHARE=1\n[AWD2]\nFRONT_DIFF_POWER=0.03\nCENTRE_RAMP_TORQUE=70\nCENTRE_MAX_TORQUE=900\nREAR_DIFF_POWER=0.6\n"
         "REAR_DIFF_COAST=0.4\nREAR_DIFF_PRELOAD=100\n";
    const CarSpec spec = read_car_spec(files, "awd2");
    CHECK(spec.drive == CarSpec::Drive::Awd2 && std::fabs(spec.awd_front_share - 0.01f) < 1e-6);
    CHECK(spec.centre_ramp_torque == 70 && spec.centre_max_torque == 900);
    CHECK(spec.diff_rear.power == 0.6f && spec.diff_rear.coast == 0.4f && spec.diff_rear.preload == 100 && spec.diff_front.power == 0.03f);
    // Driven on the flat it goes straight, mostly through the rear.
    const FlatGround ground;
    CarSim car(spec, ground);
    car.place({0, 0, 0}, {0, 0, 1});
    Controls c;
    c.throttle = 1;
    run(car, c, 4);
    CHECK(car.forward_speed() > 10 && std::fabs(car.state().position.x) < 0.5);
}

// The fuel in the tank weighs its litres at 0.74 kg and moves the center of gravity toward the tank: the car's numbers
// measured from it move the other way.
TEST(sim_fuel_weighs_and_moves_the_center_of_gravity) {
    const CarSpec dry = small_car();
    auto files = small_car_files();
    files["car.ini"] += "[FUEL]\nFUEL=30\n[FUELTANK]\nPOSITION=0,-0.2,-1.5\n";
    const CarSpec fuelled = read_car_spec(files, "fuelled");
    const double fuel = 30 * kFuelDensity, total = dry.mass + fuel;
    CHECK(std::fabs(fuelled.mass - total) < 1e-3 && fuelled.fuel == 30);
    const double dz = -1.5 * fuel / total, dy = -0.2 * fuel / total;
    CHECK(std::fabs(fuelled.cg_front - (dry.cg_front + dz / dry.wheelbase)) < 1e-6); // (rearward: less on the front)
    CHECK(std::fabs(fuelled.front.basey - (dry.front.basey - dy)) < 1e-6);
    CHECK(std::fabs(fuelled.graphics_offset[2] - (dry.graphics_offset[2] - dz)) < 1e-6);
}

// A gear chosen outright goes in at once, from any other; with the automatic clutch off, the pedal alone engages it.
TEST(sim_gear_chosen_outright_and_the_clutch_by_its_pedal) {
    const FlatGround ground;
    CarSim car(small_car(), ground);
    car.place({0, 0, 0}, {0, 0, 1});
    Controls c;
    c.auto_shift = false, c.auto_clutch = false, c.select_gear = 3, c.clutch = 1;
    car.step(c);
    CHECK(car.state().gear == 3 && car.state().clutch == 0);
    c.clutch = 0.25;
    car.step(c);
    CHECK(std::fabs(car.state().clutch - 0.75) < 1e-9);
    c.select_gear = -1;
    car.step(c);
    CHECK(car.state().gear == -1);
    c.select_gear = 9;
    car.step(c);
    CHECK(car.state().gear == 5); // (the top)
}

// The pedal's map (throttle.lut): a tenth of the pedal opening the throttle by half revs the engine in neutral as half
// the pedal does without it.
TEST(sim_throttle_map_opens_the_throttle) {
    auto rev = [](bool mapped, double pedal) {
        auto files = small_car_files();
        if (mapped) files["throttle.lut"] = "0|0\n10|50\n100|100\n";
        const FlatGround ground;
        CarSim car(read_car_spec(files, "t"), ground);
        car.place({0, 0, 0}, {0, 0, 1});
        Controls c;
        c.throttle = pedal, c.auto_shift = false, c.select_gear = 0;
        run(car, c, 0.3);
        return car.state().rpm();
    };
    const double mapped = rev(true, 0.1), plain = rev(false, 0.1), half = rev(false, 0.5);
    std::printf("  rpm after 0.3 s: a tenth mapped %.0f, plain %.0f, half plain %.0f\n", mapped, plain, half);
    CHECK(mapped > plain + 500 && std::fabs(mapped - half) < 50);
}

// A shift by the car's own numbers: out of gear CHANGE_UP_TIME with the throttle cut (the revs fall at a full pedal), then
// CHANGE_DN_TIME down with the clutch out by its profile and the throttle blown open (the revs rise with the pedal up).
TEST(sim_shifts_take_the_cars_own_time) {
    auto files = small_car_files();
    files["drivetrain.ini"] += "[GEARBOX]\nCHANGE_UP_TIME=300\nCHANGE_DN_TIME=200\nAUTO_CUTOFF_TIME=350\n"
                               "[AUTOCLUTCH]\nUPSHIFT_PROFILE=NONE\nDOWNSHIFT_PROFILE=DOWNSHIFT_PROFILE\n"
                               "[DOWNSHIFT_PROFILE]\nPOINT_0=20\nPOINT_1=220\nPOINT_2=420\n"
                               "[AUTOBLIP]\nELECTRONIC=0\nPOINT_0=20\nPOINT_1=120\nPOINT_2=180\nLEVEL=0.8\n";
    const FlatGround ground;
    const CarSpec spec = read_car_spec(files, "s");
    CHECK(spec.shift.up_time == 0.3f && spec.shift.down_time == 0.2f && spec.shift.cut_time == 0.35f);
    CHECK(!spec.shift.clutch_up.on && spec.shift.clutch_down.on && spec.shift.blip_level == 0.8f);
    CHECK(std::fabs(spec.shift.blip_at(0.01) - 0.4) < 1e-6 && std::fabs(spec.shift.blip_at(0.15) - 0.4) < 1e-6 && spec.shift.blip_at(1) == 0);
    CHECK(std::fabs(spec.shift.clutch_down.engagement(0.32) - 0.5) < 1e-6 && spec.shift.clutch_up.engagement(0.1) == 1);
    CarSim car(spec, ground);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 0.5);
    Controls c;
    c.auto_shift = false, c.throttle = 1, c.shift = 1;
    car.step(c);
    c.shift = 0;
    run(car, c, 3);
    double was = car.state().rpm();
    c.shift = 1, car.step(c), c.shift = 0;
    run(car, c, 0.28);
    CHECK(car.state().gear == 2 && car.state().clutch == 0 && car.state().rpm() < was);
    run(car, c, 0.05);
    CHECK(car.state().clutch > 0.9);
    run(car, c, 1);
    c.throttle = 0, c.shift = -1;
    was = car.state().rpm();
    car.step(c), c.shift = 0;
    run(car, c, 0.12);
    CHECK(car.state().gear == 1 && car.state().clutch == 0 && car.state().rpm() > was + 200);
    run(car, c, 0.2);
    CHECK(car.state().clutch > 0.4 && car.state().clutch < 0.6);
}

// A turbo's boost: MAX_BOOST x (the throttle x rpm / REFERENCE_RPM)^GAMMA, so half the throttle gives far less than half.
TEST(sim_turbo_boost_by_throttle) {
    auto files = small_car_files();
    files["engine.ini"] += "[TURBO_0]\nLAG_DN=0.9\nLAG_UP=0.9\nMAX_BOOST=1.0\nWASTEGATE=0.8\nREFERENCE_RPM=1000\nGAMMA=2\n";
    const FlatGround ground;
    auto boost = [&](double pedal) {
        CarSim car(read_car_spec(files, "t"), ground);
        car.place({0, 0, 0}, {0, 0, 1});
        Controls c;
        c.auto_shift = false, c.select_gear = 0, c.throttle = pedal;
        run(car, c, 0.15);
        return std::pair{car.state().boost, std::pow(std::min(1.0, pedal * car.state().rpm() / 1000), 2.0)};
    };
    const auto [low, low_is] = boost(0.2);
    std::printf("  boost at a fifth of the throttle %.3f (%.3f)\n", low, low_is);
    CHECK(low > 0.01 && std::fabs(low - low_is) < 0.15 * low_is);
    CHECK(std::fabs(boost(1).first - 0.8) < 0.01); // (the wastegate)
}

// The gearbox's inertia turns with the wheels in gear: a heavier one launches the car more slowly in first.
TEST(sim_gearbox_inertia_slows_a_launch) {
    auto launch = [](float inertia) {
        auto files = small_car_files();
        files["drivetrain.ini"] += "[GEARBOX]\nINERTIA=" + std::to_string(inertia) + "\n";
        const FlatGround ground;
        CarSim car(read_car_spec(files, "g"), ground);
        car.place({0, 0, 0}, {0, 0, 1});
        run(car, {}, 0.5);
        Controls c;
        c.throttle = 1, c.auto_shift = false, c.select_gear = 1;
        run(car, c, 1.5);
        return car.forward_speed();
    };
    const double light = launch(0.0f), heavy = launch(0.3f);
    std::printf("  after 1.5 s in first: %.2f m/s, with a 0.3 kg m2 gearbox %.2f m/s\n", light, heavy);
    CHECK(heavy < light - 0.1);
}

// electronics.ini's aids: ABS and traction control with their numbers, PRESENT read apart from the numbers (which cars
// without one list too), CURVE's levels.
TEST(sim_electronics_read) {
    auto files = small_car_files();
    files["electronics.ini"] = "[ABS]\nSLIP_RATIO_LIMIT=0.12\nCURVE=\nPRESENT=0\nACTIVE=1\nRATE_HZ=70\n"
                               "[TRACTION_CONTROL]\nSLIP_RATIO_LIMIT=0.08 ; a comment\nCURVE=tc.lut\nPRESENT=1\nACTIVE=1\n"
                               "RATE_HZ=135\nMIN_SPEED_KMH=50\n";
    files["tc.lut"] = "0|0.08\n1|0.09\n2|0.10\n";
    const CarSpec spec = read_car_spec(files, "e");
    CHECK(spec.abs.listed && !spec.abs.present && spec.abs.active && std::fabs(spec.abs.slip_ratio_limit - 0.12f) < 1e-6 && spec.abs.rate_hz == 70);
    CHECK(spec.traction_control.present && spec.traction_control.min_speed_kmh == 50 && spec.traction_control.levels.size() == 3 &&
          std::fabs(spec.traction_control.levels[2] - 0.10f) < 1e-6);
    CHECK(!small_car().abs.listed && !small_car().traction_control.listed);
    // Factory: the car's own (here traction control, not ABS); On: both; Off: neither.
    const FlatGround ground;
    CarSim car(spec, ground);
    CHECK(!car.abs_working() && car.traction_control_working());
    car.set_aids({Aid::On, Aid::On});
    CHECK(car.abs_working() && car.traction_control_working());
    car.set_aids({Aid::Off, Aid::Off});
    CHECK(!car.abs_working() && !car.traction_control_working());
    CHECK(aid_named("factory") == Aid::Factory && !aid_named("auto") && std::string(aid_name(Aid::On)) == "on");
}

// Full brake at 80 km/h on a slippery road: without ABS the front wheels lock; with it they keep turning (their slip
// held about its limit), and the car still stops.
TEST(sim_abs_keeps_the_wheels_turning) {
    Surface ice{"ICE"};
    ice.friction = 0.35f;
    const FlatGround ground(0, ice);
    auto stop = [&](Aid abs) {
        CarSim car(small_car(), ground);
        car.set_aids({abs, Aid::Off});
        car.place({0, 0, 0}, {0, 0, 1});
        run(car, {}, 1);
        Controls go;
        go.throttle = 0.6;
        while (car.forward_speed() < 80 / 3.6 && car.state().time < 90) car.step(go);
        Controls c;
        c.brake = 1, c.auto_shift = false, c.select_gear = 0;
        double turning = 0, steps = 0;
        const double z0 = car.state().position.z;
        while (car.speed() > 20 / 3.6 && car.state().time < 30) {
            car.step(c);
            turning += car.state().wheels[0].omega * 0.3 > 0.5 * car.forward_speed(), ++steps;
        }
        return std::pair{turning / steps, car.state().position.z - z0};
    };
    const auto [off_turning, off_distance] = stop(Aid::Off);
    const auto [on_turning, on_distance] = stop(Aid::On);
    std::printf("  80-20 km/h on 0.35 grip: no ABS %.1f m, the front wheel turning %.0f%% of the time; ABS %.1f m, %.0f%%\n",
                off_distance, off_turning * 100, on_distance, on_turning * 100);
    CHECK(off_turning < 0.1 && on_turning > 0.8);
    CHECK(on_distance < 3 * off_distance);
}

// Full throttle in second at 40 km/h on a slippery road: without traction control the driven wheels spin up; with it
// their slip stays about its limit (open-ac's own, 0.1, as the small car lists none), and the car still pulls.
TEST(sim_traction_control_holds_the_slip) {
    Surface wet{"WET"};
    wet.friction = 0.3f;
    const FlatGround ground(0, wet);
    auto pull = [&](Aid tc) {
        CarSim car(small_car(), ground);
        car.set_aids({Aid::Off, tc});
        car.place({0, 0, 0}, {0, 0, 1});
        run(car, {}, 1);
        Controls go;
        go.throttle = 0.35;
        while (car.forward_speed() < 40 / 3.6 && car.state().time < 90) car.step(go);
        Controls c;
        c.throttle = 1, c.auto_shift = false, c.select_gear = 2;
        double most = 0;
        const double v0 = car.forward_speed();
        for (int i = 0; i < int(3 / CarSim::kStep); ++i) {
            car.step(c);
            if (i > int(0.5 / CarSim::kStep)) most = std::max(most, car.state().wheels[0].slip_ratio);
        }
        return std::pair{most, car.forward_speed() - v0};
    };
    const auto [off_slip, off_gain] = pull(Aid::Off);
    const auto [on_slip, on_gain] = pull(Aid::On);
    std::printf("  3 s of full throttle on 0.3 grip: without TC slip up to %.2f, +%.1f m/s; with it %.2f, +%.1f m/s\n", off_slip,
                off_gain, on_slip, on_gain);
    CHECK(off_slip > 0.5 && on_slip < 0.2);
    CHECK(on_gain > 0.6 * off_gain);
}

// The laws measured in the game (docs/PHYSICS.md, docs/REFERENCE.md), each on the small car.
namespace {
// Double wishbones level at the design height, the tie rod's arm 0.12 m ahead of the wheel's center.
std::map<std::string, std::string> car_on_wishbones(const std::string& controls, const std::string& front = "") {
    auto files = small_car_files();
    std::string& s = files["suspensions.ini"];
    const std::string strut = "TYPE=STRUT\nSTRUT_CAR=0.1,0.5,-0.05\nWBTYRE_BOTTOM=0.05,-0.1,0\n";
    const size_t at = s.find(strut);
    CHECK(at != std::string::npos);
    s.replace(at, strut.size(),
              "TYPE=DWB\nWBCAR_TOP_FRONT=0.4,0.12,0.1\nWBCAR_TOP_REAR=0.4,0.12,-0.1\nWBCAR_BOTTOM_FRONT=0.45,-0.12,0.1\n"
              "WBCAR_BOTTOM_REAR=0.45,-0.12,-0.1\nWBTYRE_TOP=0.1,0.12,0\nWBTYRE_BOTTOM=0.1,-0.12,0\n"
              "WBCAR_STEER=0.4,0,0.12\nWBTYRE_STEER=0.1,0,0.12\n" + front);
    std::string& c = files["car.ini"];
    c.replace(c.find("STEER_RATIO=15\n"), 15, controls);
    return files;
}
} // namespace

TEST(sim_tie_rods_steer) {
    // 0.0025 m of rack a degree of (wheel / ratio): 30 degrees at full lock is 0.075 m, on an arm of 0.12 m.
    const CarSpec spec = read_car_spec(car_on_wishbones("STEER_RATIO=15\nLINEAR_STEER_ROD_RATIO=0.0025\n"), "rods");
    CHECK(std::fabs(spec.steer_rack - 0.075) < 1e-6);
    const double lock = spec.steer_lock / spec.steer_ratio;
    std::printf("  full lock: the front wheels at %.1f degrees\n", lock);
    CHECK(std::fabs(lock - std::asin(0.075 / 0.12) * 180 / 3.14159265358979) < 2);
    const Kinematics k = suspension_kinematics(spec.front, spec.steer_rack);
    CHECK(k.tie && std::fabs(k.heading_at(0, 0, true)) < 1e-3);
    CHECK(k.heading_at(0, 0.03, true) > 0.2 && std::fabs(k.heading_at(0, 0.03, true) + k.heading_at(0, -0.03, false)) < 1e-9);
    // Right on the wheel turns the car right; a ratio below 0 with the arm behind does too.
    const FlatGround ground;
    for (const char* controls : {"STEER_RATIO=15\nLINEAR_STEER_ROD_RATIO=0.0025\n", "STEER_RATIO=-15\nLINEAR_STEER_ROD_RATIO=0.0025\n"}) {
        CarSim car(read_car_spec(car_on_wishbones(controls), "rods"), ground);
        car.place({0, 0, 0}, {0, 0, 1}, 1);
        Controls c;
        c.throttle = 0.5, c.steer = 0.3;
        run(car, c, 3);
        CHECK(car.state().wheels[0].steer < -0.1 && car.state().angular_velocity.y < -0.1);
    }
    // TOE_OUT: the rod longer, its arm ahead: the wheels' fronts apart.
    const CarSpec toed = read_car_spec(car_on_wishbones("STEER_RATIO=15\nLINEAR_STEER_ROD_RATIO=0.0025\n", "TOE_OUT=0.0012\n"), "toe");
    const double toe = suspension_kinematics(toed.front, toed.steer_rack).heading_at(0, 0, true);
    CHECK(std::fabs(toe - 0.01) < 5e-4);
    // Without the rods the ratio alone.
    CHECK(read_car_spec(small_car_files(), "small").steer_rack == 0);
}

TEST(sim_rods_set_the_ride_height) {
    const FlatGround ground;
    const CarSim level(small_car(), ground);
    auto files = small_car_files();
    std::string& s = files["suspensions.ini"];
    for (const char* rod : {"0.08502", "0.06278"}) {
        const size_t at = s.find(rod);
        CHECK(at != std::string::npos);
        s.replace(at, 7, std::to_string(std::atof(rod) + 0.02).substr(0, 7)); // the springs pressed 2 cm more: the body that much higher
    }
    CarSim car(read_car_spec(files, "high"), ground);
    CHECK(std::fabs(car.rest_height() - level.rest_height() - 0.02) < 1e-4);
    car.place({0, 0, 0}, {0, 0, 1});
    run(car, {}, 3);
    CHECK(std::fabs(car.state().position.y - car.rest_height()) < 0.001);
    for (const WheelState& w : car.state().wheels) CHECK(std::fabs(w.travel + 0.02) < 1e-3);
}

TEST(sim_tires_carry_what_the_wheels_do) {
    // Cornering: each tire pressed by all it carries, the anti-roll bar's share with it.
    const FlatGround ground;
    CarSim car = pad_car(60);
    Controls c;
    c.throttle = 0.3, c.steer = 0.25;
    run(car, c, 2);
    const CarState& s = car.state();
    CHECK(std::fabs(s.wheels[0].load - s.wheels[1].load) > 500);
    double load = 0;
    for (size_t i = 0; i < 4; ++i) {
        CHECK(std::fabs(s.wheels[i].load - 220000 * s.wheels[i].deflection) < 1);
        load += s.wheels[i].load;
    }
    CHECK(std::fabs(load - 1000 * 9.81) < 300);
}

TEST(sim_tire_state) {
    // Cold and low: less grip, and the slip of its peak by the grip and the pressure.
    auto files = small_car_files();
    std::string& t = files["tyres.ini"];
    const std::string more = "PRESSURE_IDEAL=30\nPRESSURE_D_GAIN=0.005\nPRESSURE_FLEX_GAIN=0.4\n";
    for (size_t at = 0; (at = t.find("FALLOFF_SPEED=3\n", at)) != std::string::npos; at += 16 + more.size()) t.insert(at + 16, more);
    t += "[THERMAL_FRONT_1]\nPERFORMANCE_CURVE=warm.lut\n[THERMAL_REAR_1]\nPERFORMANCE_CURVE=warm.lut\n";
    files["warm.lut"] = "0|0.8\n80|1\n";
    const FlatGround ground;
    const CarSpec spec = read_car_spec(files, "small");
    CHECK(spec.front.tyre.performance.size() == 2);
    double slowed[2]{};
    for (const bool cold : {false, true}) {
        CarSim car(spec, ground);
        car.place({0, 0, 0}, {0, 0, 1}, 1);
        for (size_t i = 0; i < 4; ++i) car.set_tyre_state(i, cold ? 20 : 80, cold ? 25 : 30);
        Controls c;
        c.throttle = 1;
        while (car.forward_speed() < 25) car.step(c);
        c = {}, c.brake = 1, c.clutch = 1;
        run(car, c, 0.5); // (locked)
        const double from = car.forward_speed();
        run(car, c, 0.5);
        slowed[cold] = from - car.forward_speed();
    }
    std::printf("  locked, 0.5 s: warm %.2f m/s, cold and low %.2f\n", slowed[0], slowed[1]);
    CHECK(std::fabs(slowed[1] / slowed[0] - 0.85 * 0.975) < 0.03);
}

TEST(sim_rolling_resistance_by_load) {
    TyreSpec t;
    t.rolling_resistance_0 = 12, t.rolling_resistance_1 = 0.001;
    CHECK(std::fabs(rolling_resistance(t, 3000, 0) - 48) < 1e-6);
    CHECK(rolling_resistance(t, 3000, 30) > rolling_resistance(t, 3000, 0));
}
