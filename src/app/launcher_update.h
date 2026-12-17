#pragma once
// The launcher's updater (docs/UPDATES.md): update::Updater for this build (the Quest's app, open-ac Manager on Linux
// and Windows; none for the game on a PC, which is not released), what the view is shown of it, and installing what it
// downloaded, as each system does it.

#include "openac/ui/launcher_view.h"
#include "openac/update/updater.h"

#include <memory>
#include <string>

namespace openac::app {

class LauncherUpdate {
public:
    explicit LauncherUpdate(bool manager);
    // Made up for a picture (LauncherOptions::update_state): "offered", "going", "ready", "allow", "room", "failed",
    // "new", "current", "checking", "offline".
    static ui::LauncherView::Update made_up(const std::string& state, bool manager);

    bool on() const { return updater_ != nullptr; }
    // Once a frame: true when there is news for the view (view() says it).
    bool poll();
    ui::LauncherView::Update view() const;

    void look();
    void download();
    void cancel();
    void seen();
    void set_channel(const std::string& channel);
    // What was downloaded installed: the Quest's installer asked (the first time, the player allows installs from
    // open-ac first: the state is then Allow), or on a PC the new program put in this one's place and started (this
    // one then ends: true from `restart`).
    void install(bool& restart);

private:
    std::unique_ptr<update::Updater> updater_;
    update::Updater::Snapshot s_;
    unsigned seen_ = ~0u;
    bool allow_ = false, seen_new_ = false;
};

// open-ac --update-check [quest | manager-linux | manager-windows] [--have <version>] [--channel releases | previews]
//                        [--download]
// The releases looked at as the launcher looks (OPENAC_UPDATE_URL another list) for that build (this one's when none,
// as version --have, else this one's), what is offered printed; with --download its file downloaded (and checked)
// into a folder of its own, <user data>/update-check.
int update_check_cli(int argc, char** argv);

} // namespace openac::app
