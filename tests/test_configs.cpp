// Custom Shaders Patch's configs (openac/configs): the project's list read, what to fetch, and the service against a
// GitHub made up here (its own small files, none of the project's).

#include "test_framework.h"

#include "base/file.h"
#include "openac/base/json.h"
#include "openac/configs/repo.h"
#include "openac/configs/service.h"

#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>
#include <thread>

using namespace openac;
using namespace openac::configs;

namespace {

Bytes bytes_of(std::string_view s) { return Bytes(s.begin(), s.end()); }

// A repository: its files at a commit, answered as GitHub's API and raw host do.
struct FakeHub {
    std::mutex m;
    std::string commit = "c1";
    std::map<std::string, std::string> files;
    std::map<std::string, std::string> served_wrong; // path -> what raw gives instead
    std::map<std::string, std::string> lfs;          // path -> the file whose pointer `files` has
    int requests = 0;

    std::string tree_json() {
        json::Value tree = json::Value(json::Value::Array{});
        for (const auto& [path, text] : files) {
            json::Value e;
            e.set("path", path), e.set("mode", "100644"), e.set("type", "blob");
            e.set("sha", blob_sha(bytes_of(text))), e.set("size", double(text.size()));
            tree.push(e);
        }
        json::Value d;
        d.set("sha", "tree-" + commit), d.set("tree", tree), d.set("truncated", false);
        return d.write();
    }
    steam::HttpResponse get(const std::string& url) {
        std::lock_guard lock(m);
        ++requests;
        steam::HttpResponse r;
        const std::string api = "https://api.github.com/repos/o/r";
        const std::string raw = "https://raw.githubusercontent.com/o/r/" + commit + "/";
        std::string body;
        if (url == api + "/branches/master") body = "{\"name\":\"master\",\"commit\":{\"sha\":\"" + commit + "\"}}";
        else if (url == api + "/git/trees/" + commit + "?recursive=1") body = tree_json();
        else if (url.rfind(raw, 0) == 0 && files.count(url.substr(raw.size())))
            body = served_wrong.count(url.substr(raw.size())) ? served_wrong[url.substr(raw.size())] : files[url.substr(raw.size())];
        else if (const std::string media = "https://media.githubusercontent.com/media/o/r/" + commit + "/";
                 url.rfind(media, 0) == 0 && lfs.count(url.substr(media.size())))
            body = lfs[url.substr(media.size())];
        else return r.status = 404, r;
        r.status = 200, r.body = bytes_of(body);
        return r;
    }
};

Service::Options options_for(FakeHub& hub, const std::string& folder) {
    Service::Options o;
    o.folder = folder, o.repo = "o/r", o.threads = 3;
    o.get = [&hub](const std::string& url) { return hub.get(url); };
    return o;
}

// Waits (2 s at most) for `done` of the service's snapshot.
template <class F> bool wait_for(Service& s, F done) {
    for (int i = 0; i < 400; ++i) {
        if (done(s.snapshot())) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

std::string text_at(const std::string& path) {
    const auto b = gt3r::read_host_file(path);
    return b ? std::string(b->begin(), b->end()) : "";
}

} // namespace

TEST(configs_blob_ids) {
    // Git's ids of an empty blob and of "hello\n", as `git hash-object` gives them.
    CHECK(blob_sha({}) == "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391");
    CHECK(blob_sha(bytes_of("hello\n")) == "ce013625030ba8dba906f756967f9e9ca394464a");
    CHECK(lfs_size(bytes_of("version https://git-lfs.github.com/spec/v1\noid sha256:ab\nsize 1234\n")) == u64(1234));
    CHECK(!lfs_size(bytes_of("[ABOUT]\n")));
    CHECK(url_path("config/tracks/a b+c.ini") == "config/tracks/a%20b%2Bc.ini");
}

TEST(configs_tree_and_plan) {
    const std::string tree_json = R"({"sha":"t","tree":[
        {"path":"README.md","type":"blob","sha":"r1","size":10},
        {"path":"config","type":"tree","sha":"d1"},
        {"path":"config/tracks/alpha.ini","type":"blob","sha":"a1","size":100},
        {"path":"config/tracks/alpha__poles.kn5","type":"blob","sha":"k1","size":5000},
        {"path":"config/tracks/common/conditions.ini","type":"blob","sha":"c1","size":50},
        {"path":"config/cars/kunos/beta.ini","type":"blob","sha":"b1","size":70},
        {"path":"config/cars/common/lights.ini","type":"blob","sha":"l1","size":30},
        {"path":"textures/cars/beta/x.dds","type":"blob","sha":"x1","size":900}]})";
    const auto tree = parse_tree(tree_json, "c9");
    CHECK(tree && tree->commit == "c9" && tree->files.size() == 6); // README and the folder left out
    CHECK(count_tracks(*tree) == 1 && count_cars(*tree) == 1);
    CHECK(in_set("config/tracks/alpha.ini") && !in_set("config/tracks/alpha__poles.KN5") && !in_set("textures/cars/beta/x.dds"));
    CHECK(tree->find("CONFIG/tracks/ALPHA.ini") != nullptr);

    // Nothing held: the set, not the model or the textures.
    Plan p = plan_update(*tree, Held{});
    CHECK(p.fetch.size() == 4 && p.bytes == 250 && p.remove.empty());
    CHECK(p.tracks == std::vector<std::string>{"alpha"} && p.cars == std::vector<std::string>{"beta"});
    // Held with the model, one config changed upstream, one gone.
    Held h;
    h.commit = "c8";
    h.files = {{"config/tracks/alpha.ini", "a0"}, {"config/tracks/alpha__poles.kn5", "k0"}, {"config/tracks/common/conditions.ini", "c1"},
               {"config/cars/kunos/beta.ini", "b1"}, {"config/cars/common/lights.ini", "l1"}, {"config/tracks/gone.ini", "g1"}};
    p = plan_update(*tree, h);
    CHECK(p.fetch.size() == 2 && p.bytes == 5100); // alpha's config and its model
    CHECK(p.remove == std::vector<std::string>{"config/tracks/gone.ini"});
    CHECK(p.tracks == std::vector<std::string>{"alpha"} && p.cars.empty());
    // Kept as JSON and read back.
    CHECK(read_held(write_held(h)).files == h.files && read_held(write_held(h)).commit == "c8");
    const auto again = read_tree(write_tree(*tree));
    CHECK(again && again->files.size() == 6 && again->commit == "c9");
    const Entry* poles = again->find("config/tracks/alpha__poles.kn5");
    CHECK(poles && poles->sha == "k1" && poles->size == 5000);

    // A config's models: values ending in .kn5 that are files beside the configs.
    const std::string config = "[MODEL_REPLACEMENT_0]\nFILE=alpha.kn5\nINSERT = alpha__poles.kn5 ; the poles\nINSERT_AFTER=x\n"
                               "[X]\nLIST = other.kn5, ALPHA__POLES.kn5\n";
    const auto extras = track_extras(*tree, config, Held{});
    CHECK(extras.size() == 1 && extras[0].path == "config/tracks/alpha__poles.kn5");
    Held with;
    with.files["config/tracks/alpha__poles.kn5"] = "k1";
    CHECK(track_extras(*tree, config, with).empty());
    CHECK(track_config(*tree, "Alpha") != nullptr && track_config(*tree, "gamma") == nullptr);
}

