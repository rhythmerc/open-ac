#pragma once
// A headset on this PC's cable, and what goes to it (docs/HEADSET_TRANSFER.md): looked for, read and sent to on a thread
// of its own, which the launcher reads a snapshot of each frame. One headset at a time. What is queued goes on while
// the player drives, and waits for the cable when it comes out.

#include "openac/transfer/headset_files.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace openac::transfer {

enum class Plug {
    None,        // no headset on the cable
    AccessOff,   // a Quest on the cable without file access ("USB Detected" not clicked in it)
    Unreachable, // a Quest with file access that no route here can open: another program holds it
    Connected,
};

// Where a headset is found: a route (KDE's MTP service; a headset kept in memory).
class Finder {
public:
    virtual ~Finder() = default;
    // What is on the cable now, and the headset's name ("Quest 3") when one is.
    virtual Plug look(std::string& name) = 0;
    // The headset look() found Connected; null when it cannot be opened.
    virtual std::unique_ptr<Device> open() = 0;
};

// This desktop's route: null when none is built in (then the launcher has no Headset screen).
std::unique_ptr<Finder> desktop_finder();

// What stopped the queue.
enum class Failure {
    None,
    NoRoom,   // the next item would leave less than kLeaveFree on the headset: the queue is dropped
    CableOut, // it goes on when the headset is back
    NoApp,    // the base files, with open-ac never opened on the headset: they are dropped from the queue
    Failed,   // the headset refused a file or a folder: try_again() sends the item again
};

// Room a send leaves on the headset at least.
inline constexpr std::uint64_t kLeaveFree = 500'000'000;

struct Queued {
    Kind kind = Kind::Car;
    std::string id;
    std::uint64_t bytes = 0; // (0 until its folder is counted)
};

// "cars/<id>", "tracks/<id>", or kBaseFolder: an item's key in Snapshot::sizes.
std::string key_of(Kind kind, const std::string& id);

struct Snapshot {
    Plug plug = Plug::None;
    std::string name;   // the headset's
    bool read = false;  // what is on it read since it connected
    Contents contents;  // (once read)
    Room room;          // (once read; again after each item)
    // Bytes by key: this PC's cars and tracks, counted from their folders, and the base files; the headset's own for
    // the items only on it, counted one at a time while nothing is sent.
    std::map<std::string, std::uint64_t> sizes;
    bool counting = false;      // the headset's own still being counted
    std::vector<Queued> queue;  // the first one going, unless the queue is stopped by a failure
    std::uint64_t done = 0;     // bytes of the first there
    double seconds_left = -1;   // of the first; below 0 until known
    std::uint64_t arriving = 0; // bytes still to arrive, of the whole queue
    int arrived = 0, batch = 0; // items arrived of those queued since the queue was last empty
    Failure failure = Failure::None;
    std::string failed; // the item's id
    std::uint64_t short_by = 0; // NoRoom: what the items dropped lacked
};

struct PcItem {
    Kind kind = Kind::Car;
    std::string id, folder;
};

class HeadsetLink {
public:
    explicit HeadsetLink(std::unique_ptr<Finder> finder);
    ~HeadsetLink(); // after the file going, when its route cannot stop one partway
    HeadsetLink(const HeadsetLink&) = delete;
    HeadsetLink& operator=(const HeadsetLink&) = delete;

    // The cars and tracks this PC has (their folders counted on the link's thread), and the install the base files come
    // from ("" with none).
    void set_library(std::vector<PcItem> items, std::string game);
    // Queued after what is queued; the base files go before anything not yet going. Nothing for an item queued
    // already, or not on this PC.
    void send(Kind kind, const std::string& id);
    // Taken off the queue when it is not going yet.
    void unqueue(Kind kind, const std::string& id);
    // After a failure: the queue goes on (Failed: the item again), and the headset is looked for at once.
    void try_again();

    Snapshot snapshot() const;
    // Counts the snapshot's changes: a new snapshot is worth taking when it moved.
    unsigned changes() const;

private:
    struct State;
    std::unique_ptr<State> s_;
};

} // namespace openac::transfer
