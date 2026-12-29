#pragma once
// The launcher's screens (assets/launcher/launcher.rml): the car, the track and the mode of the next session, the
// folder the game is in, the drive starting, and on a PC the headset on its cable (docs/HEADSET_TRANSFER.md). It shows and changes a launcher::Session; what starts the drive, the
// window and the folder dialog are the app's (src/app/launcher.h). docs/LAUNCHER.md.

#include "openac/configs/service.h"
#include "openac/launcher/grid.h"
#include "openac/launcher/job_queue.h"
#include "openac/launcher/library.h"
#include "openac/launcher/session.h"
#include "openac/launcher/settings.h"
#include "openac/net/lobby.h"
#include "openac/steam/service.h"
#include "openac/stream/pack_jobs.h"
#include "openac/transfer/headset_link.h"
#include "openac/ui/surface.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

union SDL_Event;

namespace openac::ui {

// The layouts (by id) of the track in `folder` with no place to start at in any of their models: no pit box, grid spot
// nor hot lap start (a drive there starts at the track's origin). Each model read once, its places alone; a pack's
// places for a track sent with its pack.
std::set<std::string> layouts_without_starts(const std::string& folder, const std::vector<std::string>& layouts);

class LauncherView {
public:
    struct Actions {
        std::function<void()> drive;         // Drive pressed
        std::function<void()> cancel;        // the drive that is starting given up
        std::function<void()> choose_folder; // the system's folder dialog wanted
        std::function<void(const std::string& content)> use_folder;
        std::function<void()> look_again; // the headset's folder read again (cars and tracks added to it since)
        // The Headset screen: an item queued to send, taken off the queue, the queue on again after a failure.
        std::function<void(transfer::Kind, const std::string& id)> send;
        std::function<void(transfer::Kind, const std::string& id)> unqueue;
        std::function<void()> try_again;
        // Steam (the headset's, set_steam): the sign-in asked for or given up, the account forgotten; a car or a track
        // of the catalog downloaded into the library, taken off the queue, or queued again after it failed.
        std::function<void()> sign_in, stop_signing_in, sign_out, check_again;
        std::function<void(steam::Service::Kind, const std::string& id)> download, cancel_download, try_download_again;
        // CSP's configs (set_configs): a check, the update, every track's extras; a job given up or tried again (by its
        // key, configs::Service::Job); a track chosen, whose extras its config may name.
        std::function<void()> configs_check, configs_update, configs_all_extras;
        std::function<void(const std::string& key)> configs_cancel, configs_try_again;
        std::function<void(const std::string& track)> configs_track;
        // A mod's archive wanted: the system's file dialog (docs/MODS.md).
        std::function<void()> add_mod;
        // Jobs (set_jobs, by launcher::Job::key): a track packed (by its id); one given up, tried again, or dismissed
        // once it ended; the finished ones dismissed.
        std::function<void(const std::string& track)> pack;
        std::function<void(const std::string& key)> cancel_job, retry_job, dismiss_job;
        std::function<void()> clear_jobs;
        // Settings' View, Picture and Wheel tabs: a setting changed, all of them (set_player_settings).
        std::function<launcher::PlayerSettings(const std::string&, const launcher::PlayerSettings&)> reset_settings;
        std::function<void(const launcher::PlayerSettings&)> settings;
        std::function<launcher::CarAssists(const std::string&)> load_car_assists;
        std::function<void(const std::string&, const launcher::CarAssists&)> save_car_assists;
        std::function<void(bool)> downloaded_filter;
        // Online (docs/LAUNCHER.md "Online"; set_lobby): the host's lobby opened with these settings, or its settings
        // changed; a lobby joined by its code (six characters); ours closed or left; the host's started.
        std::function<void(const net::LobbySettings&)> open_lobby, lobby_settings;
        std::function<void(const std::string& code)> join_lobby;
        std::function<void()> end_lobby, start_lobby;
        // open-ac's update (set_update; docs/UPDATES.md): the releases looked at now; the offered one's file downloaded,
        // or its download stopped; it installed (the system's installer, or on a PC open-ac started again); its notes
        // seen after it went in; the releases looked for ("releases", "previews" or "off").
        std::function<void()> update_look, update_download, update_cancel, update_install, update_seen;
        std::function<void(const std::string& channel)> update_channel;
        // Ours as the lobby's players see it (where, ready, our car, whether we have the track): again as it changes.
        std::function<void(const net::PlayerStatus&)> lobby_status;
        std::function<void()> join_drive; // a guest's: into the drive the others are on (free roam), the lobby handed to it
    };
    // A lobby as the app's net::LobbyStage has it (set_lobby).
    struct Lobby {
        // Opening (the host's) or Joining: the calls going; Open (the host's) or Joined; Playing (a guest's): the others
        // driving without us (back from the drive, or joined while they drive); Starting: started, the drive coming;
        // Failed: not opened or joined, or gone (`error` says why).
        enum class State { None, Opening, Open, Joining, Joined, Playing, Starting, Failed };
        State state = State::None;
        bool host = false;
        std::string code;            // six characters ("K7M2QD"), shown "K7M-Q2D"
        std::string error;           // Failed's line
        net::LobbySettings settings; // the lobby's (a guest's: the host's)
        struct Player {
            std::string name, tag;
            bool host = false, you = false;
            net::PlayerStatus status; // what it says of itself (ours: the view's own)
        };
        std::vector<Player> players; // the host first, we among them
        // Failed for the host's open-ac being another version than ours (docs/UPDATES.md "Lobbies"): the host's ("" for
        // a host that does not say: older than any that does).
        bool other_version = false;
        std::string host_version;
    };
    // open-ac's update (docs/UPDATES.md "In the launcher"), as the app's update::Updater has it: the header's item, the
    // Update sheet, and on the headset Settings' About and Updates.
    struct Update {
        // Offered: a newer release, nothing downloaded; Going: its file downloading; Ready: downloaded, to install;
        // Allow: the headset's installs from open-ac not allowed (the installer was asked); NoRoom: not enough room for
        // it; Failed: its download stopped (why); New: the first start on it, its notes to show.
        enum class State { None, Offered, Going, Ready, Allow, NoRoom, Failed, New };
        // The last look at the releases (Settings' About).
        enum class Look { Unknown, Looking, Current, Offline, Found };
        State state = State::None;
        Look look = Look::Unknown;
        std::string version, have; // the update's ("0.2.0"; New's: the one we are on now) and ours
        u64 size = 0, done = 0, needed = 0, free = 0;
        std::string why; // Failed's
        std::vector<std::string> notes;
        bool restart = false;             // installing is open-ac started again (a PC's)
        std::string channel = "previews"; // "releases", "previews" or "off"
        bool on = false;                  // this build is updated (Settings has its rows)
    };
    // Packing tracks for the headset (set_packing; docs/STREAMING.md "Packing on the headset").
    struct Packing {
        std::map<std::string, stream::TrackPacking> tracks; // the library's tracks scanned so far, by id
        bool models_go = true;   // a pack takes the place of the track's models (the headset's own folder)
        u64 free = 0;            // the bytes free where packs are built (0: not known)
    };
    // Reading: the library, set_progress's meter. The headset's own: Empty, its folder chosen with no cars or tracks
    // in it; GameFiles, cars and tracks there but not Assetto Corsa's base files (set_base_files). A PC's: Headset, the
    // headset on the cable (set_headset). With Steam (set_steam): SignIn, its code to scan; Settings, the account, the
    // folder and the room on the headset.
    // Online: Lobby, the lobby's code, players and settings (the host's before it is open, too); Join, a lobby's code
    // typed.
    enum class Screen { Car, Track, Mode, Folder, Starting, Reading, Empty, GameFiles, Headset, SignIn, Settings, Lobby, Join };

