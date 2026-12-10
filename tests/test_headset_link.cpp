// The headset link (openac/transfer/headset_link.h): found, read and sent to on its own thread, with a headset kept in
// memory that the tests plug in and pull out.

#include "test_framework.h"

#include "openac/transfer/headset_link.h"
#include "openac/transfer/memory_device.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>

using namespace openac;
using namespace openac::transfer;

namespace {

void put(const std::filesystem::path& file, size_t size) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << std::string(size, 'x');
}

// The memory headset, lent to the link: the test keeps it.
class Lent : public Device {
public:
    explicit Lent(MemoryDevice& d) : d_(d) {}
    std::optional<std::vector<Entry>> list(const std::string& f) override { return d_.list(f); }
    bool make_folder(const std::string& p) override { return d_.make_folder(p); }
    bool send(const std::string& from, const std::string& to, const std::function<bool(std::uint64_t)>& sent) override {
        return d_.send(from, to, sent);
    }
    std::optional<std::string> read_text(const std::string& p) override { return d_.read_text(p); }
    bool rename(const std::string& p, const std::string& n) override { return d_.rename(p, n); }
    bool remove(const std::string& p) override { return d_.remove(p); }
    std::optional<Room> room() override { return d_.room(); }
    bool connected() const override { return d_.connected(); }

private:
    MemoryDevice& d_;
};

// A cable the test plugs in: opening it puts a cut cable back when `mended` (on the link's thread, the one using it).
class Cable : public Finder {
public:
    explicit Cable(MemoryDevice& d) : d_(d) {}
    std::atomic<Plug> plug{Plug::None};
    std::atomic<bool> mended{true};
    Plug look(std::string& name) override {
        name = plug == Plug::None ? "" : "Quest 3";
        return plug;
    }
    std::unique_ptr<Device> open() override {
        if (mended) d_.reconnect();
        return std::make_unique<Lent>(d_);
    }

private:
    MemoryDevice& d_;
};

// Until `done` holds of the link's snapshot (true), or 10 s (false).
bool until(const HeadsetLink& link, const std::function<bool(const Snapshot&)>& done) {
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10); std::chrono::steady_clock::now() < end;) {
        if (done(link.snapshot())) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

std::string pc_car(const std::filesystem::path& cars, const std::string& id, size_t kn5) {
    put(cars / id / (id + ".kn5"), kn5);
    put(cars / id / "data.acd", 1000);
    return (cars / id).generic_string();
}

std::string install(const std::filesystem::path& g) {
    put(g / "system/data/surfaces.ini", 300);
    put(g / "cfg/audio.ini", 200);
    put(g / "content/sfx/common.bank", 4000);
    put(g / "content/sfx/GUIDs.txt", 900);
    put(g / "content/fonts/system/a.txt", 50);
    put(g / "content/weather/3_clear/weather.ini", 70);
    put(g / "content/texture/clouds/cloud1C.dds", 480);
    return g.generic_string();
}

} // namespace

TEST(headset_link_finds_reads_and_counts) {
    MemoryDevice d;
    d.put_folder("/Android/data/org.openac.app/files");
    d.put_file("/Documents/open-ac/cars/theirs/theirs.kn5", 7000); // only on the headset
    d.put_folder("/Documents/open-ac/tracks");
    auto cable = std::make_unique<Cable>(d);
    Cable& c = *cable;
    HeadsetLink link(std::move(cable));
    const std::filesystem::path pc = gt3r::test::temp_dir("headset-link-read");
    link.set_library({{Kind::Car, "mine", pc_car(pc / "cars", "mine", 5000)}}, install(pc / "ac"));
    CHECK(until(link, [](const Snapshot& s) { return s.sizes.count("cars/mine") && s.sizes.count(kBaseFolder); }));
    CHECK(link.snapshot().plug == Plug::None && !link.snapshot().read);

    c.plug = Plug::AccessOff;
    link.try_again();
    CHECK(until(link, [](const Snapshot& s) { return s.plug == Plug::AccessOff && s.name == "Quest 3"; }));
    c.plug = Plug::Connected;
    link.try_again();
    CHECK(until(link, [](const Snapshot& s) { return s.read && !s.counting; }));
    const Snapshot s = link.snapshot();
    CHECK(s.plug == Plug::Connected && s.contents.app && !s.contents.base_files);
    CHECK(s.contents.cars == std::vector<std::string>{"theirs"});
    CHECK(s.sizes.at("cars/mine") == 6000 && s.sizes.at("cars/theirs") == 7000 && s.sizes.at(kBaseFolder) == 6000);
    CHECK(s.room.free == d.room()->free);

    c.plug = Plug::None; // pulled out
    CHECK(until(link, [](const Snapshot& s) { return s.plug == Plug::None && !s.read; }));
}

