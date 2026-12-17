// open-ac-manager: the PC's side of the headset alone (docs/HEADSET_TRANSFER.md, "open-ac Manager"). It sends cars,
// tracks and Assetto Corsa's base files from this PC to a Quest on its cable, and reads what the Quest has: the
// launcher's Headset screen and the folder it sends from, with no session and no drive.
//
//   open-ac-manager [--content <folder>]           the window
//   open-ac-manager --shot <out.png> [--screen headset | folder | reading] [--headset <state>] [--size <w>x<h>]
//                   [--update-state <state>] [--sheet update]
//                   [--click x,y]... [--hover x,y] a picture of it, its window never shown (launcher.h's states)

#include "launcher.h"

#include "openac_version.h"

#include "base/app_identity.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <string>

namespace {

const char kUsage[] =
    "open-ac-manager                    send cars, tracks and the game's base files to a headset on its cable\n"
    "  --content <folder>               Assetto Corsa's folder (or its content folder) instead of the one kept\n"
    "  --shot <out.png>                 a picture of it: --screen headset | folder | reading, --headset <state>,\n"
    "                                   --size <w>x<h>, --click x,y, --hover x,y, --update-state <state>,\n"
    "                                   --sheet update\n";

} // namespace

int main(int argc, char** argv) {
    gt3r::set_app_identity({"open-ac Manager", OPENAC_VERSION, "open-ac-manager"});
    openac::app::LauncherOptions o;
    o.program = argv[0], o.manager = true, o.screen = "headset";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool more = i + 1 < argc;
        if (a == "--content" && more) o.folder = argv[++i];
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
