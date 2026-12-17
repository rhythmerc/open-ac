#include "mods_cli.h"

#include "openac/base/user_data.h"
#include "openac/launcher/library.h"
#include "openac/launcher/session.h"
#include "openac/mods/install.h"

#include <cstdio>
#include <string>

namespace openac::app {

namespace {

const char* kind_name(mods::Found::Kind k) {
    return k == mods::Found::Kind::Car ? "car" : k == mods::Found::Kind::Track ? "track" : k == mods::Found::Kind::Traffic ? "traffic" : "skin";
}

void print_list(const char* title, const std::vector<std::string>& items) {
    if (items.empty()) return;
    std::printf("%s:\n", title);
    for (const std::string& s : items) std::printf("  %s\n", s.c_str());
}

} // namespace

int mods_cli(int argc, char** argv) {
    std::string archive, folder, traffic_for;
    bool list = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--folder" && i + 1 < argc) folder = argv[++i];
        else if (a == "--list") list = true;
        else if (a == "--track" && i + 1 < argc) traffic_for = argv[++i];
        else if (archive.empty() && a.compare(0, 2, "--") != 0) archive = a;
    }
    if (archive.empty()) {
        std::fprintf(stderr, "open-ac --install-mod <archive> [--folder <dir>] [--list] [--track <id>: traffic lanes' track]\n");
        return 2;
    }
    if (list) {
        std::string error;
        const auto files = mods::list_archive(archive, error);
        if (!files) {
            std::fprintf(stderr, "%s: %s\n", archive.c_str(), error.c_str());
            return 1;
        }
        const mods::Contents c = mods::find_contents(*files);
        static const char* lanes[] = {"a package", "lane files", "the traffic planner's", "a racing line"};
        for (const mods::Found& f : c.found)
            if (f.kind == mods::Found::Kind::Traffic)
                std::printf("traffic (%s) from \"%s\"%s%s%s%s\n", lanes[int(f.lanes)], f.root.c_str(), f.track_hint.empty() ? "" : ", track ",
                            f.track_hint.c_str(), f.layout_hint.empty() ? "" : ", layout ", f.layout_hint.c_str());
            else
                std::printf("%s %s%s (%.1f MB) from \"%s\"\n", kind_name(f.kind), f.kind == mods::Found::Kind::Skin ? (f.car + "/").c_str() : "",
                            f.id.c_str(), double(f.bytes) / 1e6, f.root.c_str());
        print_list("archives within it", c.archives);
        print_list("not installed", c.left);
        return 0;
    }
    // (a folder given is that one or nothing: never the install found instead)
    const bool given = !folder.empty();
    if (!given) folder = launcher::read_session(user_data_folder() + "/session.json").folder;
    std::string content = launcher::content_folder(folder);
    if (content.empty() && given) {
        std::fprintf(stderr, "%s: not a content folder (one with cars/ and tracks/, or an install's content/)\n", folder.c_str());
        return 1;
    }
    if (content.empty()) content = launcher::content_folder(launcher::find_install());
    if (content.empty()) {
        std::fprintf(stderr, "no content folder (one with cars/ and tracks/): give --folder\n");
        return 1;
    }
    mods::Installed done;
    std::string error;
    int shown = -1;
    const bool ok = mods::install_archive(archive, content, user_data_folder() + "/mod-scratch", done, error, [&](uint64_t w, uint64_t total) {
        const int pct = total ? int(100 * w / total) : 0;
        if (pct / 10 != shown) shown = pct / 10, std::printf("%d%%\n", pct), std::fflush(stdout);
    }, nullptr, traffic_for);
    std::printf("into %s\n", content.c_str());
    print_list("added", done.added);
    print_list("updated", done.updated);
    print_list("skipped", done.skipped);
    print_list("not installed", done.left);
    if (!ok) {
        std::fprintf(stderr, "%s: %s\n", archive.c_str(), error.c_str());
        return 1;
    }
    return 0;
}

} // namespace openac::app
