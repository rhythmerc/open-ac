// open-ac-manager: the PC's side of the headset alone (docs/HEADSET_TRANSFER.md, "open-ac Manager"). It sends cars,
// tracks and Assetto Corsa's base files from this PC to a Quest on its cable, and reads what the Quest has: the
// launcher's Headset screen and the folder it sends from, with no session and no drive.
//
//   open-ac-manager [--content <folder>]           the window
//   open-ac-manager --shot <out.png> [--screen headset | folder | reading] [--headset <state>] [--size <w>x<h>]
//                   [--update-state <state>] [--sheet update]
//                   [--click x,y]... [--hover x,y] a picture of it, its window never shown (launcher.h's states)
//   open-ac-manager --headset-check                what this PC sees of the headset, in headset-check.txt beside the
//                   manager's log (opened in Notepad on Windows; "Check headset.bat" in the Windows zip runs it)

#include "launcher.h"

#include "openac_version.h"

#include "openac/base/user_data.h"
#include "openac/transfer/headset_log.h"
#include "openac/transfer/wpd_device.h"

#include "base/app_identity.h"
#include "base/file.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

const char kUsage[] =
    "open-ac-manager                    send cars, tracks and the game's base files to a headset on its cable\n"
    "  --content <folder>               Assetto Corsa's folder (or its content folder) instead of the one kept\n"
    "  --shot <out.png>                 a picture of it: --screen headset | folder | reading, --headset <state>,\n"
    "                                   --size <w>x<h>, --click x,y, --hover x,y, --update-state <state>,\n"
    "                                   --sheet update\n"
    "  --headset-check                  what this PC sees of the headset (headset-check.txt)\n";

// The check's report written beside the log, shown, and opened for the player to send back.
int headset_check() {
    std::string report = openac::transfer::wpd_report();
    std::fputs(report.c_str(), stdout);
    const std::string folder = openac::user_data_folder();
    if (folder.empty()) return 1;
    // The end of the manager's own log after it: one file to send back.
    if (const auto log = gt3r::read_host_file(openac::transfer::log_file())) {
        std::string text(reinterpret_cast<const char*>(log->data()), log->size());
        size_t from = text.size();
        for (int lines = 0; from > 0 && lines <= 300; --from) lines += text[from - 1] == '\n';
        report += "\n== The end of the manager's log\n" + text.substr(from);
    }
    gt3r::host_make_dir(folder);
    const std::string path = folder + "/headset-check.txt";
    if (!gt3r::write_host_file(path, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(report.data()), report.size()))) return 1;
    openac::transfer::log_line("headset check written to " + path);
#if defined(_WIN32)
    const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wide(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide.data(), n);
    for (wchar_t& c : wide) c = c == L'/' ? L'\\' : c;
    ShellExecuteW(nullptr, L"open", L"notepad.exe", wide.c_str(), nullptr, SW_SHOWNORMAL);
#endif
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    gt3r::set_app_identity({"open-ac Manager", OPENAC_VERSION, "open-ac-manager"});
    openac::app::LauncherOptions o;
    o.program = argv[0], o.manager = true, o.screen = "headset";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool more = i + 1 < argc;
        if (a == "--content" && more) o.folder = argv[++i];
        else if (a == "--headset-check") return headset_check();
        else if (a == "--shot" && more) o.shot = argv[++i];
        else if (a == "--screen" && more) o.screen = argv[++i];
        else if (a == "--headset" && more) o.headset_state = argv[++i];
        else if (a == "--update-state" && more) o.update_state = argv[++i];
        else if (a == "--sheet" && more) o.sheet = argv[++i];
        else if (a == "--size" && more) std::sscanf(argv[++i], "%dx%d", &o.width, &o.height);
        else if (a == "--click" && more) {
            auto& [x, y] = o.clicks.emplace_back(-1, -1);
            std::sscanf(argv[++i], "%d,%d", &x, &y);
        } else if (a == "--hover" && more) {
            auto& h = o.hover.emplace(-1, -1);
            std::sscanf(argv[++i], "%d,%d", &h.first, &h.second);
        } else if (a == "--help" || a == "-h") {
            std::printf("%s", kUsage);
            return 0;
        } else {
            std::fprintf(stderr, "open-ac-manager: unknown argument %s\n%s", a.c_str(), kUsage);
            return 2;
        }
    }
    return openac::app::run_launcher(o);
}