    // On `width` x `height` pixels with `dp` pixels to the design's one. `headset`: the Quest's panel. `manager`: the
    // PC's headset manager (open-ac-manager), the Headset screen alone and the folder it sends from: no session, no
    // drive. Null (logged) when RmlUi cannot show it.
    static std::unique_ptr<LauncherView> create(SDL_Renderer* renderer, int width, int height, float dp, bool headset, Actions actions,
                                                bool manager = false);
    ~LauncherView();

    // What there is to choose from, and the choice (settled to it). Shows the car's screen; without cars or tracks the
    // folder's, or on the headset, when the session has a folder, Empty; on the headset without the base files,
    // GameFiles.
    void set_library(launcher::Library library, const launcher::Session& session);
    // The library read again (a download arrived): the screen, the choice and the filters kept.
    void refresh_library(launcher::Library library);
    // Whether the drive has Assetto Corsa's base files (openac/base/game_folder.h); true unless told. Without them
    // Drive is "Finish on your PC", which shows GameFiles; their arrival moves GameFiles on to the car's screen.
    void set_base_files(bool there);
    // The headset on a PC's cable, and whether this PC's install has the base files: once given, the header has the
    // headset's item, which opens the Headset screen.
    void set_headset(const transfer::Snapshot& headset, bool base_files_here);
    // Steam's account, catalog and downloads (the headset's launcher; never a PC's): once given, the header has the
    // downloads and Settings, the catalog's cars and tracks are in the lists, not downloaded, and pressing one
    // downloads it. `catalog`: what Steam's catalog folder holds (read_library without models). `free`: the bytes free
    // in the headset's storage (0: not known).
    void set_steam(const steam::Service::Snapshot& steam, const launcher::Library& catalog, u64 free);
    // CSP's configs (docs/CSP_CONFIGS.md): their jobs join the downloads, Settings has their row, and Drive waits for the
    // first set and the chosen track's extras, which the player may go without.
    void set_configs(const configs::Service::Snapshot& configs);
    // The heavy jobs (mods installed, tracks packed: launcher/job_queue.h), in Jobs beside the downloads. While one waits
    // or goes, Drive waits for it.
    void set_jobs(const std::vector<launcher::Job>& jobs);
    // The tracks that want packing and those packed (the headset's launcher; never given: no packing).
    void set_packing(const Packing& packing);
    // Jobs (the downloads and the heavy jobs) shown over the screen, or closed.
    void show_jobs(bool open);
    void show_assists(bool open); // the header's Assists
    void show_traffic_details(); // what traffic on the racing line alone means, over the Mode screen (a picture's)
    // The pack's confirmation for the chosen track, over its screen (a picture's).
    void show_pack_confirm();
    // The sign-in's code as a picture (a file), to show while signing in.
    void set_sign_in_code(const std::string& picture);
    // The player's settings, as the pause screen has them (launcher/settings.h), on Settings' View, Picture and (the
    // headset's) Wheel tabs; Actions::settings when the player changes one.
    void set_player_settings(const launcher::PlayerSettings& settings);
    void set_downloaded_filter(bool only);
    // "view", "picture", "wheel" (the headset's; "wheel-stick": its haptics Stick's) or "general"
    void show_settings_tab(const std::string& tab);

