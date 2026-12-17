#pragma once
// The lobby service's client (docs/MULTIPLAYER.md "Lobbies"; the service: rhythmerc/lobby-service, its API in api.go).
// The service only introduces players: a host opens a lobby and gets a six-character code, a joiner gives the code and
// gets everyone's addresses, and they link directly (net::Node). Every call blocks: a session makes them on a thread of
// its own.

#include "openac/base/json.h"
#include "openac/net/identity.h"
#include "openac/net/player_status.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace openac::steam {
class HttpClient;
}

namespace openac::net {

// The service open-ac uses unless told otherwise (OPENAC_LOBBY_URL, --lobby-url): XeleeNet's server, which hosts
// open-ac's lobbies as its game "open-ac". Its STUN answers on kLobbyStunPort of the same host.
constexpr const char* kLobbyUrl = "https://xn.xelee.net";
constexpr int kLobbyStunPort = 3478;
// The build a lobby is for: players on different ones are refused ("version"). The wire's protocol is net::kProtocol;
// this names the rest of what must match.
constexpr const char* kLobbyRev = "open-ac";

struct LobbyMember {
    std::string key, name, tag; // the install's key (base64url), its name, its tag (from the key)
    int seat = 0;               // the service's port: 0 the host, 1.. the guests
    std::vector<std::string> candidates; // where it can be reached ("ip:port")
    PlayerStatus status;
};

// A call's outcome: `ok`, else `reason` (a stable word: not_found, closed, full, playing, version, ...), and `error`
// (a line to show).
struct LobbyResult {
    bool ok = false;
    std::string reason, error;
    json::Value body;
};

// What a lobby is for, as its summary on the service has it: every player's track and layout (folders' names), the mode,
// and the game's own fields (the launcher's: the weather, the time, the traffic; launcher/online.h).
struct LobbySettings {
    int seats = 2;                  // players in all, the host included (2-8)
    std::string mode = "free_roam"; // or "race"
    std::string track, layout;
    std::string name;               // the lobby's (20 characters at most); empty: the host's name
    json::Value extra;              // the summary's other fields (an object): 20 at most (24 with the four above), each a short text, an integer or a flag
};

// A heartbeat's answer: the lobby's state ("open": in the launcher's lobby; "playing": driving), the members with their
// addresses, our relay ticket (for a process taking the lobby over).
struct LobbyBeat {
    std::string state, relay;
    std::vector<LobbyMember> members;
};

struct HostedLobby {
    std::string id, code;
    std::string relay; // our seat's relay ticket (relay.h)
};

struct JoinedLobby {
    std::string id, code;
    std::string state; // "open" or "playing" (LobbyBeat)
    LobbySettings settings;
    int seat = 0;
    std::vector<LobbyMember> members; // the host first
    std::string relay;                // our seat's relay ticket (relay.h)
};

class LobbyClient {
public:
    // `url`: "https://host[:port]" or "http://host[:port]" (a service run locally).
    LobbyClient(std::string url, Identity identity, std::string game = "open-ac");
    ~LobbyClient();

    const std::string& url() const { return url_; }
    std::string host_name() const { return host_; }
    std::string tag() const { return tag_; }
    std::string key() const { return public_key_text(identity_); }
    void set_timeout(int ms) { timeout_ms_ = ms; } // each call's (25 s)

    // Signs in (a nonce from the service, signed): needed before anything else, and again an hour later (the other
    // calls do that themselves when the service says the token is old).
    LobbyResult sign_in();

    // A private lobby. `candidates`: our addresses (1-4).
    std::optional<HostedLobby> host(const std::string& player, const LobbySettings& settings,
                                    const std::vector<std::string>& candidates, LobbyResult* result = nullptr);
    // The host is alive; `roster`: the keys of the guests it is linked to, or in the launcher's lobby everyone in it
    // (others who joined a while ago are dropped); `playing`: driving (a race refuses joins meanwhile, free roam not);
    // `candidates`: our addresses anew (a drive taking over the launcher's lobby), else as they were.
    // `roster` none: nobody dropped (a launcher taking its lobby back from its drive); `status`: ours (none: as it was).
    std::optional<LobbyBeat> heartbeat(const std::string& id, const std::optional<std::vector<std::string>>& roster, bool playing,
                                       LobbyResult* result = nullptr, const std::vector<std::string>* candidates = nullptr,
                                       const PlayerStatus* status = nullptr);
    // The host's: the lobby's settings changed (its seats no fewer than those in it).
    LobbyResult set_settings(const std::string& id, const LobbySettings& settings);
    LobbyResult close(const std::string& id);

    // Joins the lobby with `code`: everyone's addresses, the host first.
    std::optional<JoinedLobby> join(const std::string& code, const std::string& player,
                                    const std::vector<std::string>& candidates, LobbyResult* result = nullptr);
    LobbyResult leave(const std::string& id);
    // A member says what it is now (PlayerStatus), which keeps it in the lobby while its drive isn't linked (in its
    // launcher's lobby while the others drive); answers with its view of the lobby, as status() does.
    std::optional<JoinedLobby> set_status(const std::string& id, const PlayerStatus& status, LobbyResult* result = nullptr);
    // A member's look at its lobby: its state, settings, and everyone with their addresses (the host first).
    std::optional<JoinedLobby> status(const std::string& id, LobbyResult* result = nullptr);

    // One call, signed in again once if the token was old.
    LobbyResult call(const std::string& method, const std::string& path, const json::Value& body);

private:
    LobbyResult call_once(const std::string& method, const std::string& path, const json::Value& body);
    std::string url_, host_, game_;
    int port_ = 443;
    bool tls_ = true;
    int timeout_ms_ = 25000;
    Identity identity_;
    std::string token_, tag_;
    std::unique_ptr<steam::HttpClient> http_;
};

// The members of a lobby reply ("members": [{key, name, tag, port, candidates}]), and a member's view of its lobby.
std::vector<LobbyMember> lobby_members(const json::Value& list);
JoinedLobby joined_lobby(const json::Value& body);
// A lobby's settings as the service's summary has them (lobby_settings() reads them back).
json::Value settings_json(const LobbySettings& settings);
// A summary's settings ("settings" of a reply) with the lobby's name.
LobbySettings lobby_settings(const json::Value& settings, const std::string& name);

} // namespace openac::net