TEST(configs_service_fetches_checks_and_updates) {
    FakeHub hub;
    hub.files = {{"config/tracks/alpha.ini", "[MODEL_REPLACEMENT_0]\nINSERT=alpha__poles.kn5\n"},
                 {"config/tracks/alpha__poles.kn5", std::string(3000, 'k')},
                 {"config/tracks/common/conditions.ini", "[CONDITION_0]\nNAME=NIGHT\n"},
                 {"config/cars/kunos/beta.ini", "[LIGHT_0]\n"},
                 {"README.md", "x"}};
    const std::string folder = (gt3r::test::temp_dir("configs-service") / "csp").generic_string();
    {
        // The set fetched by itself at the first check; the track's model only once it is chosen.
        Service s(options_for(hub, folder));
        CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.set == Service::Set::Current; }));
        Service::Snapshot n = s.snapshot();
        CHECK(n.commit == "c1" && n.tracks == 1 && n.cars == 1 && n.queue.empty() && n.arrived == 1);
        CHECK(text_at(folder + "/config/cars/kunos/beta.ini") == "[LIGHT_0]\n");
        CHECK(!gt3r::host_path_exists(folder + "/config/tracks/alpha__poles.kn5"));
        s.want_track("alpha");
        CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.arrived == 2; }));
        CHECK(text_at(folder + "/config/tracks/alpha__poles.kn5").size() == 3000);
        CHECK(s.snapshot().extras_bytes == 3000);
        s.want_track("gamma"); // no config: nothing
    }
    {
        // Kept between runs: the next start's check finds it current.
        hub.requests = 0;
        Service s(options_for(hub, folder));
        CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.set == Service::Set::Current; }));
        CHECK(hub.requests == 1 && s.snapshot().tracks == 1); // the branch alone
    }
    // A newer commit: a config changed, the model changed, the car's gone, a track new.
    {
        std::lock_guard lock(hub.m);
        hub.commit = "c2";
        hub.files["config/tracks/alpha.ini"] = "[MODEL_REPLACEMENT_0]\nINSERT=alpha__poles.kn5\n; v2\n";
        hub.files["config/tracks/alpha__poles.kn5"] = std::string(3100, 'k');
        hub.files.erase("config/cars/kunos/beta.ini");
        hub.files["config/tracks/delta.ini"] = "[ABOUT]\n";
    }
    {
        Service s(options_for(hub, folder));
        CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.set == Service::Set::Updates; }));
        Service::Snapshot n = s.snapshot();
        CHECK(n.update_files == 3 && n.update_bytes == hub.files["config/tracks/alpha.ini"].size() + 3100 + 8);
        CHECK(n.update_tracks == (std::vector<std::string>{"alpha", "delta"}) && n.commit == "c1"); // waits for update()
        s.update();
        CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.set == Service::Set::Current && n.queue.empty(); }));
        n = s.snapshot();
        CHECK(n.commit == "c2" && n.tracks == 2 && n.cars == 0);
        CHECK(text_at(folder + "/config/tracks/alpha.ini").find("v2") != std::string::npos);
        CHECK(text_at(folder + "/config/tracks/alpha__poles.kn5").size() == 3100);
        CHECK(!gt3r::host_path_exists(folder + "/config/cars/kunos/beta.ini"));
    }
}

