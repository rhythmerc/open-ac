#include "track_cost_cli.h"

#include "openac/launcher/library.h"
#include "openac/stream/track_cost.h"

#include "base/file.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

namespace openac::app {

namespace {

double mb(u64 b) { return double(b) / (1024.0 * 1024.0); }

void print_track(const std::string& root, const std::string& id, int max_picture) {
    const Uint64 t0 = SDL_GetTicksNS();
    const std::vector<stream::LayoutCost> layouts = stream::track_cost(root, max_picture);
    const double ms = double(SDL_GetTicksNS() - t0) / 1e6;
    for (const stream::LayoutCost& l : layouts) {
        std::string why;
        for (const stream::ModelCost& m : l.models)
            if (!m.readable && why.empty()) why = m.file.substr(m.file.find_last_of('/') + 1) + ": " + m.why;
        std::printf("%-34s %-16s %3zu %8.0f %5llu %8.0f %8.0f %7.2f %7.2f %6.0f %5.1f x %-5.1f %5.1f x %-5.1f %6.0f%s%s\n", id.c_str(),
                    l.layout.empty() ? "-" : l.layout.c_str(), l.models.size(), mb(l.file_bytes), (unsigned long long)l.pictures,
                    mb(l.rgba_bytes()), mb(l.astc_bytes()), double(l.triangles) / 1e6, double(l.far_triangles) / 1e6, mb(l.mesh_bytes()), l.ground_width / 1000.0,
                    l.ground_depth / 1000.0, l.width / 1000.0, l.depth / 1000.0, ms, l.unknown_pictures ? (" (" + std::to_string(l.unknown_pictures) + " pictures unread)").c_str() : "",
                    why.empty() ? "" : ("  " + why).c_str());
        std::fflush(stdout);
    }
}

} // namespace

int track_cost_cli(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "open-ac --track-cost <track folder | install | content folder>\n");
        return 2;
    }
    const std::string folder = argv[2];
    int max_picture = 0;
    for (int i = 3; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--max-picture") max_picture = std::atoi(argv[i + 1]);
    std::printf("%-34s %-16s %3s %8s %5s %8s %8s %7s %7s %6s %13s %13s %6s\n", "track", "layout", "kn5", "MB", "pics", "RGBA MB",
                "ASTC MB", "M tris", "M far", "meshMB", "ground km", "all km", "ms");
    const std::string content = launcher::content_folder(folder);
    if (content.empty()) {
        const std::string id = folder.substr(folder.find_last_of('/') + 1);
        print_track(folder, id, max_picture);
        return 0;
    }
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(content + "/tracks"))
        if (e.dir) print_track(content + "/tracks/" + e.name, e.name, max_picture);
    return 0;
}

} // namespace openac::app
