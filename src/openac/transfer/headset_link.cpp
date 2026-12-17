#include "openac/transfer/headset_link.h"
#include "openac/transfer/headset_log.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace openac::transfer {

std::string key_of(Kind kind, const std::string& id) {
    return kind == Kind::BaseFiles ? std::string(kBaseFolder) : std::string(kind == Kind::Car ? "cars/" : "tracks/") + id;
}

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kLookEvery = std::chrono::seconds(2);

void add_sorted(std::vector<std::string>& ids, const std::string& id) {
    const auto at = std::lower_bound(ids.begin(), ids.end(), id);
    if (at == ids.end() || *at != id) ids.insert(at, id);
}

} // namespace

struct HeadsetLink::State {
    std::unique_ptr<Finder> finder;
    mutable std::mutex m;
    std::condition_variable wake;
    bool stop = false, nudged = false;
    Snapshot snap;
    std::atomic<unsigned> changes{0};
    std::map<std::string, std::string> folders; // this PC's items: key to folder
    std::string game;
    bool to_count = false; // this PC's library not counted yet
    std::thread thread;

    // (Under m.)
    void changed() { changes.fetch_add(1, std::memory_order_relaxed); }
    bool queue_goes() const { return snap.failure == Failure::None || snap.failure == Failure::NoApp; }
    void tally() {
        std::uint64_t a = 0;
        for (const Queued& q : snap.queue) a += q.bytes;
        if (!snap.queue.empty()) a -= std::min(snap.done, snap.queue.front().bytes);
        snap.arriving = a;
    }
    // The headset's own items with no size yet: the first, "" when none.
    std::string uncounted() const {
        if (!snap.read) return {};
        for (const auto& [kind, ids] : {std::pair{Kind::Car, &snap.contents.cars}, std::pair{Kind::Track, &snap.contents.tracks}})
            for (const std::string& id : *ids)
                if (const std::string key = key_of(kind, id); !folders.count(key) && !snap.sizes.count(key)) return key;
        return {};
    }

    bool sleep(Clock::duration d) {
        std::unique_lock lock(m);
        wake.wait_for(lock, d, [&] { return stop || nudged; });
        nudged = false;
        return !stop;
    }
    void count_library();
    void read_all(Device& device);
    void drop(std::unique_ptr<Device>& device);
    void send_next(Device& device, const Queued& next);
    bool count_one(Device& device);
    void run();
};

void HeadsetLink::State::count_library() {
    std::map<std::string, std::string> items;
    std::string from;
    {
        std::lock_guard lock(m);
        if (!to_count) return;
        items = folders, from = game, to_count = false;
    }
    std::map<std::string, std::uint64_t> sizes;
    for (const auto& [key, folder] : items) sizes[key] = folder_item(Kind::Car, "", folder).bytes();
    if (!from.empty()) sizes[kBaseFolder] = base_files_item(from).bytes();
    std::lock_guard lock(m);
    for (const auto& [key, n] : sizes) snap.sizes[key] = n;
    for (Queued& q : snap.queue)
        if (q.bytes == 0 && sizes.count(key_of(q.kind, q.id))) q.bytes = sizes[key_of(q.kind, q.id)];
    snap.counting = !uncounted().empty();
    tally(), changed();
}

void HeadsetLink::State::read_all(Device& device) {
    Contents c = read_contents(device);
    const std::optional<Room> room = device.room();
    if (!device.connected() || !room) return; // (dropped next)
    log_line("headset: read: app " + std::string(c.app ? "yes" : "no") + ", base files " + (c.base_files ? "yes" : "no") +
             ", library " + c.library + ", " + std::to_string(c.cars.size()) + " cars, " + std::to_string(c.tracks.size()) +
             " tracks, " + std::to_string(c.unfinished.size()) + " unfinished, " + std::to_string(room->free / 1'000'000) +
             " MB free");
    std::lock_guard lock(m);
    snap.contents = std::move(c), snap.room = *room, snap.read = true;
    if (snap.failure == Failure::CableOut || (snap.failure == Failure::NoApp && snap.contents.app)) snap.failure = Failure::None;
    snap.counting = !uncounted().empty();
    changed();
}

void HeadsetLink::State::drop(std::unique_ptr<Device>& device) {
    log_line("headset: dropped (the cable out, or it stopped answering)");
    device.reset();
    std::lock_guard lock(m);
    snap.plug = Plug::None, snap.read = false, snap.done = 0, snap.seconds_left = -1;
    if (!snap.queue.empty() && queue_goes()) snap.failure = Failure::CableOut;
    snap.counting = false;
    tally(), changed();
}

