// Multiplayer (docs/MULTIPLAYER.md): a car's state as sent (net/car_state.h), another player's car predicted from it,
// touching it, and a session's players over loopback (net/session.h).

#include "small_car.h"
#include "test_framework.h"

#include "openac/net/car_state.h"
#include "openac/net/conditions_wire.h"
#include "openac/net/race_wire.h"
#include "openac/net/identity.h"
#include "openac/net/lobby.h"
#include "openac/net/lobby_stage.h"
#include "openac/net/relay.h"
#include "openac/net/session.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

using namespace openac;
using namespace openac::net;
using sim::V3;
using gt3r::net::Address;

namespace {

sim::CarSpec small_car() { return sim::read_car_spec(small_car_files(), "small"); }

// A car going straight at `speed` along +z, turning at `yaw` rad/s, as its machine would send it at `t` ms.
CarSnapshot going(double t, double speed, double yaw = 0, double x = 0) {
    CarSnapshot s;
    s.time = t;
    const double heading = yaw * t / 1000;
    // (constant speed along a circle when turning; straight otherwise)
    if (yaw == 0) {
        s.position = {x, 0.3, speed * t / 1000};
        s.velocity = {0, 0, speed};
    } else {
        const double r = speed / yaw;
        s.position = {x + r * (1 - std::cos(heading)), 0.3, r * std::sin(heading)};
        s.velocity = {speed * std::sin(heading), 0, speed * std::cos(heading)};
    }
    s.rotation = sim::Quat::axis_angle({0, 1, 0}, heading);
    s.angular_velocity = {0, yaw, 0};
    s.rpm = 4321, s.gear = 3, s.throttle = 0.5;
    for (auto& w : s.wheels) w.omega = speed / 0.3, w.contact = true, w.surface = 2, w.load = 2500;
    return s;
}

double angle_between(const sim::Quat& a, const sim::Quat& b) {
    const double d = std::fabs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z);
    return 2 * std::acos(std::min(1.0, d));
}

} // namespace

TEST(net_snapshot_round_trip) {
    CarSnapshot s = going(123456.789, 41.3, 0.2, -1234.5);
    s.steer = -0.37, s.brake = 0.8, s.clutch = 1, s.handbrake = 0.25, s.gear = -1, s.boost = 1.2, s.lights = true, s.horn = true;
    s.wheels[1] = {123.4, -0.0567, 0.21, 3456, -0.12, 0.08, 5, false};
    const gt3r::Bytes b = pack(s);
    CHECK(b.size() == kSnapshotBytes);
    const auto u = unpack(b);
    CHECK(u.has_value());
    CHECK(u->time == s.time);
    CHECK(sim::length(u->position - s.position) < 1e-3);
    CHECK(sim::length(u->velocity - s.velocity) < 0.01);
    CHECK(std::fabs(u->angular_velocity.y - 0.2) < 0.001);
    CHECK(angle_between(u->rotation, s.rotation) < 1e-3);
    CHECK(std::fabs(u->steer + 0.37) < 1e-4 && std::fabs(u->brake - 0.8) < 0.005 && u->clutch == 1);
    CHECK(u->gear == -1 && std::fabs(u->rpm - 4321) <= 1 && std::fabs(u->boost - 1.2) < 0.02);
    CHECK(u->lights && u->horn);
    CHECK(std::fabs(u->wheels[1].omega - 123.4) < 0.05 && std::fabs(u->wheels[1].travel + 0.0567) < 2e-5);
    CHECK(std::fabs(u->wheels[1].steer - 0.21) < 1e-4 && std::fabs(u->wheels[1].load - 3456) <= 10);
    CHECK(u->wheels[1].surface == 5 && !u->wheels[1].contact && u->wheels[0].contact);
    CHECK(!unpack(gt3r::Bytes(kSnapshotBytes - 1)));
}

