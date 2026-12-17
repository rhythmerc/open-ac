// The launcher's part of open-ac's update (docs/UPDATES.md "In the launcher"): an item in the header while there is
// something to do (an update offered, downloading, ready, or just in), the Update sheet with the version, its size and
// what is new, whose foot changes with each state, and on the headset Settings' About (the version, the last look, Check
// now) and Updates (‹ Releases ›, Previews, Off). The updater is the app's (update::Updater): this shows it and asks.

#include "openac/ui/launcher_state.h"

#include <cstdio>

namespace openac::ui {

namespace {

// "84 MB", "1.2 GB".
std::string bytes_shown(u64 n) {
    char b[32];
    if (n >= (u64(1) << 30)) std::snprintf(b, sizeof b, "%.1f GB", double(n) / double(u64(1) << 30));
    else std::snprintf(b, sizeof b, "%.0f MB", std::max(1.0, double(n) / double(1 << 20)));
    return b;
}

// "31 of 84 MB".
std::string part_shown(u64 done, u64 total) {
    if (total >= (u64(1) << 30)) {
        char b[48];
        std::snprintf(b, sizeof b, "%.1f of %.1f GB", double(done) / double(u64(1) << 30), double(total) / double(u64(1) << 30));
        return b;
    }
    return std::to_string(done >> 20) + " of " + bytes_shown(total);
}

const char* const kChannels[] = {"releases", "previews", "off"};
const char* channel_label(const std::string& c) { return c == "previews" ? "Previews" : c == "off" ? "Off" : "Releases"; }

} // namespace

bool LauncherView::State::bind_update(Rml::DataModelConstructor& c) {
    bool ok = true;
    for (const auto& [name, to] : {std::pair{"up_item", &up_item}, std::pair{"up_item_label", &up_item_label}, std::pair{"up_share", &up_share},
                                   std::pair{"up_version", &up_version}, std::pair{"up_have", &up_have}, std::pair{"up_size", &up_size},
                                   std::pair{"up_foot", &up_foot}, std::pair{"up_line", &up_line}, std::pair{"up_line_icon", &up_line_icon},
                                   std::pair{"up_line_tone", &up_line_tone}, std::pair{"up_first", &up_first}, std::pair{"up_first_do", &up_first_do},
                                   std::pair{"up_second", &up_second}, std::pair{"up_second_do", &up_second_do}, std::pair{"up_progress", &up_progress},
                                   std::pair{"up_about", &up_about}, std::pair{"up_about_icon", &up_about_icon}, std::pair{"up_about_tone", &up_about_tone},
                                   std::pair{"up_look", &up_look}, std::pair{"up_channel", &up_channel}, std::pair{"up_channel_label", &up_channel_label},
                                   std::pair{"ol_line_tone", &ol_line_tone}})
        ok &= c.Bind(name, to);
    for (const auto& [name, to] : {std::pair{"up_open", &up_open}, std::pair{"up_first_on", &up_first_on}, std::pair{"up_on", &up_on}})
        ok &= c.Bind(name, to);
    ok &= c.Bind("up_notes", &up_notes);
    ok &= c.BindEventCallback("update", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
        if (!dragging) event("update", args);
    });
    return ok;
}

bool LauncherView::State::update_event(const std::string& name, const std::string& arg) {
    if (name != "update") return false;
    using S = LauncherView::Update::State;
    if (arg == "open") {
        up_open = true, jobs_open = confirm_open = false;
    } else if (arg == "close" || arg == "later") {
        up_open = false;
        if (update.state == S::New && actions.update_seen) actions.update_seen();
    } else if (arg == "get") {
        if (actions.update_download) actions.update_download();
    } else if (arg == "cancel") {
        if (actions.update_cancel) actions.update_cancel();
    } else if (arg == "install") {
        if (actions.update_install) actions.update_install();
    } else if (arg == "check") {
        if (update.look != LauncherView::Update::Look::Looking && actions.update_look) actions.update_look();
    } else if (arg == "storage") {
        up_open = false;
        set_screen(Screen::Settings);
    } else if (arg == "channel-" || arg == "channel+") {
        int at = 0;
        for (int i = 0; i < 3; ++i)
            if (update.channel == kChannels[i]) at = i;
        at = (at + (arg == "channel+" ? 1 : 2)) % 3;
        update.channel = kChannels[at];
        if (actions.update_channel) actions.update_channel(update.channel);
    } else {
        return true;
    }
    describe();
    return true;
}

