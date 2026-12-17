#include "openac/net/lobby.h"

#include "openac/net/session.h"
#include "openac/steam/net.h"

#include <cstdlib>

namespace openac::net {

namespace {

LobbyResult refused(const std::string& reason, const std::string& error) {
    LobbyResult r;
    r.reason = reason, r.error = error;
    return r;
}

json::Value text_list(const std::vector<std::string>& list) {
    json::Value out{json::Value::Array{}};
    for (const std::string& s : list) out.push(s);
    return out;
}

// The service's limits: a player's name 12 characters, a lobby's 20.
std::string cut(const std::string& s, size_t n) { return s.size() > n ? s.substr(0, n) : s.empty() ? "player" : s; }

json::Value compat() {
    json::Value c;
    c.set("proto", json::Value(int(kProtocol)));
    c.set("rev", kLobbyRev);
    return c;
}

} // namespace

json::Value settings_json(const LobbySettings& s) {
    json::Value settings;
    settings.set("seats", json::Value(s.seats));
    settings.set("mode", s.mode);
    if (!s.track.empty()) settings.set("track", s.track);
    if (!s.layout.empty()) settings.set("layout", s.layout);
    for (const auto& [key, value] : s.extra.as_object())
        if (key != "seats" && key != "mode" && key != "track" && key != "layout") settings.set(key, value);
    return settings;
}

LobbySettings lobby_settings(const json::Value& s, const std::string& name) {
    LobbySettings out;
    out.seats = int(s["seats"].as_number()), out.mode = s["mode"].as_string();
    out.track = s["track"].as_string(), out.layout = s["layout"].as_string();
    out.name = name;
    json::Value extra{json::Value::Object{}};
    for (const auto& [key, value] : s.as_object())
        if (key != "seats" && key != "mode" && key != "track" && key != "layout") extra.set(key, value);
    out.extra = std::move(extra);
    return out;
}

json::Value PlayerStatus::to_json() const {
    json::Value v;
    v.set("where", where), v.set("ready", ready), v.set("track", track);
    if (!car.empty()) v.set("car", cut(car, 48));
    if (!car_name.empty()) v.set("car_name", cut(car_name, 48));
    if (got >= 0) v.set("got", double(std::min(got, 100)));
    return v;
}

PlayerStatus PlayerStatus::of(const json::Value& v) {
    PlayerStatus s;
    if (!v.is_object()) return s;
    s.said = true;
    s.where = v["where"].as_string() == "driving" ? "driving" : "lobby";
    s.ready = v["ready"].as_bool(), s.track = v["track"].as_bool(true);
    s.car = v["car"].as_string(), s.car_name = v["car_name"].as_string();
    s.got = v.has("got") ? int(v["got"].as_number()) : -1;
    return s;
}

JoinedLobby joined_lobby(const json::Value& body) {
    JoinedLobby j;
    j.id = body["id"].as_string(), j.code = body["code"].as_string(), j.seat = int(body["port"].as_number());
    j.state = body["state"].as_string();
    j.settings = lobby_settings(body["settings"], body["name"].as_string());
    j.relay = body["relay"].as_string();
    j.members = lobby_members(body["members"]);
    return j;
}

std::vector<LobbyMember> lobby_members(const json::Value& list) {
    std::vector<LobbyMember> out;
    for (const json::Value& m : list.as_array()) {
        LobbyMember x;
        x.key = m["key"].as_string(), x.name = m["name"].as_string(), x.tag = m["tag"].as_string();
        x.seat = int(m["port"].as_number());
        for (const json::Value& c : m["candidates"].as_array()) x.candidates.push_back(c.as_string());
        x.status = PlayerStatus::of(m["status"]);
        out.push_back(std::move(x));
    }
    return out;
}

LobbyClient::LobbyClient(std::string url, Identity identity, std::string game)
    : url_(std::move(url)), game_(std::move(game)), identity_(identity) {
    std::string rest = url_;
    if (rest.rfind("https://", 0) == 0) rest = rest.substr(8), tls_ = true, port_ = 443;
    else if (rest.rfind("http://", 0) == 0) rest = rest.substr(7), tls_ = false, port_ = 80;
    if (const size_t slash = rest.find('/'); slash != std::string::npos) rest.resize(slash);
    if (const size_t colon = rest.rfind(':'); colon != std::string::npos && rest.find(']') == std::string::npos)
        port_ = std::atoi(rest.c_str() + colon + 1), rest.resize(colon);
    host_ = rest;
    http_ = std::make_unique<steam::HttpClient>(host_, port_, tls_);
}

LobbyClient::~LobbyClient() = default;

LobbyResult LobbyClient::call_once(const std::string& method, const std::string& path, const json::Value& body) {
    std::vector<std::string> headers{"Accept: application/json"};
    if (!token_.empty()) headers.push_back("Authorization: Bearer " + token_);
    const std::string sep = path.find('?') == std::string::npos ? "?" : "&";
    const std::string text = body.is_null() ? std::string() : body.write();
    const steam::HttpResponse r = http_->request(method, path + sep + "game=" + game_, headers, text, timeout_ms_);
    if (r.status == 0) return refused("offline", "Can't reach the lobby service (" + r.error + ")");
    LobbyResult out;
    std::string why;
    const auto parsed = json::parse(std::string_view(reinterpret_cast<const char*>(r.body.data()), r.body.size()), &why);
    if (parsed) out.body = *parsed;
    if (r.status == 200 && parsed) return out.ok = true, out;
    out.reason = parsed ? out.body["reason"].as_string() : "";
    out.error = parsed ? out.body["error"].as_string() : "";
    if (out.reason.empty()) out.reason = "server";
    if (out.error.empty()) out.error = "The lobby service answered " + std::to_string(r.status);
    return out;
}

LobbyResult LobbyClient::call(const std::string& method, const std::string& path, const json::Value& body) {
    if (token_.empty())
        if (LobbyResult s = sign_in(); !s.ok) return s;
    LobbyResult r = call_once(method, path, body);
    if (!r.ok && r.reason == "unauthorized") { // an hour old: once more, signed in again
        if (LobbyResult s = sign_in(); !s.ok) return s;
        r = call_once(method, path, body);
    }
    return r;
}

LobbyResult LobbyClient::sign_in() {
    token_.clear();
    const std::string key = public_key_text(identity_);
    json::Value b;
    b.set("pubkey", key);
    LobbyResult r = call_once("POST", "/v1/session", b);
    if (!r.ok) return r;
    const std::string nonce = r.body["nonce"].as_string();
    const std::string message = "xeleenet-session-v1\n" + nonce + "\n" + key;
    const auto sig = sign(identity_, ByteSpan(reinterpret_cast<const u8*>(message.data()), message.size()));
    std::string s = steam::base64_encode(ByteSpan(sig.data(), sig.size()));
    for (char& c : s) c = c == '+' ? '-' : c == '/' ? '_' : c;
    while (!s.empty() && s.back() == '=') s.pop_back();
    json::Value v;
    v.set("pubkey", key), v.set("nonce", nonce), v.set("sig", s);
    r = call_once("POST", "/v1/session/verify", v);
    if (!r.ok) return r;
    token_ = r.body["token"].as_string(), tag_ = r.body["tag"].as_string();
    if (token_.empty()) return refused("server", "The lobby service gave no token");
    return r;
}

std::optional<HostedLobby> LobbyClient::host(const std::string& player, const LobbySettings& s,
                                             const std::vector<std::string>& candidates, LobbyResult* result) {
    json::Value b;
    b.set("player", cut(player, 12)), b.set("name", cut(s.name.empty() ? player : s.name, 20)), b.set("visibility", "private"), b.set("ask", false);
    b.set("compat", compat()), b.set("settings", settings_json(s)), b.set("candidates", text_list(candidates));
    LobbyResult r = call("POST", "/v1/lobbies", b);
    if (result) *result = r;
    if (!r.ok) return std::nullopt;
    return HostedLobby{r.body["id"].as_string(), r.body["code"].as_string(), r.body["relay"].as_string()};
}

std::optional<LobbyBeat> LobbyClient::heartbeat(const std::string& id, const std::optional<std::vector<std::string>>& roster,
                                                bool playing, LobbyResult* result, const std::vector<std::string>* candidates,
                                                const PlayerStatus* status) {
    json::Value b;
    b.set("state", playing ? "playing" : "open");
    if (roster) b.set("roster", text_list(*roster));
    if (candidates) b.set("candidates", text_list(*candidates));
    if (status) b.set("status", status->to_json());
    LobbyResult r = call("POST", "/v1/lobbies/" + id + "/heartbeat", b);
    if (result) *result = r;
    if (!r.ok) return std::nullopt;
    return LobbyBeat{r.body["state"].as_string(), r.body["relay"].as_string(), lobby_members(r.body["members"])};
}

LobbyResult LobbyClient::set_settings(const std::string& id, const LobbySettings& s) {
    json::Value b;
    b.set("name", cut(s.name, 20)), b.set("visibility", "private"), b.set("ask", false), b.set("settings", settings_json(s));
    return call("POST", "/v1/lobbies/" + id + "/settings", b);
}

LobbyResult LobbyClient::close(const std::string& id) { return call("POST", "/v1/lobbies/" + id + "/close", json::Value()); }

std::optional<JoinedLobby> LobbyClient::join(const std::string& code, const std::string& player,
                                             const std::vector<std::string>& candidates, LobbyResult* result) {
    json::Value b;
    b.set("code", code), b.set("player", cut(player, 12)), b.set("compat", compat()), b.set("candidates", text_list(candidates));
    LobbyResult r = call("POST", "/v1/join", b);
    if (r.ok && r.body["status"].as_string() != "joined") // (pending: ask before joining, which open-ac's lobbies don't)
        r.ok = false, r.reason = "pending", r.error = "The host hasn't let you in yet";
    if (result) *result = r;
    if (!r.ok) return std::nullopt;
    return joined_lobby(r.body);
}

std::optional<JoinedLobby> LobbyClient::status(const std::string& id, LobbyResult* result) {
    LobbyResult r = call("GET", "/v1/lobbies/" + id + "/join", json::Value());
    if (result) *result = r;
    if (!r.ok) return std::nullopt;
    return joined_lobby(r.body);
}

std::optional<JoinedLobby> LobbyClient::set_status(const std::string& id, const PlayerStatus& status, LobbyResult* result) {
    json::Value b;
    b.set("status", status.to_json());
    LobbyResult r = call("POST", "/v1/lobbies/" + id + "/status", b);
    if (result) *result = r;
    if (!r.ok || r.body["status"].as_string() != "joined") return std::nullopt; // (the host's: no view)
    return joined_lobby(r.body);
}

LobbyResult LobbyClient::leave(const std::string& id) { return call("POST", "/v1/lobbies/" + id + "/leave", json::Value()); }

} // namespace openac::net
