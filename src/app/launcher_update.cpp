#include "launcher_update.h"

#include "openac_version.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>

#if defined(SDL_PLATFORM_ANDROID)
#include "platform/android_activity.h"
#include <jni.h>
#elif defined(_WIN32)
#include "openac/mods/mod_archive.h"
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace openac::app {

namespace fs = std::filesystem;
using View = ui::LauncherView::Update;

namespace {

#if defined(_WIN32)
// This program's own path.
std::wstring own_path() {
    std::wstring p(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, p.data(), DWORD(p.size()));
        if (n < p.size()) return p.substr(0, n);
        p.resize(p.size() * 2);
    }
}
#endif

// A PC's: the downloaded program in this one's place, then started. False (`why` said) when it could not be.
bool replace_and_start(const std::string& file, std::string& why) {
#if defined(_WIN32)
    // The zip's open-ac-manager.exe beside this one, this one moved aside (a running program can be renamed, not
    // written over) and the new one put in its place; the old one is removed at the next start.
    const fs::path self(own_path()), fresh = fs::path(self).concat(L".new"), old = fs::path(self).concat(L".old");
    std::string error;
    const bool took = mods::extract_archive(file, [&](const std::string& path) {
        return fs::path(path).filename() == self.filename() ? fresh.string() : std::string();
    }, error);
    std::error_code ec;
    if (!took || !fs::exists(fresh, ec)) {
        why = error.empty() ? "no " + self.filename().string() + " in the download" : error;
        return false;
    }
    fs::remove(old, ec);
    fs::rename(self, old, ec);
    if (ec) return why = "could not move " + self.string() + ": " + ec.message(), false;
    fs::rename(fresh, self, ec);
    if (ec) {
        fs::rename(old, self, ec);
        return why = "could not put the new program in place", false;
    }
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::wstring line = L"\"" + self.wstring() + L"\"";
    if (!CreateProcessW(self.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return why = "could not start the new program", false;
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return true;
#elif !defined(SDL_PLATFORM_ANDROID)
    // An AppImage: the new one written over the running one ($APPIMAGE: its file), then started in this one's place.
    const char* image = std::getenv("APPIMAGE");
    if (!image || !*image) return why = "not running as an AppImage", false;
    std::error_code ec;
    const fs::path to(image), fresh = fs::path(image).concat(".new");
    fs::copy_file(file, fresh, fs::copy_options::overwrite_existing, ec);
    if (ec) return why = "could not write beside " + to.string() + ": " + ec.message(), false;
    ::chmod(fresh.c_str(), 0755);
    fs::rename(fresh, to, ec);
    if (ec) return why = "could not put the new AppImage in place: " + ec.message(), false;
    std::fflush(nullptr);
    ::execl(image, image, static_cast<char*>(nullptr));
    return why = "could not start the new AppImage", false;
#else
    (void)file;
    why = "not a PC";
    return false;
#endif
}

} // namespace

LauncherUpdate::LauncherUpdate(bool manager) {
#if defined(_WIN32)
    { // (the program the last update moved aside)
        std::error_code ec;
        fs::remove(fs::path(own_path()).concat(L".old"), ec);
    }
#endif
    update::Updater::Options o;
    o.build = update::this_build(manager);
    o.have = update::Version::parse(OPENAC_VERSION);
    o.folder = update::default_folder();
    // (a release's alone, or any build pointed at releases of its own: OPENAC_UPDATE_URL)
    const char* url = std::getenv("OPENAC_UPDATE_URL");
    if (url && *url) o.releases = url;
    else if (!OPENAC_UPDATES) return;
    if (o.build == update::Build::None || o.folder.empty() || !o.have.valid) return;
    updater_ = std::make_unique<update::Updater>(std::move(o));
}

bool LauncherUpdate::poll() {
    if (!updater_) return false;
    update::Updater::Snapshot now = updater_->snapshot();
    if (now.changes == seen_) return false;
    seen_ = now.changes;
    if (now.get != update::Updater::Get::Done) allow_ = false;
    s_ = std::move(now);
    return true;
}

View LauncherUpdate::view() const {
    View v;
    v.on = updater_ != nullptr;
    v.have = OPENAC_VERSION;
    v.restart = update::this_build(true) != update::Build::Quest;
    if (!updater_) return v;
    using G = update::Updater::Get;
    using L = update::Updater::Look;
    v.channel = update::name_of(s_.channel);
    v.look = s_.look == L::Looking ? View::Look::Looking : s_.look == L::Current ? View::Look::Current
             : s_.look == L::Offline ? View::Look::Offline : s_.look == L::Found ? View::Look::Found : View::Look::Unknown;
    if (s_.release) {
        v.version = s_.release->version.text();
        v.notes = update::note_lines(s_.release->notes);
        v.size = s_.asset.size, v.done = s_.done, v.needed = s_.needed, v.free = s_.free, v.why = s_.why;
        v.state = s_.get == G::Going ? View::State::Going : s_.get == G::Done ? (allow_ ? View::State::Allow : View::State::Ready)
                  : s_.get == G::Failed ? View::State::Failed : s_.get == G::NoRoom ? View::State::NoRoom : View::State::Offered;
    } else if (s_.updated && !seen_new_) {
        v.state = View::State::New;
        v.version = s_.updated->version.text();
        v.notes = update::note_lines(s_.updated->notes);
    }
    return v;
}

View LauncherUpdate::made_up(const std::string& state, bool manager) {
    View v;
    v.on = true, v.have = OPENAC_VERSION, v.version = "0.2.0", v.size = 84u << 20;
    v.restart = manager;
    v.notes = update::note_lines("- Lobbies: host one from the launcher, or join with its code\n- Sharper picture in the headset with TAA\n"
                                 "- open-ac Manager: send cars and tracks from a PC\n- Wet roads hold less grip\n"
                                 "- Fixes for the pit box start at Magione");
    v.look = View::Look::Found;
    if (state == "offered") v.state = View::State::Offered;
    else if (state == "going") v.state = View::State::Going, v.done = 31u << 20;
    else if (state == "ready") v.state = View::State::Ready;
    else if (state == "allow") v.state = View::State::Allow;
    else if (state == "room") v.state = View::State::NoRoom, v.needed = 168u << 20, v.free = 40u << 20;
    else if (state == "failed") v.state = View::State::Failed, v.done = 31u << 20, v.why = "the connection dropped";
    else if (state == "new") v.state = View::State::New, v.have = v.version, v.look = View::Look::Current;
    else {
        v.version.clear(), v.size = 0, v.notes.clear();
        v.look = state == "checking" ? View::Look::Looking : state == "offline" ? View::Look::Offline : View::Look::Current;
    }
    return v;
}

void LauncherUpdate::look() {
    if (updater_) updater_->look();
}
void LauncherUpdate::download() {
    if (updater_) updater_->download();
}
void LauncherUpdate::cancel() {
    if (updater_) updater_->cancel();
}
void LauncherUpdate::seen() {
    if (updater_) updater_->seen_new();
    seen_new_ = true, seen_ = ~0u;
}
void LauncherUpdate::set_channel(const std::string& channel) {
    update::Updater::Channel c;
    if (updater_ && update::from_name(channel, c)) updater_->set_channel(c);
}

void LauncherUpdate::install(bool& restart) {
    restart = false;
    if (!updater_ || s_.get != update::Updater::Get::Done || s_.file.empty()) return;
#if defined(SDL_PLATFORM_ANDROID)
    // LauncherActivity.installApk: 2 the installer asked, 1 installs from open-ac not allowed (the system's page for it
    // opened; it goes on by itself once allowed), 0 failed (or no such method).
    const int r = gt3r::platform::with_activity_method("installApk", "(Ljava/lang/String;)I", [&](JNIEnv* env, jobject act, jmethodID m) {
        jstring path = env->NewStringUTF(s_.file.c_str());
        const int got = env->CallIntMethod(act, m, path);
        env->DeleteLocalRef(path);
        return got;
    });
    std::fprintf(stderr, "update: installing %s: %d\n", s_.file.c_str(), r);
    allow_ = r == 1;
    seen_ = ~0u;
#else
    std::string why;
    if (replace_and_start(s_.file, why)) {
        restart = true;
        return;
    }
    std::fprintf(stderr, "update: not installed: %s\n", why.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "open-ac", ("The update could not be installed: " + why).c_str(), nullptr);
#endif
}

int update_check_cli(int argc, char** argv) {
    update::Updater::Options o;
    o.build = update::this_build(false) == update::Build::Quest ? update::Build::Quest : update::this_build(true);
    o.have = update::Version::parse(OPENAC_VERSION);
    std::string channel = "previews";
    bool download = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "quest") o.build = update::Build::Quest;
        else if (a == "manager-linux") o.build = update::Build::ManagerLinux;
        else if (a == "manager-windows") o.build = update::Build::ManagerWindows;
        else if (a == "--have" && i + 1 < argc) o.have = update::Version::parse(argv[++i]);
        else if (a == "--channel" && i + 1 < argc) channel = argv[++i];
        else if (a == "--download") download = true;
        else {
            std::fprintf(stderr, "update-check: unknown argument %s\n", a.c_str());
            return 2;
        }
    }
    if (const char* url = std::getenv("OPENAC_UPDATE_URL"); url && *url) o.releases = url;
    const std::string base = update::default_folder();
    if (base.empty() || !o.have.valid) {
        std::fprintf(stderr, "update-check: no folder for it, or no version\n");
        return 1;
    }
    o.folder = (fs::path(base).parent_path() / "update-check").string();
    o.check_at_start = false;
    std::printf("looking at %s for %s, having %s\n", o.releases.c_str(), (o.build == update::Build::Quest ? "the Quest" : o.build == update::Build::ManagerLinux ? "open-ac Manager on Linux" : "open-ac Manager on Windows"), o.have.text().c_str());
    update::Updater u(std::move(o));
    update::Updater::Channel c;
    if (update::from_name(channel, c)) u.set_channel(c);
    u.look();
    using G = update::Updater::Get;
    using L = update::Updater::Look;
    update::Updater::Snapshot s;
    const auto wait = [&](const std::function<bool()>& done) {
        for (unsigned seen = ~0u; !done();) {
            SDL_Delay(50);
            s = u.snapshot();
            if (s.changes != seen && s.get == G::Going) std::printf("\r%llu of %llu bytes", (unsigned long long)s.done, (unsigned long long)s.total), std::fflush(stdout);
            seen = s.changes;
        }
    };
    wait([&] { return s.look != L::Unknown && s.look != L::Looking; });
    if (s.look == L::Offline) return std::printf("offline: %s\n", s.problem.c_str()), 1;
    if (!s.release) return std::printf("up to date\n"), 0;
    std::printf("offered: %s (%s), %s, %llu bytes, sha256 %s\n", s.release->tag.c_str(), s.release->preview ? "preview" : "release",
                s.asset.name.c_str(), (unsigned long long)s.asset.size, s.asset.sha256.empty() ? "(none given)" : s.asset.sha256.c_str());
    for (const std::string& line : update::note_lines(s.release->notes)) std::printf("  - %s\n", line.c_str());
    if (!download) return 0;
    u.download();
    wait([&] { return s.get == G::Done || s.get == G::Failed || s.get == G::NoRoom; });
    std::printf("\n");
    if (s.get == G::Done) return std::printf("downloaded: %s\n", s.file.c_str()), 0;
    if (s.get == G::NoRoom) return std::printf("no room: %llu needed, %llu free\n", (unsigned long long)s.needed, (unsigned long long)s.free), 1;
    return std::printf("failed: %s\n", s.why.c_str()), 1;
}

} // namespace openac::app