void LauncherView::State::describe_update() {
    using S = LauncherView::Update::State;
    using L = LauncherView::Update::Look;
    const LauncherView::Update& u = update;
    up_on = u.on;
    up_have = u.have, up_version = u.version, up_size = u.size ? bytes_shown(u.size) : "";
    up_notes.assign(u.notes.begin(), u.notes.end());

    // The header's item: only while there is something to do.
    up_item.clear(), up_item_label.clear(), up_share = "0%";
    switch (u.state) {
    case S::Offered:
    case S::NoRoom:
    case S::Failed: up_item = "offer", up_item_label = "Update " + u.version; break;
    case S::Going:
        up_item = "going", up_item_label = "Updating";
        up_share = std::to_string(u.size ? int(100 * double(u.done) / double(u.size)) : 0) + "%";
        break;
    case S::Ready:
    case S::Allow: up_item = "ready", up_item_label = u.restart ? "Restart to update" : "Install " + u.version; break;
    case S::New: up_item = "new", up_item_label = "New in " + u.version; break;
    case S::None: break;
    }
    if (up_want_open && !up_item.empty()) up_open = true, up_want_open = false;
    if (up_item.empty()) up_open = false;

    // The sheet's foot: what to do now, and beside it how it stands.
    up_foot.clear(), up_line.clear(), up_line_icon.clear(), up_line_tone.clear(), up_progress.clear();
    up_first.clear(), up_first_do.clear(), up_second.clear(), up_second_do.clear(), up_first_on = true;
    switch (u.state) {
    case S::Offered: up_foot = "offer", up_second = "Later", up_second_do = "later", up_first = "Update", up_first_do = "get"; break;
    case S::Going:
        up_foot = "going", up_progress = part_shown(u.done, u.size), up_second = "Cancel", up_second_do = "cancel";
        break;
    case S::Ready:
        up_foot = "ready", up_line = "Downloaded", up_line_icon = "check", up_line_tone = "accent";
        up_second = "Later", up_second_do = "later", up_first = u.restart ? "Restart to update" : "Install", up_first_do = "install";
        break;
    case S::Allow: up_foot = "allow", up_second = "Later", up_second_do = "later", up_first = "Allow installs", up_first_do = "install"; break;
    case S::NoRoom:
        up_foot = "room", up_line = bytes_shown(u.needed) + " needed \xC2\xB7 " + bytes_shown(u.free) + " free", up_line_icon = "no", up_line_tone = "danger";
        if (v_headset) up_second = "Storage", up_second_do = "storage";
        up_first = "Update", up_first_do = "get", up_first_on = false;
        break;
    case S::Failed:
        up_foot = "failed", up_line = "Failed: " + u.why, up_line_tone = "caution";
        up_second = "Later", up_second_do = "later", up_first = "Retry", up_first_do = "get";
        break;
    case S::New: up_foot = "new", up_line = "Updated", up_line_icon = "check", up_line_tone = "accent", up_second = "Close", up_second_do = "close"; break;
    case S::None: break;
    }

    // Settings: the last look at the releases, and the releases looked for.
    up_look = u.look == L::Looking ? "looking" : u.look == L::Current ? "current" : u.look == L::Offline ? "offline" : u.look == L::Found ? "found" : "";
    up_about.clear(), up_about_icon.clear(), up_about_tone.clear();
    if (u.channel == "off") up_look = "";
    else if (u.look == L::Looking) up_about = "Checking\xE2\x80\xA6";
    else if (u.look == L::Current) up_about = "Up to date", up_about_icon = "check", up_about_tone = "accent";
    else if (u.look == L::Offline) up_about = "Couldn\xE2\x80\x99t check: offline", up_about_tone = "caution";
    else if (u.look == L::Found) up_about = u.version + " is out", up_about_icon = "up", up_about_tone = "accent";
    up_channel = u.channel, up_channel_label = channel_label(u.channel);
}

void LauncherView::set_update(const Update& update) {
    s_->update = update;
    s_->describe();
}

void LauncherView::show_update(bool open) {
    s_->up_open = open, s_->jobs_open = s_->confirm_open = false;
    s_->describe();
}

} // namespace openac::ui