TEST(headset_link_sends_base_files_first) {
    MemoryDevice d;
    d.put_folder("/Android/data/org.openac.app/files");
    d.put_folder("/Documents/open-ac/cars");
    auto cable = std::make_unique<Cable>(d);
    cable->plug = Plug::Connected;
    const std::filesystem::path pc = gt3r::test::temp_dir("headset-link-send");
    std::vector<PcItem> items{{Kind::Car, "alpha", pc_car(pc / "cars", "alpha", 3000)}, {Kind::Car, "beta", pc_car(pc / "cars", "beta", 4000)}};
    // (queued before the headset is read: nothing goes until it is)
    HeadsetLink link(std::move(cable));
    link.set_library(items, install(pc / "ac"));
    CHECK(until(link, [](const Snapshot& s) { return s.read && s.sizes.count("cars/beta"); }));
    link.send(Kind::Car, "alpha");
    link.send(Kind::Car, "alpha"); // (once)
    link.send(Kind::Car, "nowhere"); // (not on this PC)
    link.send(Kind::BaseFiles, "");
    link.send(Kind::Car, "beta");
    CHECK(until(link, [](const Snapshot& s) { return s.queue.empty(); }));
    const Snapshot s = link.snapshot();
    CHECK(s.contents.base_files && s.contents.cars == (std::vector<std::string>{"alpha", "beta"}));
    CHECK(s.failure == Failure::None && s.arriving == 0 && s.arrived == 0 && s.batch == 0);
    CHECK(d.size_of("/Documents/open-ac/cars/beta/beta.kn5") == 4000);
    CHECK(d.has(std::string(kAppFiles) + "/" + kBaseFolder + "/cfg/audio.ini"));
    CHECK(s.room.free == d.room()->free);
}

TEST(headset_link_cable_out_and_back) {
    MemoryDevice d;
    d.put_folder("/Android/data/org.openac.app/files");
    d.put_folder("/Documents/open-ac/cars");
    auto cable = std::make_unique<Cable>(d);
    Cable& c = *cable;
    c.plug = Plug::Connected;
    const std::filesystem::path pc = gt3r::test::temp_dir("headset-link-cable");
    HeadsetLink link(std::move(cable));
    link.set_library({{Kind::Car, "alpha", pc_car(pc / "cars", "alpha", 30'000)}, {Kind::Car, "beta", pc_car(pc / "cars", "beta", 40'000)}}, "");
    CHECK(until(link, [](const Snapshot& s) { return s.read && s.sizes.count("cars/beta"); }));
    d.cut_after(50'000); // partway through beta
    c.mended = false;
    link.send(Kind::Car, "alpha");
    link.send(Kind::Car, "beta");
    CHECK(until(link, [](const Snapshot& s) { return s.failure == Failure::CableOut && s.plug == Plug::None; }));
    Snapshot s = link.snapshot();
    CHECK(s.queue.size() == 1 && s.queue[0].id == "beta" && s.arrived == 1 && s.batch == 2);
    CHECK(d.has("/Documents/open-ac/cars/alpha") && !d.has("/Documents/open-ac/cars/beta"));
    CHECK(d.has("/Documents/open-ac/cars/.beta.part"));
    link.send(Kind::BaseFiles, ""); // (no install here: nothing)
    CHECK(link.snapshot().queue.size() == 1);

    c.mended = true; // back: beta goes on
    link.try_again();
    CHECK(until(link, [](const Snapshot& s) { return s.queue.empty() && s.read; }));
    s = link.snapshot();
    CHECK(s.failure == Failure::None && s.contents.cars == (std::vector<std::string>{"alpha", "beta"}));
    CHECK(d.size_of("/Documents/open-ac/cars/beta/beta.kn5") == 40'000 && !d.has("/Documents/open-ac/cars/.beta.part"));
}

TEST(headset_link_no_room_and_no_app) {
    MemoryDevice d(kLeaveFree + 20'000, 0); // room for 20 kB more
    d.put_folder("/Documents/open-ac/cars");
    auto cable = std::make_unique<Cable>(d);
    cable->plug = Plug::Connected;
    const std::filesystem::path pc = gt3r::test::temp_dir("headset-link-room");
    HeadsetLink link(std::move(cable));
    link.set_library({{Kind::Car, "small", pc_car(pc / "cars", "small", 9000)}, {Kind::Car, "big", pc_car(pc / "cars", "big", 60'000)}},
                     install(pc / "ac"));
    CHECK(until(link, [](const Snapshot& s) { return s.read && s.sizes.count("cars/big"); }));
    link.send(Kind::BaseFiles, ""); // open-ac never opened on the headset
    link.send(Kind::Car, "small");
    CHECK(until(link, [](const Snapshot& s) { return s.queue.empty(); }));
    Snapshot s = link.snapshot();
    CHECK(s.failure == Failure::NoApp && s.contents.cars == std::vector<std::string>{"small"});
    link.send(Kind::Car, "big"); // 61 kB: does not fit
    CHECK(until(link, [](const Snapshot& s) { return s.failure == Failure::NoRoom; }));
    s = link.snapshot();
    CHECK(s.queue.empty() && s.failed == "big" && s.short_by == 61'000 - (20'000 - 10'000));
    CHECK(!d.has("/Documents/open-ac/cars/.big.part"));
    link.try_again();
    CHECK(until(link, [](const Snapshot& s) { return s.failure == Failure::None; }));
}