void HeadsetLink::State::send_next(Device& device, const Queued& next) {
    Item item;
    std::string library;
    {
        std::lock_guard lock(m);
        library = snap.contents.library;
        const auto f = folders.find(key_of(next.kind, next.id));
        if (next.kind == Kind::BaseFiles) item = base_files_item(game);
        else if (f != folders.end()) item = folder_item(next.kind, next.id, f->second);
    }
    if (item.files.empty()) { // (gone from this PC since)
        std::lock_guard lock(m);
        if (!snap.queue.empty()) snap.queue.erase(snap.queue.begin()), --snap.batch;
        tally(), changed();
        return;
    }
    const std::optional<Room> room = device.room();
    if (!room) return;
    if (item.bytes() + kLeaveFree > room->free) {
        std::lock_guard lock(m);
        std::uint64_t all = 0;
        for (const Queued& q : snap.queue) all += q.bytes;
        all = std::max(all, item.bytes());
        snap.failure = Failure::NoRoom, snap.failed = next.id, snap.short_by = all + kLeaveFree - room->free;
        snap.queue.clear(), snap.arrived = snap.batch = 0, snap.done = 0;
        tally(), changed();
        return;
    }
    Clock::time_point start = Clock::now();
    std::optional<std::uint64_t> first;
    const Sent sent = send_item(device, item, library, [&](std::uint64_t done, std::uint64_t total) {
        std::lock_guard lock(m);
        if (stop) return false;
        const Clock::time_point now = Clock::now();
        if (!first) first = done, start = now;
        const double seconds = std::chrono::duration<double>(now - start).count();
        if (seconds > 0.5 && done > *first) snap.seconds_left = double(total - done) * seconds / double(done - *first);
        snap.done = done;
        if (!snap.queue.empty()) snap.queue.front().bytes = total;
        tally(), changed();
        return true;
    });
    {
        static const char* const kSent[] = {"done", "stopped", "gone", "no app", "no room", "FAILED"};
        static const char* const kKind[] = {"car", "track", "base files"};
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        log_line(std::string("headset: send ") + kKind[int(item.kind)] + " " + item.id + " (" + std::to_string(item.files.size()) +
                 " files, " + std::to_string(item.bytes() / 1'000'000) + " MB): " + kSent[int(sent)] + " after " +
                 std::to_string(int(seconds)) + " s");
    }
    const std::optional<Room> after = sent == Sent::Done ? device.room() : std::nullopt;
    std::lock_guard lock(m);
    const auto pop = [&] {
        if (!snap.queue.empty()) snap.queue.erase(snap.queue.begin());
        snap.done = 0, snap.seconds_left = -1;
    };
    switch (sent) {
    case Sent::Done:
        pop(), ++snap.arrived;
        if (next.kind == Kind::BaseFiles) snap.contents.base_files = true;
        else add_sorted(next.kind == Kind::Car ? snap.contents.cars : snap.contents.tracks, next.id);
        std::erase(snap.contents.unfinished, next.kind == Kind::BaseFiles ? std::string(kBaseFolder) : key_of(next.kind, next.id));
        if (after) snap.room = *after;
        if (snap.queue.empty()) snap.arrived = snap.batch = 0;
        break;
    case Sent::Stopped: break;
    case Sent::Gone: break; // (dropped next: CableOut)
    case Sent::NoApp:
        pop(), --snap.batch;
        snap.failure = Failure::NoApp, snap.failed = next.id;
        if (snap.queue.empty()) snap.arrived = snap.batch = 0;
        break;
    case Sent::NoRoom:
        snap.failure = Failure::NoRoom, snap.failed = next.id, snap.short_by = item.bytes() + kLeaveFree - std::min(item.bytes() + kLeaveFree, room->free);
        snap.queue.clear(), snap.arrived = snap.batch = 0, snap.done = 0;
        break;
    case Sent::Failed: snap.failure = Failure::Failed, snap.failed = next.id; break;
    }
    tally(), changed();
}

bool HeadsetLink::State::count_one(Device& device) {
    std::string key, library;
    {
        std::lock_guard lock(m);
        key = uncounted(), library = snap.contents.library;
    }
    if (key.empty()) return false;
    const std::uint64_t n = folder_bytes(device, library + "/" + key);
    if (!device.connected()) return true; // (dropped next)
    std::lock_guard lock(m);
    snap.sizes[key] = n;
    snap.counting = !uncounted().empty();
    changed();
    return true;
}