TEST(net_remote_car_carried) {
    // Straight at 50 m/s, 30 states a second: between them where it truly is.
    RemoteCar r;
    double worst = 0;
    for (double t = 0; t < 2000; t += 33.3) {
        r.receive(going(t, 50), t + 20); // each 20 ms late
        for (double u = t + 20; u < t + 53.3; u += 5) worst = std::max(worst, sim::length(r.at(u).position - going(u, 50).position));
    }
    std::printf("  straight at 50 m/s: at most %.4f m off\n", worst);
    CHECK(worst < 0.01);
    // Turning at 0.5 rad/s: carried on straight between states it falls a little inside or out, by centimetres.
    RemoteCar c;
    double far = 0, turned = 0;
    for (double t = 0; t < 4000; t += 33.3) {
        c.receive(going(t, 30, 0.5), t + 30);
        for (double u = t + 30; u < t + 63.3; u += 5) {
            const sim::CarState s = c.at(u);
            far = std::max(far, sim::length(s.position - going(u, 30, 0.5).position));
            turned = std::max(turned, angle_between(s.rotation, going(u, 30, 0.5).rotation));
        }
    }
    std::printf("  turning: at most %.3f m and %.4f rad off\n", far, turned);
    CHECK(far < 0.1 && turned < 0.002);
    // Not heard from: carried on at most kCarryMax.
    const sim::CarState stale = c.at(4000 + 3000);
    CHECK(sim::length(stale.position - c.newest().position) < 30 * RemoteCar::kCarryMax + 0.01);
    // Its wheels turn with their speed.
    RemoteCar w;
    w.receive(going(0, 3), 0);
    const double t0 = w.at(0).wheels[0].turn, t1 = w.at(100).wheels[0].turn;
    CHECK(std::fabs((t1 - t0) - 3 / 0.3 * 0.1) < 1e-6);
}

TEST(net_remote_car_blends) {
    RemoteCar r;
    r.receive(going(0, 20), 0);
    const V3 before = r.at(100).position;
    // A state that puts it 1 m to the side: no jump where it is drawn, the metre gone within 0.3 s.
    r.receive(going(100, 20, 0, 1.0), 100);
    CHECK(sim::length(r.at(100).position - before) < 1e-6);
    const V3 later = r.at(400).position;
    CHECK(std::fabs(later.x - 1.0) < 0.01);
    // An older state than the newest is dropped.
    r.receive(going(50, 20, 0, -3.0), 400);
    CHECK(std::fabs(r.at(400).position.x - 1.0) < 0.01);
    // Over 5 m off: taken at once.
    r.receive(going(500, 20, 0, 10.0), 500);
    CHECK(std::fabs(r.at(500).position.x - 10.0) < 1e-6);
}

TEST(net_touch_remote) {
    // Ours at 5 m/s into theirs standing (the same car), as its machine last told it: ours keeps about half its speed, as
    // two cars meeting do, and theirs goes on at the rest here until its machine says what it did.
    const sim::FlatGround ground;
    sim::CarSim mine(small_car(), ground), theirs(small_car(), ground);
    mine.place({0, 0, 0}, {0, 0, 1});
    theirs.place({0, 0, 6}, {0, 0, 1});
    for (int i = 0; i < 200; ++i) mine.step({}), theirs.step({}); // settled on their wheels
    RemoteCar remote;
    CarSnapshot told = snapshot(theirs, {}, false, 0);
    remote.receive(told, 0);
    mine.set_motion({0, 0, 5}, {});
    sim::Controls rolling;
    rolling.clutch = 1;
    double hardest = 0, t = 0;
    for (int i = 0; i < 1500; ++i, t += 2) {
        mine.step(rolling);
        theirs.set_state(remote.at(t));
        hardest = std::max(hardest, touch_remote(mine, theirs, remote, t, i == 0));
    }
    const double theirs_now = remote.at(t).velocity.z;
    std::printf("  ours after the touch: %.2f m/s (from 5), theirs %.2f m/s here, approach %.2f m/s\n", mine.state().velocity.z,
                theirs_now, hardest);
    CHECK(hardest > 3);
    CHECK(mine.state().velocity.z > 1.5 && mine.state().velocity.z < 3.5);
    CHECK(theirs_now > 1.5);
    // Its machine's word on it, taken after the touch: the nudge gone, its own answer in its place.
    told.time = t;
    remote.receive(told, t);
    CHECK(std::fabs(remote.at(t + 500).velocity.z) < 1e-3); // (standing: its springs still settling by micrometers)
}

