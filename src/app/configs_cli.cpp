#include "configs_cli.h"

#include "openac/configs/service.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

namespace openac::app {

namespace {

const char* set_name(configs::Service::Set s) {
    using S = configs::Service::Set;
    return s == S::Missing ? "none held" : s == S::Checking ? "checking" : s == S::Current ? "up to date" : s == S::Updates ? "updates waiting" : "offline";
}

void print(const configs::Service::Snapshot& n) {
    std::printf("%s%s%s; held: %s, %d tracks and %d cars with a config, %.1f MB of extras\n", set_name(n.set), n.problem.empty() ? "" : ": ",
                n.problem.c_str(), n.commit.empty() ? "nothing" : n.commit.substr(0, 10).c_str(), n.tracks, n.cars, double(n.extras_bytes) / 1e6);
    if (n.update_files > 0)
        std::printf("waiting: %d files, %.2f MB, for %zu tracks and %zu cars\n", n.update_files, double(n.update_bytes) / 1e6, n.update_tracks.size(),
                    n.update_cars.size());
    for (const auto& j : n.queue)
        if (j.state == configs::Service::Job::State::Failed) std::printf("%s failed: %s\n", j.key.c_str(), j.why.c_str());
}

// Until nothing is queued or going and the check is over; the progress each second.
void settle(configs::Service& s, unsigned arrived_before, bool want_arrival) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto shown = start;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const configs::Service::Snapshot n = s.snapshot();
        bool going = n.set == configs::Service::Set::Checking;
        for (const auto& j : n.queue) going |= j.state != configs::Service::Job::State::Failed;
        if (want_arrival && n.arrived == arrived_before && n.queue.empty() && !going && Clock::now() - start < std::chrono::seconds(3)) continue;
        if (!going) return;
        if (Clock::now() - shown > std::chrono::seconds(1)) {
            shown = Clock::now();
            for (const auto& j : n.queue)
                if (j.state == configs::Service::Job::State::Going)
                    std::printf("  %s: %d of %d files, %.2f of %.2f MB\n", j.key.c_str(), j.files_done, j.files, double(j.done) / 1e6, double(j.bytes) / 1e6);
        }
    }
}

} // namespace

int configs_cli(int argc, char** argv) {
    std::string folder = configs::default_folder(), what = argc > 2 ? argv[2] : "check", id;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--folder" && i + 1 < argc) folder = argv[++i];
        else id = a;
    }
    if (folder.empty()) return std::fprintf(stderr, "no folder for the app's own files\n"), 1;
    if (what != "check" && what != "update" && !(what == "track" && !id.empty()))
        return std::fprintf(stderr, "open-ac --csp-configs check | update | track <id> [--folder <dir>]\n"), 2;
    configs::Service::Options o;
    o.folder = folder;
    const auto start = std::chrono::steady_clock::now();
    configs::Service s(o);
    settle(s, 0, false);
    if (what == "update" && s.snapshot().set == configs::Service::Set::Updates) {
        const unsigned a = s.snapshot().arrived;
        s.update();
        settle(s, a, true);
    }
    if (what == "track") {
        const unsigned a = s.snapshot().arrived;
        s.want_track(id);
        settle(s, a, true);
    }
    print(s.snapshot());
    std::printf("%.1f s, in %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), folder.c_str());
    for (const auto& j : s.snapshot().queue)
        if (j.state == configs::Service::Job::State::Failed) return 1;
    return 0;
}

} // namespace openac::app
