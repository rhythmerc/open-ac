#include "lobby_wait_cli.h"

#include "openac/net/lobby_stage.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace openac::app {

bool wait_in_lobby(MultiplayerOptions& m, const std::string& track, const std::string& layout, bool race) {
    net::LobbyStageOptions o;
    o.lobby_url = m.lobby_url;
    if (o.lobby_url.empty())
        if (const char* url = std::getenv("OPENAC_LOBBY_URL")) o.lobby_url = url;
    if (o.lobby_url.empty()) o.lobby_url = net::kLobbyUrl;
    o.identity_file = net::identity_file();
    o.name = m.name;
    if (o.name.empty())
        if (const char* user = std::getenv("USER")) o.name = user;
    if (o.name.empty()) o.name = "player";
    o.host = m.host;
    o.settings.seats = m.players, o.settings.mode = race ? "race" : "free_roam", o.settings.track = track, o.settings.layout = layout;
    o.code = m.join;
    std::string why;
    auto stage = net::LobbyStage::open(o, &why);
    if (!stage) {
        std::fprintf(stderr, "lobby: %s\n", why.c_str());
        return false;
    }
    net::LobbyStage::View v = stage->view();
    if (m.host) {
        std::printf("lobby: %s open for %d players; they join with --join %s --lobby-wait\n", v.code.c_str(), m.players, v.code.c_str());
    } else {
        std::printf("lobby: in %s's lobby %s (%s%s%s, %s)\n", v.members.empty() ? "?" : v.members[0].name.c_str(), v.code.c_str(),
                    v.settings.track.c_str(), v.settings.layout.empty() ? "" : " / ", v.settings.layout.c_str(), v.settings.mode.c_str());
        if (v.settings.track != track || v.settings.layout != layout) {
            std::fprintf(stderr, "lobby: the host drives %s%s%s; this drive is on %s%s%s\n", v.settings.track.c_str(),
                         v.settings.layout.empty() ? "" : " / ", v.settings.layout.c_str(), track.c_str(), layout.empty() ? "" : " / ",
                         layout.c_str());
            return false;
        }
    }
    std::fflush(stdout);
    const int start_with = m.start_with > 0 ? std::min(m.start_with, m.players) : m.players;
    long seen = 0;
    bool asked = false;
    for (;;) {
        v = stage->view();
        if (!v.gone.empty()) {
            std::fprintf(stderr, "lobby: %s\n", v.gone.c_str());
            return false;
        }
        if (v.version != seen) {
            seen = v.version;
            std::string names;
            for (const net::LobbyMember& p : v.members) names += (names.empty() ? "" : ", ") + p.name + "#" + p.tag;
            std::printf("lobby: %zu in, %s%s: %s\n", v.members.size() + 1, v.state == "playing" ? "started" : "waiting",
                        m.host ? "" : "", names.empty() ? "no one else yet" : names.c_str());
            std::fflush(stdout);
        }
        if (v.state == "playing") break;
        if (m.host && !asked && int(v.members.size()) + 1 >= start_with) {
            std::printf("lobby: starting\n");
            stage->start(), asked = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    // To the drive: the host's takes the lobby over, a guest's joins its seat again.
    stage->hand_over();
    if (m.host) m.lobby_id = v.id, m.lobby_code = v.code;
    else m.join = v.code;
    return true;
}

} // namespace openac::app