    // The lobby as it is now (Actions' open_lobby, join_lobby, end_lobby, start_lobby). A guest's Track and Mode are the
    // host's (session() too, its car its own), locked; None puts back the session it had before it joined.
    void set_lobby(const Lobby& lobby);
    // open-ac's update as it is now.
    void set_update(const Update& update);
    void show_update(bool open); // the Update sheet over the screen, or closed
    // Online: "solo", "host" or "join" (the header's choice).
    std::string online() const;
    void go_online(const std::string& to); // as the header's Solo, Host or Join pressed
    // As the Lobby screen's controls pressed, for pictures: "ol_wait" (the host's Wait for ready), "ol_go" (its button).
    void press_online(const std::string& name);
    // Whether the library has the session's car and track, so Drive starts it.
    bool can_drive() const;
    const launcher::Session& session() const;
    // The race's grid as the mode's screen lists it, the first place first; empty for a hot lap.
    const std::vector<launcher::GridCar>& grid() const;
    void show(Screen screen);
    void leave_starting(); // to the screen Drive was pressed on
    Screen screen() const;
    // The folder's screen: the path in its field; `shown`, what the headset's screen calls it ("" for the path).
    void set_folder(const std::string& path, const std::string& shown = "");
    // The starting screen's line and how far along it is (0..1); the reading screen's meter.
    void set_progress(const std::string& line, float share);
    // A line over the session's bar (why a drive did not start); "" for none. Gone with the next choice.
    void set_notice(const std::string& text);

    void resize(int width, int height, float dp);
    // An event of the window, its coordinates times `scale` to the view's pixels.
    void event(const SDL_Event& e, float scale);
    // What changed taken in. True when the picture may have changed since the last render.
    bool update();
    void render();
    // Pictures or the track's line still being read.
    bool reading() const;
    // What does not fit on the open screen, a line each, in dp: a choice of words on two lines or past its row, a
    // one-line text past its box, a side's rows past its bottom (the Mode screen's left side: nearer it than `spare`).
    // Each text taken as `wider` times its width: the Quest draws the same text a few percent wider than a PC.
    // (Made for the Mode screen, the others measured as nothing cut off.) The headset's panel is laid out to hold its
    // text kWiderText times wider and kSpare dp to spare under its left side.
    std::vector<std::string> cut_off(float wider = 1, float spare = 0) const;
    static constexpr float kWiderText = 1.08f, kSpare = 16;

private:
    struct State;
    LauncherView();
    std::unique_ptr<State> s_;
};

} // namespace openac::ui
