#pragma once
// Assetto Corsa on Steam for the headset's launcher (docs/STEAM.md "In the launcher"), on a thread of its own: the
// sign-in by QR code, the account's catalog (every car and track it owns, their ui files and pictures kept in a folder
// laid out as an install's content folder, which launcher::read_library reads), and the downloads, one at a time, each
// into a folder beside its final one and renamed into place when whole (docs/HEADSET_TRANSFER.md "Arriving whole").
// The queue is kept between runs; a download stopped half way starts again from its first file.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "openac/base/types.h"
#include "openac/steam/fetch.h"

namespace openac::steam {

class Service {
public:
    struct Options {
        std::string folder; // its own: the kept login, the manifests, the catalog, the queue
        u32 app = 244210;
    };
    enum class Account {
        SignedOut,  // no login kept
        SigningIn,  // a code to show (Snapshot::code)
        Connecting, // logging on with the kept login, until Steam says whether the account owns the game
        SignedIn,   // owning it: the catalog read (Snapshot::reading) once, then kept
        NotOwned,   // the account owns none of the game's depots: not tried again by itself (check_again)
        Expired, // Steam refused the kept login: sign in again
        Offline, // Steam did not answer (Snapshot::problem); tried again by itself
    };
    enum class Kind { Car, Track, BaseFiles };
    struct Download {
        Kind kind = Kind::Car;
        std::string id; // the folder's name; "" for the base files
        u64 bytes = 0, done = 0;
        enum class State { Waiting, Going, Failed } state = State::Waiting;
        std::string why; // failed
    };
    struct Snapshot {
        Account account = Account::SignedOut;
        std::string name;    // the account's
        std::string code;    // signing in: the QR code's text
        std::string problem; // Offline, or the last sign-in that failed
        // The catalog, once read: every owned car and track by key ("cars/<id>", "tracks/<id>") with its size.
        // `reading`: how far reading it is, 0 to 1 (the depots' manifests to 0.3, then its files), while Connecting or
        // SignedIn without it.
        // The catalog kept from the last start shows at once (`catalog` true while Connecting); `catalog_read` counts
        // each reading of it that ended, so its folder is read again.
        bool catalog = false;
        double reading = 0;
        unsigned catalog_read = 0;
        std::string catalog_folder; // the folder holding cars/ and tracks/ with their ui files and pictures
        std::map<std::string, u64> owned;
        u64 base_bytes = 0;
        int dlc_owned = 0, dlc_total = 0;
        std::vector<Download> queue; // the one going first
        double bytes_per_second = 0;
        unsigned arrived = 0; // counts the downloads put in place
    };

    explicit Service(Options options);
    ~Service();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    void sign_in();         // a code to scan, renewed until the phone approves it or stop_signing_in
    void stop_signing_in();
    void sign_out();        // the login forgotten and the queue emptied; what was downloaded stays
    void check_again();     // NotOwned: Steam asked again (a game bought since)
    // Into `folder`: a library's content folder for a car or a track (<folder>/cars/<id>), the game's folder for the
    // base files (<folder>/system/..., <folder>/content/...). Nothing when it is queued already.
    void download(Kind kind, const std::string& id, const std::string& folder);
    void cancel(Kind kind, const std::string& id);
    void try_again(Kind kind, const std::string& id); // a failed one queued again

    unsigned changes() const { return changes_; } // moves on with each change but the progress of the one going
    Snapshot snapshot() const;

private:
    struct Queued {
        Kind kind;
        std::string id, folder;
    };
    enum class Ask { None, SignIn, StopSigningIn, SignOut, CheckAgain };
    void run();
    bool connect_and_read(const std::string& token);
    void signing_in();
    void download_next();
    void keep_catalog(); // (locked) what the catalog's folder needs beside it, for the next start
    void keep_queue(); // (m_ held)
    void changed() { ++changes_; }

    struct Steam;
    Options o_;
    std::unique_ptr<Steam> steam_; // the service's thread's alone
    mutable std::mutex m_;
    std::condition_variable wake_;
    std::deque<Ask> asks_;
    bool quit_ = false;
    Snapshot s_;
    std::vector<Queued> queue_; // as s_.queue
    std::atomic<unsigned> changes_{0};
    std::atomic<bool> stop_fetch_{false};
    struct Progress;
    std::shared_ptr<Progress> progress_;
    std::shared_ptr<FetchProgress> catalog_fetch_; // the catalog's files coming, and their bytes
    u64 catalog_bytes_ = 0;
    std::thread thread_;
};

} // namespace openac::steam
