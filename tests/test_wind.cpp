// The wind (sim/wind.h, docs/PHYSICS.md "Wind"): what a wing meets in it, its gusts, its factor aloft, and the
// arguments and session that carry it (src/app/args_file.h, launcher/session.h).

#include "small_car.h"
#include "test_framework.h"

#include "openac/launcher/session.h"
#include "openac/light/made_weather.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/car_spec.h"
#include "openac/sim/track_collision.h"
#include "openac/sim/wind.h"

#include "args_file.h"
#include "drive.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>

using namespace openac;
using namespace openac::sim;

namespace {

// How fast a car flying level at 30 m/s along +z, high above the ground, slows in its first tenth of a second (m/s^2)
// in the air given: its one wing all drag (chord 1 m, span 2 m, cd 0.5), no lift.
double slowing_in(const V3& air) {
    auto files = small_car_files();
    files["cl.lut"] = "-10|0\n10|0\n";
    files["cd.lut"] = "-10|0.5\n10|0.5\n";
    const FlatGround ground;
    CarSim car(read_car_spec(files, "winged"), ground);
    car.place({0, 5000, 0}, {0, 0, 1});
    car.set_motion({0, 0, 30}, {0, 0, 0});
    car.set_wind(air);
    const int n = int(0.1 / CarSim::kStep);
    for (int i = 0; i < n; ++i) car.step(Controls{});
    return (30 - car.state().velocity.z) / (n * CarSim::kStep);
}

} // namespace

// The wing meets the car's motion less the wind: a headwind of 10 m/s is drag at 40 m/s, a tailwind at 20; one faster
// than the car pushes it along.
TEST(wind_on_a_wings_drag) {
    const double still = slowing_in({}), head = slowing_in({0, 0, -10}), tail = slowing_in({0, 0, 10}), past = slowing_in({0, 0, 40});
    const double m = read_car_spec(small_car_files(), "small").mass;
    CHECK(std::fabs(still - 0.5 * 1.22 * 30 * 30 * 0.5 * 2 / m) < 0.02 * still); // (kAirDensity 1.22)
    CHECK(std::fabs(head / still - 40.0 * 40 / (30 * 30)) < 0.03);
    CHECK(std::fabs(tail / still - 20.0 * 20 / (30 * 30)) < 0.03);
    CHECK(past < 0 && std::fabs(past / still + 10.0 * 10 / (30 * 30)) < 0.03);
    // A crosswind: drag along the air the wing meets, so it pushes the car sideways too.
    auto files = small_car_files();
    files["cl.lut"] = "-10|0\n10|0\n", files["cd.lut"] = "-10|0.5\n10|0.5\n";
    const FlatGround ground;
    CarSim car(read_car_spec(files, "winged"), ground);
    car.place({0, 5000, 0}, {0, 0, 1});
    car.set_motion({0, 0, 30}, {0, 0, 0}), car.set_wind({10, 0, 0});
    for (int i = 0; i < 50; ++i) car.step(Controls{});
    CHECK(car.state().velocity.x > 0.001);
}

// The gusts: smooth, within kGusts of the mean, the same at the same time; still air has none.
TEST(wind_gusts) {
    double low = 2, high = 0, steepest = 0;
    for (double t = 0; t < 600; t += 0.05) {
        const double g = gust(t);
        low = std::min(low, g), high = std::max(high, g);
        steepest = std::max(steepest, std::fabs(gust(t + 0.05) - g) / 0.05);
    }
    CHECK(low >= 1 - kGusts - 1e-9 && high <= 1 + kGusts + 1e-9);
    CHECK(high - low > kGusts); // (it does sway)
    CHECK(steepest < 0.15);     // (by at most 15% of the mean a second)
    Wind w;
    w.speed = 10, w.heading = 90; // towards +x
    const V3 a = w.at(12.5);
    CHECK(std::fabs(a.x - 10 * gust(12.5)) < 1e-9 && std::fabs(a.z) < 1e-9 && a.y == 0);
    CHECK(length(w.at(12.5) - a) == 0);
    w.gusts = false;
    CHECK(std::fabs(w.at(3).x - 10) < 1e-9);
    CHECK(length(Wind{}.at(5)) == 0);
}

// The wind aloft: the made weather's default near the ground brought up by kWindAloft is the drift its clouds had before
// (7_heavy_clouds' BASE_SPEED_MULT 0.004 x 2500 = 10 m/s); the screens' range in km/h.
TEST(wind_factor_aloft) {
    CHECK(kWindAloft >= 2 && kWindAloft <= 3);
    CHECK(std::fabs(ms_of(light::kMadeWind) * kWindAloft - 0.004 * 2500) < 1e-4);
    CHECK(std::fabs(kmh_of(ms_of(36)) - 36) < 1e-9);
    const render::CloudWeather c = light::made_clouds(0.5f, float(ms_of(light::kMostWind) * kWindAloft));
    CHECK(std::fabs(c.wind - ms_of(60) * 2.5) < 1e-3); // (60 km/h near the ground: 41.7 m/s aloft, not clipped)
    CHECK(launcher::Session{}.wind == light::kMadeWind && launcher::Session::kMostWind == light::kMostWind);
}

// --wind kept in args.txt and read back, its way with it; the game's weather by name has none written.
TEST(wind_args_round_trip) {
    app::DriveOptions d;
    d.made = light::MadeWeather{0.5f}, d.clouds.weather.coverage = 0.5f, d.wind = 32, d.wind_heading = 135;
    const std::vector<std::string> lines = app::with_drive({"--wind", "5", "--xr"}, d, false);
    CHECK(std::count(lines.begin(), lines.end(), "--wind") == 1);
    app::DriveOptions back;
    app::read_look(lines, back);
    CHECK(back.wind && *back.wind == 32 && back.wind_heading && *back.wind_heading == 135);
    // Without a way: the speed alone.
    d.wind_heading.reset(), d.wind = 0;
    app::DriveOptions calm;
    app::read_look(app::with_drive({}, d, false), calm);
    CHECK(calm.wind && *calm.wind == 0 && !calm.wind_heading);
    app::DriveOptions none;
    app::read_look(app::with_drive(lines, app::DriveOptions{}, false), none);
    CHECK(!none.wind);
    // The launcher's session keeps it, held to its range.
    launcher::Session s;
    s.wind = 27;
    const std::string file = (gt3r::test::temp_dir("wind-session") / "session.json").string();
    CHECK(launcher::write_session(file, s));
    CHECK(launcher::read_session(file).wind == 27);
    s.wind = 400;
    launcher::settle(s, launcher::Library{});
    CHECK(s.wind == launcher::Session::kMostWind);
}