void HeadsetLink::State::run() {
    std::unique_ptr<Device> device;
    while (true) {
        count_library();
        {
            std::lock_guard lock(m);
            if (stop) break;
        }
        if (!device) {
            std::string name;
            Plug plug = finder->look(name);
            if (plug == Plug::Connected && !(device = finder->open())) plug = Plug::Unreachable;
            {
                std::lock_guard lock(m);
                if (snap.plug != plug || snap.name != name) {
                    static const char* const kPlug[] = {"none", "file access off", "unreachable", "connected"};
                    log_line(std::string("headset: ") + kPlug[int(plug)] + (name.empty() ? "" : " (" + name + ")"));
                    snap.plug = plug, snap.name = name, snap.read = false, changed();
                }
            }
            if (device) read_all(*device);
            if (device && !device->connected()) drop(device); // (it went again at once)
            if (!device && !sleep(kLookEvery)) break;
            continue;
        }
        if (!device->connected()) {
            drop(device);
            continue;
        }
        std::optional<Queued> next;
        {
            std::lock_guard lock(m);
            if (!snap.queue.empty() && queue_goes()) next = snap.queue.front();
        }
        if (next) {
            send_next(*device, *next);
            continue;
        }
        if (count_one(*device)) continue;
        if (!sleep(kLookEvery)) break;
        std::string name;
        if (finder->look(name) != Plug::Connected) {
            drop(device);
            continue;
        }
        bool app = true;
        {
            std::lock_guard lock(m);
            app = snap.contents.app;
        }
        if (!app) read_all(*device); // (open-ac opened on the headset meanwhile: its folder there now)
    }
}

HeadsetLink::HeadsetLink(std::unique_ptr<Finder> finder) : s_(std::make_unique<State>()) {
    s_->finder = std::move(finder);
    s_->thread = std::thread([s = s_.get()] { s->run(); });
}

HeadsetLink::~HeadsetLink() {
    {
        std::lock_guard lock(s_->m);
        s_->stop = true;
    }
    s_->wake.notify_all();
    s_->thread.join();
}

void HeadsetLink::set_library(std::vector<PcItem> items, std::string game) {
    {
        std::lock_guard lock(s_->m);
        s_->folders.clear();
        for (PcItem& i : items) s_->folders[key_of(i.kind, i.id)] = std::move(i.folder);
        s_->game = std::move(game), s_->to_count = true;
        s_->nudged = true;
    }
    s_->wake.notify_all();
}

void HeadsetLink::send(Kind kind, const std::string& item) {
    const std::string id = kind == Kind::BaseFiles ? std::string(kBaseFolder) : item;
    {
        std::lock_guard lock(s_->m);
        Snapshot& s = s_->snap;
        const std::string key = key_of(kind, id);
        if (kind == Kind::BaseFiles ? s_->game.empty() : !s_->folders.count(key)) return;
        for (const Queued& q : s.queue)
            if (q.kind == kind && q.id == id) return;
        if (s.queue.empty()) {
            s.arrived = s.batch = 0;
            if (s.failure == Failure::NoRoom || s.failure == Failure::NoApp) s.failure = Failure::None;
        }
        const auto size = s.sizes.find(key);
        const Queued q{kind, id, size == s.sizes.end() ? 0 : size->second};
        // The base files before anything not going yet.
        const bool going = !s.queue.empty() && s.plug == Plug::Connected && s_->queue_goes();
        s.queue.insert(kind == Kind::BaseFiles ? s.queue.begin() + (going ? 1 : 0) : s.queue.end(), q);
        ++s.batch, s_->nudged = true;
        s_->tally(), s_->changed();
    }
    s_->wake.notify_all();
}

void HeadsetLink::unqueue(Kind kind, const std::string& id) {
    std::lock_guard lock(s_->m);
    Snapshot& s = s_->snap;
    for (size_t i = 0; i < s.queue.size(); ++i) {
        if (s.queue[i].kind != kind || (kind != Kind::BaseFiles && s.queue[i].id != id)) continue; // (one base files)
        if (i == 0 && s.plug == Plug::Connected && s_->queue_goes()) return; // (going)
        if (i == 0) s.done = 0, s.seconds_left = -1;
        s.queue.erase(s.queue.begin() + long(i)), --s.batch;
        if (s.queue.empty()) s.arrived = s.batch = 0;
        s_->tally(), s_->changed();
        return;
    }
}

void HeadsetLink::try_again() {
    {
        std::lock_guard lock(s_->m);
        if (s_->snap.failure != Failure::CableOut) s_->snap.failure = Failure::None, s_->changed();
        s_->nudged = true;
    }
    s_->wake.notify_all();
}

Snapshot HeadsetLink::snapshot() const {
    std::lock_guard lock(s_->m);
    return s_->snap;
}

unsigned HeadsetLink::changes() const { return s_->changes.load(std::memory_order_relaxed); }

} // namespace openac::transfer
