// Thunderstorms (light/storm.h, docs/RAIN.md "Storms"): when and where lightning strikes, when its thunder is heard,
// and which strikes are seen as a bolt.

#include "test_framework.h"

#include "openac/launcher/session.h"
#include "openac/light/bolt.h"
#include "openac/light/storm.h"
#include "openac/sound/thunder.h"
#include "args_file.h"
#include "drive.h"
#include "base/file.h"

#include <algorithm>
#include <cmath>

using namespace openac;
using namespace openac::light;
namespace gr = gt3r::render;

namespace {

std::vector<Strike> an_hour(uint32_t seed, float strength, double step = 1.0 / 60) {
    Storm s(seed);
    s.set_strength(strength);
    std::vector<Strike> all;
    for (double t = 0; t < 3600; t += step)
        for (const Strike& k : s.step(step)) all.push_back(k);
    return all;
}

} // namespace

// The same seed and strength: the same strikes, however the time is stepped; another seed: others.
TEST(storm_strikes_the_same_for_a_seed) {
    const auto a = an_hour(7, 0.6f), b = an_hour(7, 0.6f, 0.25), c = an_hour(8, 0.6f);
    CHECK(!a.empty() && a.size() == b.size());
    bool same = a.size() == b.size();
    for (size_t i = 0; same && i < a.size(); ++i)
        same = a[i].at == b[i].at && a[i].distance == b[i].distance && a[i].bearing == b[i].bearing && a[i].ground == b[i].ground;
    CHECK(same);
    CHECK(c.size() != a.size() || c[0].at != a[0].at);
    // Each in its step, in order.
    for (size_t i = 1; i < a.size(); ++i) CHECK(a[i].at >= a[i - 1].at);
    // None at strength 0.
    CHECK(an_hour(7, 0).empty());
}

// As often as the storm is strong: 1 a minute at its weakest to 8 at its strongest.
TEST(storm_rate) {
    const double weak = double(an_hour(3, 0.01f).size()) / 60, strong = double(an_hour(3, 1).size()) / 60;
    const double half = double(an_hour(3, 0.5f).size()) / 60;
    std::printf("  strikes a minute: %.1f weak, %.1f at half, %.1f strong\n", weak, half, strong);
    CHECK(weak > 0.7 && weak < 1.4);
    CHECK(half > 7.5 && half < 12);
    CHECK(strong > 23 && strong < 29);
}

// Thunder after its flash by the distance over the speed of sound: 3 s a kilometre.
TEST(storm_thunder_delay) {
    Strike s;
    s.at = 100, s.distance = 3430;
    CHECK(std::fabs(s.thunder_at() - 110) < 1e-9);
    s.distance = 343;
    CHECK(std::fabs(s.thunder_at() - 101) < 1e-9);
}

// Most strikes are far (the ring's area grows with its radius); a stronger storm comes closer, a weak one never near.
TEST(storm_near_and_far) {
    const auto strong = an_hour(11, 1), weak = an_hour(11, 0.05f);
    int far = 0, near = 0, ground = 0;
    float weak_nearest = 1e9f;
    for (const Strike& s : strong) {
        CHECK(s.distance >= Storm::kNearestNear - 1 && s.distance <= kHeardReach + 1);
        far += s.distance > kBoltReach, near += s.distance < kCrackReach, ground += s.ground;
    }
    for (const Strike& s : weak) weak_nearest = std::min(weak_nearest, s.distance);
    const double n = double(strong.size());
    CHECK(far / n > 0.5);                     // (the 60% not over the car evenly over the area: 89% of them far)
    CHECK(near / n > 0.05 && near / n < 0.14); // (cracks: the core's within 1.5 km, a quarter of it)
    CHECK(ground / n > 0.25 && ground / n < 0.37); // (a quarter to the ground; of the core's, 40%)
    CHECK(weak_nearest > 5000);
    // At full strength a crack with its bolt every 30 to 90 s; at half, rarely.
    const auto cracks = [](const std::vector<Strike>& all) {
        return double(std::count_if(all.begin(), all.end(), [](const Strike& s) { return s.bolt() && s.thunder() == ThunderKind::Near; })) / 60;
    };
    const double strong_cracks = cracks(strong), half_cracks = cracks(an_hour(11, 0.5f));
    std::printf("  cracks with a bolt a minute: %.2f strong, %.2f at half\n", strong_cracks, half_cracks);
    CHECK(strong_cracks > 0.67 && strong_cracks < 2 && half_cracks < 0.25);
    // No strobe: flashes near enough to see at least kLeastSeenApart apart.
    double last = -1e9, closest = 1e9;
    for (const Strike& s : strong)
        if (s.distance < kBoltReach) closest = std::min(closest, s.at - last), last = s.at;
    CHECK(closest >= Storm::kLeastSeenApart - 1e-9);
}

// A bolt is seen only to the ground and near; a far strike's flash is a faint flicker; thunder's kind by distance.
TEST(storm_visible_flash) {
    Strike s;
    s.at = 0, s.ground = true, s.energy = 1, s.strokes = 3, s.stroke_at = {0, 0.05f, 0.1f, 0};
    s.distance = 800;
    CHECK(s.bolt() && s.thunder() == ThunderKind::Near);
    const float near = s.flash(0.01);
    CHECK(near > 0.7f);
    CHECK(s.flash(0.06) > s.flash(0.045)); // (the second stroke)
    CHECK(s.flash(-0.01) == 0 && s.flash(2) == 0);
    s.distance = 4000;
    CHECK(s.bolt() && s.thunder() == ThunderKind::Mid);
    s.distance = 12000;
    CHECK(!s.bolt() && s.thunder() == ThunderKind::Far);
    CHECK(s.flash(0.01) < 0.03f * near); // (a flicker at most)
    s.distance = 800, s.ground = false;
    CHECK(!s.bolt() && s.flash(0.01) < 0.6f * near); // (within the clouds: no bolt, muffled)
}

