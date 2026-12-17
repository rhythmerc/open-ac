#pragma once
// open-ac kept up to date (docs/UPDATES.md), on a thread of its own: GitHub's releases looked at when it starts and
// every few hours, the newest one newer than this build that has a file for it offered, its file downloaded on the
// player's word (picked up where it stopped, its size and SHA-256 checked) into a folder of the updater's. Installing
// that file is the app's (src/app/launcher_update.h): it differs on each system.

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "openac/steam/net.h"
#include "openac/update/release.h"

namespace openac::update {

class Updater {
public:
    // Releases (those marked pre-release too: Previews) looked for, or none.
    enum class Channel { Releases, Previews, Off };

    struct Options {
        std::string releases = "https://api.github.com/repos/rhythmerc/open-ac/releases?per_page=30"; // OPENAC_UPDATE_URL
        Version have;          // this build's
        Build build = Build::None;
        std::string folder;    // its own: update.json (the channel and what was downloaded), the files downloaded
        // A GET of a whole URL (the list), and a streamed one (a file): steam::http_get and http_get_streamed when not
        // given.
        std::function<steam::HttpResponse(const std::string& url)> get;
        std::function<steam::HttpResponse(const std::string& url, const std::vector<std::string>& headers,
                                          const steam::StreamHead&, const steam::StreamBody&)> get_streamed;
        std::function<u64(const std::string& folder)> free; // bytes free there; std::filesystem::space when not given
        double every_hours = 6;                             // between checks while it runs
        bool check_at_start = true;
    };

    // The last look at the releases. Unknown before one.
    enum class Look { Unknown, Looking, Current, Offline, Found };
    // The offered release's file: None (not asked for), Going, Done (Snapshot::file is it), Failed (why), NoRoom (the
    // room it needs, Snapshot::needed, is not there).
    enum class Get { None, Going, Done, Failed, NoRoom };

    struct Snapshot {
        Channel channel = Channel::Previews; // (previews too, until the player says otherwise)
        Look look = Look::Unknown;
        std::string problem;            // Offline's
        std::optional<Release> release; // Found's
        Asset asset;                    // its file for this build
        Get get = Get::None;
        u64 done = 0, total = 0;        // the file's bytes so far, of all
        std::string why;                // Failed's
        u64 needed = 0, free = 0;       // NoRoom's
        std::string file;               // Done's
        // The first start on a version this updater downloaded: that release (its notes), until seen_new().
        std::optional<Release> updated;
        unsigned changes = 0;           // counts every change
    };

    explicit Updater(Options options);
    ~Updater();
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    void look();     // the releases looked at now (nothing when Off, or while a download goes)
    void download(); // the offered release's file (a failed or short one tried again)
    void cancel();   // the download stopped; what came is kept, to go on from
    void set_channel(Channel c); // kept in update.json; looked again when it widens
    void seen_new(); // Snapshot::updated shown: not again
    Snapshot snapshot() const;

    // The room a file of `size` bytes needs: on the Quest twice that (the installer copies it), else the file and a
    // little more.
    static u64 room_for(u64 size, Build build);

private:
    void run();
    void do_look();
    void do_download();
    void save_locked();
    void changed_locked() { ++s_.changes; }

    Options o_;
    mutable std::mutex m_;
    std::condition_variable wake_;
    Snapshot s_;
    bool quit_ = false, want_look_ = false, want_download_ = false;
    std::atomic<bool> stop_{false};
    // update.json: the release whose file was downloaded (its tag, notes), so the next start can say what is new.
    std::optional<Release> downloaded_;
    std::thread thread_;
};

const char* name_of(Updater::Channel c); // "releases", "previews", "off"
bool from_name(const std::string& name, Updater::Channel& to);

// A file's SHA-256 in lower-case hex; "" when it cannot be read.
std::string file_sha256(const std::string& path);

// The updater's folder: <user_data_folder>/update.
std::string default_folder();

} // namespace openac::update