namespace {

gt3r::u16 free_port() {
    gt3r::net::UdpSocket s;
    s.open(0);
    return s.local_port();
}

SessionOptions options(bool host, gt3r::u16 port, const std::string& name, const std::string& track = "test_track") {
    SessionOptions o;
    o.host = host;
    o.port = port;
    o.address = "127.0.0.1:" + std::to_string(port);
    o.wait_s = 10;
    o.me.name = name;
    o.me.car = "car_of_" + name;
    o.track = track;
    o.layout = "";
    return o;
}

} // namespace

TEST(net_session_players_and_states) {
    // A host and two guests: each knows the others; a guest's car reaches the other guest through the host.
    const gt3r::u16 port = free_port();
    std::unique_ptr<Session> host, a, b;
    std::string err_h, err_a, err_b;
    SessionOptions ho = options(true, port, "HOST");
    ho.players = 3;
    std::thread th([&] { host = Session::start(ho, &err_h); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    std::thread ta([&] { a = Session::start(options(false, port, "PIXEL"), &err_a); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    b = Session::start(options(false, port, "KOOPA"), &err_b);
    ta.join(), th.join();
    CHECK(host && a && b);
    if (!host || !a || !b) {
        std::printf("  %s | %s | %s\n", err_h.c_str(), err_a.c_str(), err_b.c_str());
        return;
    }
    CHECK(host->me().id == 0 && a->me().id == 1 && b->me().id == 2);
    CHECK(host->others().size() == 2 && a->others().size() == 2 && b->others().size() == 2);
    CHECK(a->others()[0].name == "HOST" && a->others()[1].car == "car_of_KOOPA");
    std::map<int, int> got_host, got_a, got_b;
    for (int i = 0; i < 100; ++i) {
        a->send_state(going(a->session_ms(), 10));
        b->send_state(going(b->session_ms(), 10));
        host->send_state(going(host->session_ms(), 10));
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        host->poll([&](int id, const CarSnapshot&) { ++got_host[id]; }, {});
        a->poll([&](int id, const CarSnapshot&) { ++got_a[id]; }, {});
        b->poll([&](int id, const CarSnapshot&) { ++got_b[id]; }, {});
    }
    std::printf("  host got %d %d; PIXEL got %d %d; KOOPA got %d %d\n", got_host[1], got_host[2], got_a[0], got_a[2], got_b[0], got_b[1]);
    CHECK(got_host[1] > 80 && got_host[2] > 80);
    CHECK(got_a[0] > 80 && got_a[2] > 80 && got_a[1] == 0);
    CHECK(got_b[0] > 80 && got_b[1] > 80);
    CHECK(std::fabs(a->session_ms() - host->session_ms()) < 5);
    // The game's messages (the traffic's): a guest's to the host and the other guest, the host's to both, each with
    // whose it is; reliable ones every one, in order.
    std::map<int, std::vector<int>> msgs_host, msgs_a, msgs_b;
    for (int i = 0; i < 20; ++i) {
        CHECK(a->send_message(gt3r::Bytes{7, gt3r::u8(i)}, true));
        CHECK(host->send_message(gt3r::Bytes{9, gt3r::u8(i)}, true));
    }
    CHECK(!a->send_message(gt3r::Bytes(Session::kMaxGameMessage + 1, 0), true));
    for (int i = 0; i < 200 && (msgs_b[1].size() < 20 || msgs_b[0].size() < 20 || msgs_host[1].size() < 20 || msgs_a[0].size() < 20); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        host->poll({}, {}, {}, [&](int id, gt3r::ByteSpan m) { msgs_host[id].push_back(m[1]); });
        a->poll({}, {}, {}, [&](int id, gt3r::ByteSpan m) { msgs_a[id].push_back(m[1]); });
        b->poll({}, {}, {}, [&](int id, gt3r::ByteSpan m) { msgs_b[id].push_back(m[1]); });
    }
    std::vector<int> in_order(20);
    for (int i = 0; i < 20; ++i) in_order[size_t(i)] = i;
    CHECK(msgs_host[1] == in_order && msgs_b[1] == in_order && msgs_a[0] == in_order && msgs_b[0] == in_order);
    CHECK(msgs_a[1].empty() && msgs_host[0].empty()); // (not back to whose they are)
    // A guest leaving: the others are told.
    int left = -1;
    b->close();
    for (int i = 0; i < 100 && left < 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        host->poll({}, {});
        a->poll({}, [&](int id) { left = id; });
    }
    CHECK(left == 2);
    CHECK(a->others().size() == 1);
    // The host leaving ends a guest's session.
    host->close();
    for (int i = 0; i < 100 && !a->over(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)), a->poll({}, {});
    CHECK(a->over());
}

TEST(net_session_refuses_another_track) {
    const gt3r::u16 port = free_port();
    std::unique_ptr<Session> host;
    std::string err_h, err_g;
    SessionOptions ho = options(true, port, "HOST");
    ho.wait_s = 3;
    std::thread th([&] { host = Session::start(ho, &err_h); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const auto g = Session::start(options(false, port, "LOST", "another_track"), &err_g);
    th.join();
    CHECK(!g && err_g.find("refused") != std::string::npos && err_g.find("test_track") != std::string::npos);
    CHECK(!host && err_h == "no one joined in time");
    std::printf("  %s\n", err_g.c_str());
}

TEST(net_identity_is_standard_ed25519) {
    // RFC 8032's first test vector (the empty message): the lobby service checks signatures with Go's crypto/ed25519.
    const auto hex = [](const char* s) {
        gt3r::Bytes b;
        for (; s[0] && s[1]; s += 2) b.push_back(gt3r::u8(std::stoi(std::string(s, 2), nullptr, 16)));
        return b;
    };
    Identity id;
    const gt3r::Bytes seed = hex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
    std::copy(seed.begin(), seed.end(), id.seed.begin());
    // (the public key is made from the seed by load_identity; here by hand through a file)
    const std::string file = (std::filesystem::temp_directory_path() / "openac_test_identity.key").string();
    {
        std::ofstream out(file, std::ios::binary);
        out << "open-ac identity 1\nnWGxne_9WmC6hEr0kuwsxERJxWl7MmkZcDusAxyuf2A\n";
    }
    const auto loaded = load_identity(file);
    CHECK(loaded.has_value());
    if (!loaded) return;
    CHECK(loaded->seed == id.seed);
    CHECK(gt3r::Bytes(loaded->public_key.begin(), loaded->public_key.end()) ==
          hex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"));
    const auto sig = sign(*loaded, {});
    CHECK(gt3r::Bytes(sig.begin(), sig.end()) ==
          hex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"));
    CHECK(verify(loaded->public_key, sig, {}));
    const std::string m = "xeleenet-session-v1\nnonce\nkey";
    const gt3r::ByteSpan msg(reinterpret_cast<const gt3r::u8*>(m.data()), m.size());
    auto s2 = sign(*loaded, msg);
    CHECK(verify(loaded->public_key, s2, msg));
    s2[5] ^= 1;
    CHECK(!verify(loaded->public_key, s2, msg));
    CHECK(public_key_text(*loaded) == "11qYAYKxCrfVS_7TyWQHOg7hcvPapiMlrwIaaPcHURo");
    std::filesystem::remove(file);
}

TEST(net_identity_kept_and_never_replaced) {
    const auto dir = std::filesystem::temp_directory_path() / "openac_test_identity_dir";
    std::filesystem::create_directories(dir);
    const std::string file = (dir / "identity.key").string();
    std::filesystem::remove(file);
    const auto made = load_identity(file);
    CHECK(made.has_value());
    const auto again = load_identity(file);
    CHECK(again && made && again->public_key == made->public_key); // the same player next time
    {
        std::ofstream out(file, std::ios::binary);
        out << "something else\n";
    }
    std::string why;
    CHECK(!load_identity(file, &why) && why.find("can read") != std::string::npos); // malformed: refused, not replaced
    {
        std::ifstream in(file);
        std::string first;
        std::getline(in, first);
        CHECK(first == "something else");
    }
    std::filesystem::remove_all(dir);
}

TEST(net_lobby_through_the_service) {
    // A host and a guest getting together by a lobby code, then linked; with a lobby service at OPENAC_TEST_LOBBY_URL
    // (one run locally: rhythmerc/lobby-service, `XELEENET_TOKEN_KEY=dev xeleenet -stun 127.0.0.1:3478`).
    const char* url = std::getenv("OPENAC_TEST_LOBBY_URL");
    if (!url || !*url) SKIP("no lobby service (OPENAC_TEST_LOBBY_URL)");
    SessionOptions ho = options(true, 0, "HOST");
    ho.lobby_url = url;
    std::string code_seen;
    ho.on_code = [&](const std::string& c) { code_seen = c; };
    std::unique_ptr<Session> host, guest;
    std::string err_h, err_g;
    std::thread th([&] { host = Session::start(ho, &err_h); });
    for (int i = 0; i < 500 && code_seen.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(code_seen.size() == 6);
    SessionOptions go = options(false, 0, "GUEST");
    go.lobby_url = url, go.code = code_seen;
    guest = Session::start(go, &err_g);
    th.join();
    std::printf("  lobby %s: %s | %s\n", code_seen.c_str(), err_h.c_str(), err_g.c_str());
    CHECK(host && guest);
    if (!host || !guest) return;
    CHECK(host->code() == code_seen && guest->code() == code_seen);
    CHECK(guest->me().id == 1 && guest->others().size() == 1 && guest->others()[0].name == "HOST");
    guest.reset();
    // Through the relay: a guest linking only to the relay's address for the host.
    {
        SessionOptions ho2 = options(true, 0, "HOST2");
        ho2.lobby_url = url;
        std::string code2;
        ho2.on_code = [&](const std::string& c) { code2 = c; };
        std::unique_ptr<Session> h2, g2;
        std::thread t2([&] { h2 = Session::start(ho2, &err_h); });
        for (int i = 0; i < 500 && code2.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        SessionOptions go2 = options(false, 0, "RELAYED");
        go2.lobby_url = url, go2.code = code2, go2.relay_only = true, go2.wait_s = 10;
        g2 = Session::start(go2, &err_g);
        t2.join();
        std::printf("  through the relay: %s | %s\n", err_h.c_str(), err_g.c_str());
        CHECK(h2 && g2);
        if (h2 && g2) {
            // States both ways through it.
            int got_h = 0, got_g = 0;
            for (int i = 0; i < 300 && !(got_h > 5 && got_g > 5); ++i) {
                h2->send_state(going(h2->session_ms(), 10)), g2->send_state(going(g2->session_ms(), 10));
                h2->poll([&](int id, const CarSnapshot&) { got_h += id == 1; }, {});
                g2->poll([&](int id, const CarSnapshot&) { got_g += id == 0; }, {});
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            std::printf("  states through the relay: %d to the host, %d to the guest\n", got_h, got_g);
            CHECK(got_h > 5 && got_g > 5);
        }
    }
    // A third, too late: the lobby is playing.
    SessionOptions late = options(false, 0, "LATE");
    late.lobby_url = url, late.code = code_seen, late.wait_s = 5;
    std::string err_l;
    CHECK(!Session::start(late, &err_l));
    std::printf("  late: %s\n", err_l.c_str());
    // A wrong code.
    SessionOptions wrong = options(false, 0, "WRONG");
    wrong.lobby_url = url, wrong.code = "ZZZZZZ", wrong.wait_s = 5;
    std::string err_w;
    CHECK(!Session::start(wrong, &err_w) && !err_w.empty());
    std::printf("  wrong code: %s\n", err_w.c_str());
}

TEST(net_relay_forwarder_wraps_and_unwraps) {
    // A stand-in for the service's relay: our datagrams to a seat's loopback port reach it wrapped with our ticket and
    // the seat; its datagrams from a seat reach the node from that seat's port; its word that the lobby changed is noted.
    gt3r::net::UdpSocket service, node;
    CHECK(service.open(0) && node.open(0));
    Address service_at, node_at;
    gt3r::net::resolve("127.0.0.1", service.local_port(), service_at);
    gt3r::net::resolve("127.0.0.1", node.local_port(), node_at);
    const std::string ticket = "00112233445566778899aabbccddeeff";
    auto relay = Relay::start(service_at, ticket, node.local_port());
    CHECK(relay != nullptr);
    if (!relay) return;
    const auto receive = [](gt3r::net::UdpSocket& s, Address& from, gt3r::u8* buf, size_t cap) {
        for (int i = 0; i < 200; ++i) {
            if (size_t n = s.recv_from(from, buf, cap)) return n;
            s.wait_readable(5);
        }
        return size_t(0);
    };
    gt3r::u8 buf[2048];
    Address from;
    // Its place kept at once: "XNRL" ticket 255.
    size_t n = receive(service, from, buf, sizeof buf);
    CHECK(n == 21 && std::memcmp(buf, "XNRL", 4) == 0 && buf[4] == 0x00 && buf[19] == 0xff && buf[20] == 255);
    const Address relay_at = from;
    // The node to seat 2.
    const Address seat2 = relay->seat(2);
    int which = -1;
    CHECK(relay->relayed(seat2, &which) && which == 2);
    const gt3r::u8 hello[] = {1, 2, 3};
    node.send_to(seat2, gt3r::ByteSpan(hello, 3));
    n = receive(service, from, buf, sizeof buf);
    while (n == 21 && buf[20] == 255) n = receive(service, from, buf, sizeof buf); // (another keep)
    CHECK(n == 24 && buf[20] == 2 && buf[21] == 1 && buf[23] == 3);
    // Seat 5 to the node: from seat 5's port.
    const gt3r::u8 back[] = {'X', 'N', 'R', 'L', 5, 9, 8};
    service.send_to(relay_at, gt3r::ByteSpan(back, sizeof back));
    n = receive(node, from, buf, sizeof buf);
    CHECK(n == 2 && buf[0] == 9 && buf[1] == 8);
    CHECK(relay->relayed(from, &which) && which == 5);
    // The lobby changed.
    CHECK(!relay->take_changed());
    const gt3r::u8 changed[] = {'X', 'N', 'R', 'L', 254};
    service.send_to(relay_at, gt3r::ByteSpan(changed, sizeof changed));
    bool told = false;
    for (int i = 0; i < 200 && !told; ++i) told = relay->take_changed(), std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(told && !relay->take_changed());
    CHECK(relay->sent() == 1 && relay->received() == 1);
}

TEST(net_session_open_joins_while_driving) {
    // An open session (free roam): the host drives at once, players join one at a time while it polls, the others told of
    // each; the session full at its seats; a guest's leaving told to the rest, its seat taken again.
    const gt3r::u16 port = free_port();
    SessionOptions ho = options(true, port, "HOST");
    ho.players = 3, ho.open = true;
    std::string err;
    auto host = Session::start(ho, &err);
    CHECK(host && host->others().empty());
    if (!host) return;
    std::vector<std::string> host_saw, a_saw;
    std::vector<int> a_left;
    // Joins one guest while everyone already in polls.
    std::vector<Session*> in;
    const auto join = [&](const std::string& name, std::string* why) {
        std::unique_ptr<Session> s;
        std::atomic<bool> done{false};
        std::thread t([&] { s = Session::start(options(false, port, name), why), done = true; });
        while (!done) {
            host->poll({}, {}, [&](const Player& p) { host_saw.push_back(p.name); });
            for (Session* o : in) o->poll({}, [&](int id) { a_left.push_back(id); }, [&](const Player& p) { a_saw.push_back(p.name); });
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        t.join();
        return s;
    };
    std::string why;
    auto a = join("PIXEL", &why);
    CHECK(a && a->me().id == 1 && a->others().size() == 1 && a->others()[0].name == "HOST");
    if (!a) return;
    in.push_back(a.get());
    auto b = join("KOOPA", &why);
    CHECK(b && b->me().id == 2 && b->others().size() == 2);
    if (!b) return;
    for (int i = 0; i < 100 && a_saw.empty(); ++i) a->poll({}, {}, [&](const Player& p) { a_saw.push_back(p.name); }), std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(host_saw == (std::vector<std::string>{"PIXEL", "KOOPA"}));
    CHECK(a_saw == std::vector<std::string>{"KOOPA"} && a->others().size() == 2);
    in.push_back(b.get());
    // Full: a third guest is refused.
    std::string full;
    auto c = join("BOWSER", &full);
    CHECK(!c && full.find("full") != std::string::npos);
    // B leaves: A told, its seat free again; the newcomer gets a new number.
    in.pop_back();
    b.reset();
    for (int i = 0; i < 500 && a_left.empty(); ++i) {
        host->poll({}, {});
        a->poll({}, [&](int id) { a_left.push_back(id); });
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(a_left == std::vector<int>{2} && host->others().size() == 1);
    auto d = join("DAISY", &why);
    CHECK(d && d->me().id == 3);
    // States among all three.
    if (!d) return;
    std::map<int, int> got_a, got_d;
    for (int i = 0; i < 200 && (got_a[3] < 5 || got_d[1] < 5 || got_d[0] < 5); ++i) {
        host->send_state(going(host->session_ms(), 10)), a->send_state(going(a->session_ms(), 10)), d->send_state(going(d->session_ms(), 10));
        host->poll({}, {});
        a->poll([&](int id, const CarSnapshot&) { ++got_a[id]; }, {});
        d->poll([&](int id, const CarSnapshot&) { ++got_d[id]; }, {});
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    CHECK(got_a[3] >= 5 && got_d[1] >= 5 && got_d[0] >= 5);
}

TEST(net_lobby_stage_handed_to_the_drives) {
    // The launcher's lobby (LobbyStage): a host and a guest in it, the host starts it, both hand it to their drives'
    // sessions. The guest's drive links first, before the host's has taken the lobby over (it learns the host's addresses
    // anew); then a race's: the host waits for those who were in.
    const char* url = std::getenv("OPENAC_TEST_LOBBY_URL");
    if (!url || !*url) SKIP("no lobby service (OPENAC_TEST_LOBBY_URL)");
    // Each player's key in a file, as an install's: the launcher's lobby and the drive are the same player.
    const auto dir = std::filesystem::temp_directory_path() / "openac_test_stage";
    std::filesystem::create_directories(dir);
    const std::string host_key = (dir / "host.key").string(), guest_key = (dir / "guest.key").string();
    for (const bool race : {false, true}) {
        net::LobbyStageOptions ho;
        ho.lobby_url = url, ho.name = race ? "RHOST" : "HOST", ho.host = true, ho.identity_file = host_key;
        ho.settings.seats = 3, ho.settings.mode = race ? "race" : "free_roam", ho.settings.track = "test_track";
        std::string why;
        auto host_stage = net::LobbyStage::open(ho, &why);
        CHECK(host_stage != nullptr);
        if (!host_stage) return;
        net::LobbyStageOptions go;
        go.lobby_url = url, go.name = "GUEST", go.code = host_stage->view().code, go.identity_file = guest_key;
        auto guest_stage = net::LobbyStage::open(go, &why);
        CHECK(guest_stage && guest_stage->view().settings.track == "test_track" && guest_stage->view().state == "open");
        if (!guest_stage) return;
        for (int i = 0; i < 300 && host_stage->view().members.size() < 1; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        CHECK(host_stage->view().members.size() == 1 && host_stage->view().members[0].name == "GUEST");
        host_stage->start();
        // The guest's launcher told at once (the service's word through its place at the relay), not at its next call.
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 300 && guest_stage->view().state != "playing"; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        const double told = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  %s: the guest's launcher told of the start in %.2f s\n", race ? "race" : "free roam", told);
        CHECK(guest_stage->view().state == "playing" && told < 2);
        const auto view = host_stage->view();
        host_stage->hand_over(), guest_stage->hand_over();
        // The guest's drive first.
        std::unique_ptr<Session> guest, host;
        std::string err_g, err_h;
        std::atomic<bool> guest_done{false};
        SessionOptions gs = options(false, 0, "GUEST");
        gs.lobby_url = url, gs.code = view.code, gs.wait_s = 20, gs.identity_file = guest_key, gs.back_to_lobby = true;
        std::thread tg([&] { guest = Session::start(gs, &err_g), guest_done = true; });
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        SessionOptions hs = options(true, 0, ho.name);
        hs.lobby_url = url, hs.lobby_id = view.id, hs.code = view.code, hs.players = 3, hs.open = !race, hs.identity_file = host_key;
        hs.back_to_lobby = true;
        host = Session::start(hs, &err_h);
        CHECK(host != nullptr);
        for (int i = 0; i < 2000 && host && !guest_done; ++i) host->poll({}, {}), std::this_thread::sleep_for(std::chrono::milliseconds(5));
        tg.join();
        std::printf("  %s: %s | %s\n", race ? "race" : "free roam", err_h.c_str(), err_g.c_str());
        CHECK(host && guest && guest->me().id == 1 && host->others().size() == 1);
        // Over, back to the launchers' lobby: the guest's drive leaves nothing, the host's opens it again with everyone
        // in it, and its launcher takes it back.
        guest.reset(), host.reset();
        net::LobbyStageOptions back = ho;
        back.lobby_id = view.id, back.code = view.code;
        auto again = net::LobbyStage::open(back, &why);
        CHECK(again != nullptr);
        if (again) {
            const auto v = again->view();
            CHECK(v.state == "open" && v.code == view.code && v.members.size() == 1 && v.members[0].name == "GUEST");
            CHECK(!v.members.empty() && v.members[0].status.where == "driving"); // (as its launcher said at the hand-over)
        }
    }
    std::filesystem::remove_all(dir);
}

TEST(net_player_status_and_conditions) {
    // What a player says of itself, as the service keeps it and back.
    net::PlayerStatus st;
    st.said = true, st.where = "driving", st.ready = true, st.car = "ks_car", st.car_name = "A Car", st.track = false, st.got = 40;
    CHECK(net::PlayerStatus::of(st.to_json()) == st);
    CHECK(!net::PlayerStatus::of(json::Value()).said);
    // The host's conditions: through the wire, its time of day run on at its pace.
    namespace wire = net::conditions_wire;
    wire::Conditions c;
    c.made = true, c.rain = 0.4f, c.cover = 0.7f, c.fog_km = 3.5f, c.wind = 22, c.storm = 0.25f;
    c.hours = 23.5, c.time = 5'000'000'000.0, c.time_speed = 60, c.wetness = 0.6f, c.water = 0.2f, c.density = "heavy";
    const auto got = wire::read(wire::pack(c), 5'000'001'000.0);
    CHECK(got && got->made && got->rain == 0.4f && got->cover == 0.7f && got->fog_km == 3.5f && got->wind == 22 && got->storm == 0.25f);
    CHECK(got && got->time == c.time && got->time_speed == 60 && got->wetness == 0.6f && got->density == "heavy");
    // At 60 times the clock a minute is an hour: 60 s past 23:30 is 00:30.
    CHECK(got && std::abs(wire::hours_at(*got, c.time + 60'000) - 0.5) < 1e-6);
    CHECK(!wire::read(gt3r::Bytes{wire::kConditions, 1}, 0)); // (cut short)
}

TEST(net_race_wire) {
    namespace rw = net::race_wire;
    const auto a = rw::read_ai(rw::ai({3, "ks_mazda_mx5_nd", "00_red", "Mazda MX-5 ND"}));
    CHECK(a && a->index == 3 && a->car == "ks_mazda_mx5_nd" && a->skin == "00_red" && a->name == "Mazda MX-5 ND");
    const auto s = rw::read_start(rw::start({5, 1234567, 5'000'003'000.0, 7}), 5'000'000'000.0);
    CHECK(s && s->laps == 5 && s->seed == 1234567 && s->time == 5'000'003'000.0 && s->ai == 7);
    CHECK(!rw::read_start(rw::start({0, 1, 0, 0}), 0)); // (no laps: no race)
    // Twenty AI cars' states, in as many messages as they take, each within a game message.
    std::vector<std::pair<int, net::CarSnapshot>> cars;
    for (int i = 0; i < 20; ++i) {
        net::CarSnapshot c;
        c.time = 1000 + i, c.position = {double(i), 2, -3}, c.gear = 3;
        cars.push_back({i, c});
    }
    const auto bodies = rw::cars(cars);
    CHECK(bodies.size() >= 2);
    std::vector<std::pair<int, net::CarSnapshot>> back;
    for (const gt3r::Bytes& b : bodies) {
        CHECK(b.size() <= net::Session::kMaxGameMessage);
        for (auto& c : rw::read_cars(b)) back.push_back(c);
    }
    CHECK(back.size() == 20 && back[19].first == 19 && std::abs(back[19].second.position.x - 19) < 1e-3 && back[7].second.gear == 3);
    const auto f = rw::read_finish(rw::finish({true, 4, 312.25, 5, 61.5}));
    CHECK(f && f->ai && f->who == 4 && std::abs(f->time - 312.25) < 1e-3 && f->line == 5 && std::abs(f->best - 61.5) < 1e-3);
}