TEST(configs_service_takes_a_git_lfs_file) {
    FakeHub hub;
    const std::string model(5000, 'm');
    hub.files = {{"config/tracks/eta.ini", "INSERT=eta__big.kn5\n"},
                 {"config/tracks/eta__big.kn5", "version https://git-lfs.github.com/spec/v1\noid sha256:00\nsize 5000\n"}};
    hub.lfs["config/tracks/eta__big.kn5"] = model;
    const std::string folder = (gt3r::test::temp_dir("configs-lfs") / "csp").generic_string();
    Service s(options_for(hub, folder));
    CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.set == Service::Set::Current; }));
    s.want_track("eta");
    CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.arrived == 2; }));
    CHECK(text_at(folder + "/config/tracks/eta__big.kn5") == model && s.snapshot().extras_bytes == 5000);
    // Held: not fetched again.
    s.want_track("eta");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(s.snapshot().queue.empty() && s.snapshot().arrived == 2);
}

TEST(configs_service_refuses_a_wrong_file) {
    FakeHub hub;
    hub.files = {{"config/tracks/alpha.ini", "[ABOUT]\n"}, {"config/tracks/b.ini", "[ABOUT]\n"}};
    hub.served_wrong["config/tracks/b.ini"] = "[ABOUT]\nchanged\n";
    const std::string folder = (gt3r::test::temp_dir("configs-wrong") / "csp").generic_string();
    Service s(options_for(hub, folder));
    CHECK(wait_for(s, [](const Service::Snapshot& n) { return !n.queue.empty() && n.queue[0].state == Service::Job::State::Failed; }));
    const Service::Snapshot n = s.snapshot();
    CHECK(n.queue[0].key == "configs" && n.queue[0].why.find("not the file git lists") != std::string::npos);
    CHECK(n.commit.empty() && !gt3r::host_path_exists(folder + "/config/tracks/b.ini"));
    // Served right again: Try again finishes it.
    {
        std::lock_guard lock(hub.m);
        hub.served_wrong.clear();
    }
    s.try_again("configs");
    CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.set == Service::Set::Current && n.queue.empty(); }));
}

TEST(configs_service_offline) {
    const std::string folder = (gt3r::test::temp_dir("configs-offline") / "csp").generic_string();
    Service::Options o;
    o.folder = folder;
    o.get = [](const std::string&) { return steam::HttpResponse{}; };
    Service s(o);
    CHECK(wait_for(s, [](const Service::Snapshot& n) { return n.set == Service::Set::Offline; }));
    CHECK(s.snapshot().problem == "Can't reach GitHub" && s.snapshot().queue.empty());
}