// The air takes the high part of far thunder: its cutoff (where the path takes 6 dB) falls with the distance, and a near
// strike's clip holds more of its sound above 1 kHz than a far one's, the far one's rumble at least as long.
TEST(thunder_near_cracks_far_rumbles) {
    CHECK(sound::air_absorption(1000) == 5.0f && sound::air_absorption(4000) > 20 && sound::air_absorption(63) < 0.2f);
    CHECK(sound::heard_cutoff(300) > 3000 && sound::heard_cutoff(15000) < 200); // (about 3.6 kHz and 140 Hz)
    CHECK(sound::heard_cutoff(1000) > sound::heard_cutoff(3000) && sound::heard_cutoff(3000) > sound::heard_cutoff(10000));
    const auto high_share = [](const sound::Clip& c) {
        // Above about 1 kHz: what a first difference keeps (6 dB an octave up) against the whole, over its loudest second.
        double all = 0, high = 0;
        const size_t n = std::min<size_t>(c.pcm.size(), size_t(c.rate));
        for (size_t i = 1; i < n; ++i) {
            const double x = c.pcm[i], d = double(c.pcm[i]) - c.pcm[i - 1];
            all += x * x, high += d * d;
        }
        return high / std::max(all, 1.0);
    };
    const sound::Clip near = sound::make_thunder(400, true, 24000, 1), far = sound::make_thunder(12000, true, 24000, 1);
    CHECK(near.frames > 24000 * 4 && far.frames > 24000 * 4 && near.channels == 1);
    CHECK(high_share(near) > 4 * high_share(far));
    // The same seed, the same clip.
    const sound::Clip again = sound::make_thunder(400, true, 24000, 1);
    CHECK(again.pcm == near.pcm);
}

// --storm kept in args.txt and the launcher's session (its range held), none under the game's weathers.
TEST(storm_args_round_trip) {
    app::DriveOptions d;
    d.made = light::MadeWeather{0.5f}, d.storm = 0.6f;
    const std::vector<std::string> lines = app::with_drive({"--storm", "1", "--xr"}, d, false);
    CHECK(std::count(lines.begin(), lines.end(), "--storm") == 1);
    app::DriveOptions back;
    app::read_look(lines, back);
    CHECK(back.storm && std::fabs(*back.storm - 0.6f) < 1e-4f);
    app::DriveOptions none;
    app::read_look(app::with_drive(lines, app::DriveOptions{}, false), none);
    CHECK(!none.storm);
    launcher::Session s;
    s.storm = 0.25f;
    const std::string file = (gt3r::test::temp_dir("storm-session") / "session.json").string();
    CHECK(launcher::write_session(file, s));
    CHECK(launcher::read_session(file).storm == 0.25f);
    s.storm = 3;
    launcher::settle(s, launcher::Library{});
    CHECK(s.storm == 1);
}

// A bolt's shape (light/bolt.h): the same for a seed; its main channel 64 segments joined end to end from the top to
// the ground, wandering (longer than the straight line, never far off it); its branches below where they leave it,
// fading to their tips; no more than the renderer takes.
TEST(bolt_shape) {
    const gr::Vec3 top{100, 700, 2000}, ground{0, 0, 2000};
    const light::Bolt b = light::make_bolt(top, ground, 7), again = light::make_bolt(top, ground, 7), other = light::make_bolt(top, ground, 8);
    CHECK(b.main.size() == 64 && b.main.front().a.x == top.x && b.main.back().b.y == ground.y);
    CHECK(again.main[20].b.x == b.main[20].b.x && other.main[20].b.x != b.main[20].b.x);
    float along = 0, off = 0;
    for (size_t i = 0; i < b.main.size(); ++i) {
        if (i > 0) CHECK(gr::length(b.main[i].a - b.main[i - 1].b) < 1e-3f);
        along += gr::length(b.main[i].b - b.main[i].a);
        const gr::Vec3 p = b.main[i].b, d = gr::normalize(ground - top);
        off = std::max(off, gr::length((p - top) - d * gr::dot(p - top, d)));
    }
    const float straight = gr::length(top - ground);
    std::printf("  bolt: %.0f m along %.0f m straight, %.0f m off it at most, %zu branch segments\n", double(along), double(straight), double(off), b.branches.size());
    CHECK(along > 1.15f * straight && along < 3 * straight && off > 15 && off < 0.35f * straight);
    CHECK(b.branches.size() >= 32 && b.main.size() + b.branches.size() <= size_t(light::kMostBoltSegments));
    for (const light::BoltSegment& s : b.branches) CHECK(s.b.y <= s.a.y + 60 && s.light_b <= s.light_a + 1e-4f);
}

// A bolt's light: each return stroke re-lights it, the branches the first alone; faint after the last, dark soon.
TEST(bolt_strokes) {
    Strike k;
    k.at = 10, k.ground = true, k.distance = 2000, k.strokes = 3, k.stroke_at = {0, 0.05f, 0.11f, 0};
    CHECK(k.channel(9.9) == 0 && k.channel(10.003) > 0.9f);
    CHECK(k.channel(10.045) < k.channel(10.053)); // (the second stroke)
    CHECK(k.channel(10.053, true) < 0.6f * k.channel(10.053)); // (the branches not re-lit)
    const float linger = k.channel(10.11 + 0.15);
    CHECK(linger > 0.01f && linger < 0.12f);
    CHECK(k.channel(10.11 + 0.6) == 0 && k.channel_ends() < 1);
}
