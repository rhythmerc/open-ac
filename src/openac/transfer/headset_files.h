#pragma once
// open-ac's files on a Quest, as the PC sees them over its cable (docs/HEADSET_TRANSFER.md): cars and tracks in the open-ac
// folder of its shared storage, Assetto Corsa's base files in the app's own folder. What is there, and sending one car,
// track or the base files so that each shows on the headset only once whole.

#include "openac/transfer/device.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace openac::transfer {

// The open-ac folder the headset's launcher makes and offers (android/README.md), and the app's own folder, made by
// Android the first time the app starts.
inline constexpr const char* kLibrary = "/Documents/open-ac";
inline constexpr const char* kAppFiles = "/Android/data/org.openac.app/files";
inline constexpr const char* kBaseFolder = "assettocorsa"; // (in kAppFiles)

// The folder a headset's session (its session.json) reads cars and tracks from, as a path on the storage: its "folder", a
// tree of the shared storage (content://com.android.externalstorage.documents/tree/primary%3ADocuments%2Fopen-ac).
// Empty with none chosen, or one somewhere else (a memory card).
std::string library_in_session(const std::string& session_json);

struct Contents {
    bool app = false;        // the app's folder there: open-ac opened once
    bool base_files = false; // every one of them
    std::string library;     // where its cars and tracks are
    std::vector<std::string> cars, tracks; // their folders' names, by name
    // Sent in part: "cars/<id>", "tracks/<id>", or kBaseFolder.
    std::vector<std::string> unfinished;
};

Contents read_contents(Device& device);

enum class Kind { Car, Track, BaseFiles, Traffic };

struct File {
    std::string from; // on the PC
    std::string path; // in the item's folder
    std::uint64_t size = 0;
};

// A car, a track or the base files, as the files that go.
struct Item {
    Kind kind = Kind::Car;
    std::string id; // the folder's name (kBaseFolder for the base files)
    std::vector<File> files;
    // A track's traffic lanes: the files of the PC's traffic folder for it (`<content>/traffic/<id>`: docs/TRAFFIC.md),
    // sent with it into the headset's.
    std::vector<File> traffic;
    std::uint64_t bytes() const; // (its traffic's too)
};

// What a folder on the headset holds, in bytes, with the folders in it (one listing a folder: slow over MTP).
std::uint64_t folder_bytes(Device& device, const std::string& folder);

// Every file of a car's or a track's folder on the PC (and a track's traffic folder's).
Item folder_item(Kind kind, const std::string& id, const std::string& folder);
// Assetto Corsa's base files (openac/base/game_folder.h) from the install at `game`: no files when it lacks any. Of the
// clouds' folder only its own files go (the drive reads no others).
Item base_files_item(const std::string& game);

enum class Sent {
    Done,
    Stopped, // by `progress`
    Gone,    // the cable out: what arrived stays, for the rest later
    NoApp,   // the base files, with open-ac never opened on the headset
    NoRoom,
    Failed,
};

// Sends an item into `library` (cars and tracks; the base files go to kAppFiles): into a folder named ".<id>.part"
// beside its own, sending only the files not already there whole, then renamed into place, over the one there before.
// A track's traffic goes first, the same way, into the library's traffic/<id>.
// `progress(done, total)` as it goes, in bytes (those there already counted as done); false stops it.
Sent send_item(Device& device, const Item& item, const std::string& library,
               const std::function<bool(std::uint64_t, std::uint64_t)>& progress);

// The room on the headset as the Headset screen shows it: one source, the storage's figures, with what is still to arrive
// taken from its free space.
struct Figures {
    std::uint64_t cars = 0, tracks = 0, other = 0, arriving = 0, free = 0; // (free: after what is arriving)
};
Figures room_figures(const Room& room, std::uint64_t cars, std::uint64_t tracks, std::uint64_t arriving);

// "2s left", "3m left", "1h 5m left" (rounded up).
std::string time_left(double seconds);

} // namespace openac::transfer
