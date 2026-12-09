// Car against car (sim/contact): hulls, where they touch, and what a touch does to both.

#include "small_car.h"
#include "test_framework.h"

#include "openac/sim/contact.h"

#include <cmath>

using namespace openac;
using namespace openac::sim;

namespace {

CarSpec small_car(float mass = 1000) {
    CarSpec s = read_car_spec(small_car_files(), "small");
    s.mass = mass;
    return s;
}

struct Seen {
    double deepest = 0, hardest = 0, fastest = 0; // m into each other; m/s: the first approach, any car's speed after it
};
// Two cars rolling freely, their clutches down, with touches between them solved each step.
Seen roll(CarSim& a, CarSim& b, double seconds, const Controls& ca, const Controls& cb) {
    Seen r;
    Footprint pa, pb;
    std::vector<Contact> c;
    for (int i = 0; i < int(seconds / CarSim::kStep); ++i) {
        a.step(ca), b.step(cb);
        footprint(a, pa), footprint(b, pb), c.clear();
        const Touch t = touch(pa, pb, (a.state().position.y + b.state().position.y) / 2);
        if (t.count) c.push_back({&a, &b, t});
        if (t.count) solve(c), r.hardest = std::max(r.hardest, c[0].approach);
        for (int k = 0; k < t.count; ++k) r.deepest = std::max(r.deepest, t.depth[size_t(k)]);
        if (r.hardest > 0) r.fastest = std::max({r.fastest, a.speed(), b.speed()});
    }
    return r;
}
Controls rolling() {
    Controls c;
    c.clutch = 1;
    return c;
}

} // namespace

TEST(contact_footprints) {
    const FlatGround ground;
    CarSim a(small_car(), ground), b(small_car(), ground);
    a.place({0, 0, 0}, {0, 0, 1}), b.place({3, 0, 0}, {0, 0, 1});
    Footprint pa, pb;
    footprint(a, pa), footprint(b, pb);
    CHECK(pa.outline.size() == 4 && std::fabs(pa.high - 1.4) < 0.05 && std::fabs(pa.low - 0.15) < 0.05);
    CHECK(std::fabs((apart(pa, pb)) - (3 - 1.7)) < 0.01);
    CHECK(touch(pa, pb, 0.5).count == 0);
    b.place({1.6, 0, 1}, {0, 0, 1}), footprint(b, pb);
    const Touch t = touch(pa, pb, 0.5);
    CHECK(t.count == 2 && t.normal.x > 0.999);
    CHECK(std::fabs((t.depth[0]) - (0.1)) < 0.01);
    CHECK(std::fabs((t.points[0].x) - (0.8)) < 0.01);
    CHECK(std::fabs((std::fabs(t.points[0].z - t.points[1].z)) - (2.8)) < 0.02); // all the way they are beside each other
    CHECK(std::fabs((apart(pa, pb)) - (-0.1)) < 0.01);
    b.place({1.6, 5, 1}, {0, 0, 1}), footprint(b, pb); // on a bridge
    CHECK(touch(pa, pb, 0.5).count == 0);
    b.place({0, 0, 4.3}, {1, 0, 1}), footprint(b, pb); // its corner just short of, then in the other's nose
    CHECK(touch(pa, pb, 0.5).count == 0);
    b.place({0, 0, 3.6}, {1, 0, 1}), footprint(b, pb);
    const Touch corner = touch(pa, pb, 0.5);
    CHECK(corner.count >= 1 && corner.normal.z > 0.7);
}

TEST(contact_head_on) {
    const FlatGround ground;
    for (const float mass : {1000.f, 2000.f}) {
        CarSim a(small_car(), ground), b(small_car(mass), ground);
        a.place({0, 0, 0}, {0, 0, 1}), b.place({0, 0, 8}, {0, 0, -1});
        a.set_motion({0, 0, 10}, {}), b.set_motion({0, 0, -10}, {});
        const Seen r = roll(a, b, 0.5, rolling(), rolling());
        CHECK(r.hardest > 18.5 && r.hardest < 20 && r.deepest < 0.05); // (the tires, set down still, take a little)
        const double va = a.state().velocity.z, vb = b.state().velocity.z;
        CHECK(std::fabs((va + vb * mass / 1000) - (10 - 10 * mass / 1000)) < 0.6); // their momentum stays
        CHECK(vb - va > 1 && vb - va < 3); // little of the speed comes back
        CHECK(std::fabs(a.state().angular_velocity.y) < 0.05 && a.state().rotation.matrix().column(1).y > 0.98);
    }
}

TEST(contact_side_by_side) {
    const FlatGround ground;
    CarSim a(small_car(), ground), b(small_car(), ground);
    a.place({0, 0, 0}, {0, 0, 1}), b.place({1.9, 0, 0.8}, {0, 0, 1});
    a.set_motion({0, 0, 30}, {}), b.set_motion({0, 0, 29}, {});
    Controls leans = rolling();
    leans.steer = -0.02; // to the left, into the other
    const Seen r = roll(a, b, 1.5, leans, rolling());
    CHECK(r.hardest > 0 && r.hardest < 3 && r.deepest < 0.05 && r.fastest < 30.5);
    CHECK(b.state().position.x > 2.2 && b.state().position.x - a.state().position.x > 1.6);
    CHECK(a.forward_speed() > 24 && b.forward_speed() > 24);
}

TEST(contact_on_top) {
    const FlatGround ground;
    FlatGround under(1.6); // what the second stands on, then taken away
    CarSim a(small_car(), ground), b(small_car(), under);
    a.place({0, 0, 0}, {0, 0, 1}), b.place({0.1, 1.6, 0.2}, {0, 0, 1});
    under = FlatGround(0);
    const Seen r = roll(a, b, 4, rolling(), rolling());
    CHECK(r.hardest > 0 && r.fastest < 6);
    Footprint pa, pb;
    footprint(a, pa), footprint(b, pb);
    CHECK(r.deepest < 0.1 && pb.low > pa.high - 0.1);                                      // it lies there
    CHECK(pa.low > 0 && a.state().position.y < 0.56 && b.state().rotation.matrix().column(1).y > 0.97); // on its springs
}

// A touch by another car is told from the ground's (the sound plays another car's hit and scrape for it).
TEST(contact_told_from_the_ground) {
    const FlatGround ground;
    CarSim a(small_car(), ground);
    a.place({0, 0, 0}, {0, 0, 1});
    a.step(rolling());
    CHECK(!a.state().body_touching && !a.state().car_touching);
    a.touched({0.8, 0.5, 1}, {1, 0, 0}, 3, 2, true);
    const CarState& s = a.state();
    CHECK(s.car_touching && s.body_touching && !s.ground_touching && s.impact_by_car);
    CHECK(std::fabs(s.car_slide - 2) < 1e-9 && std::fabs(s.impact - 3) < 1e-9 && std::fabs(s.car_point.x - 0.8) < 1e-9);
    a.step(rolling()); // a step on: no longer touching, the hit kept until it is taken
    CHECK(!a.state().car_touching && a.state().impact_by_car && a.state().impact > 0);
}
