#include "headset_files.h"

#include "openac/transfer/headset_files.h"
#include "openac/transfer/kmtp_device.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <string>

namespace openac::app {

namespace {

using namespace openac::transfer;

std::string gb(std::uint64_t bytes) {
    char s[32];
    std::snprintf(s, sizeof s, "%.1f GB", double(bytes) / 1e9);
    return s;
}

std::string mb(std::uint64_t bytes) {
    char s[32];
    std::snprintf(s, sizeof s, "%.1f MB", double(bytes) / 1e6);
    return s;
}

std::string names(const std::vector<std::string>& ids) {
    std::string out;
    for (size_t i = 0; i < ids.size() && i < 12; ++i) out += (i ? ", " : "") + ids[i];
    return ids.size() > 12 ? out + ", ..." : out;
}

const char* said(Sent s) {
    switch (s) {
    case Sent::Done: return "there";
    case Sent::Stopped: return "stopped";
    case Sent::Gone: return "the cable came out (the rest goes next time)";
    case Sent::NoApp: return "open open-ac on the headset once first";
    case Sent::NoRoom: return "not enough room";
    case Sent::Failed: break;
    }
    return "failed";
}

std::string folder_name(std::string folder) {
    while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\')) folder.pop_back();
    return folder.substr(folder.find_last_of("/\\") + 1);
}

} // namespace

int headset_files(int argc, char** argv) {
    std::string car, track, game;
    for (int i = 1; i + 1 < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--send-car") car = argv[++i];
        else if (a == "--send-track") track = argv[++i];
        else if (a == "--send-base") game = argv[++i];
    }
    const std::vector<KmtpQuest> quests = kmtp_quests();
    if (quests.empty()) {
        std::printf("No Quest with file access on: plug it in and click USB Detected in the headset (KDE's MTP service "
                    "only, so far).\n");
        return 1;
    }
    const std::unique_ptr<Device> device = open_kmtp(quests.front());
    if (!device) {
        std::printf("%s: no storage\n", quests.front().name.c_str());
        return 1;
    }
    const Uint64 looked = SDL_GetTicksNS();
    const Contents c = read_contents(*device);
    const auto room = device->room();
    std::printf("%s (%s): %s free of %s; looked in %.1f s\n", quests.front().name.c_str(), quests.front().object.c_str(),
                room ? gb(room->free).c_str() : "?", room ? gb(room->capacity).c_str() : "?",
                double(SDL_GetTicksNS() - looked) / 1e9);
    std::printf("the app: %s\nAssetto Corsa's base files: %s\n", c.app ? "opened once" : "never opened",
                c.base_files ? "there" : "missing");
    std::printf("in %s: %zu cars (%s), %zu tracks (%s)\n", c.library.c_str(), c.cars.size(), names(c.cars).c_str(),
                c.tracks.size(), names(c.tracks).c_str());
    if (!c.unfinished.empty()) std::printf("sent in part: %s\n", names(c.unfinished).c_str());

    Item item;
    if (!car.empty()) item = folder_item(Kind::Car, folder_name(car), car);
    else if (!track.empty()) item = folder_item(Kind::Track, folder_name(track), track);
    else if (!game.empty()) item = base_files_item(game);
    else return 0;
    if (item.files.empty()) {
        std::printf("nothing to send from there\n");
        return 1;
    }
    std::printf("sending %s: %zu files, %s\n", item.id.c_str(), item.files.size(), mb(item.bytes()).c_str());
    const Uint64 start = SDL_GetTicksNS();
    Uint64 said_at = 0;
    std::uint64_t first = 0;
    bool counted = false;
    const Sent sent = send_item(*device, item, c.library, [&](std::uint64_t done, std::uint64_t total) {
        if (!counted) first = done, counted = true; // (what was there already)
        const Uint64 now = SDL_GetTicksNS();
        if (now - said_at > 1'000'000'000 || done == total) {
            said_at = now;
            const double seconds = double(now - start) / 1e9, rate = seconds > 0 ? double(done - first) / seconds : 0;
            std::printf("  %s of %s%s%s\n", mb(done).c_str(), mb(total).c_str(), rate > 0 && done < total ? " · " : "",
                        rate > 0 && done < total ? time_left(double(total - done) / rate).c_str() : "");
        }
        return true;
    });
    const double seconds = double(SDL_GetTicksNS() - start) / 1e9;
    std::printf("%s: %s in %.1f s\n", item.id.c_str(), said(sent), seconds);
    return sent == Sent::Done ? 0 : 1;
}

} // namespace openac::app
