#pragma once
// A Steam client, as far as fetching a game's files needs one (docs/STEAM.md): a connection to one of Steam's
// connection managers over a WebSocket, a login by QR code approved in the Steam phone app (no password ever passes
// through open-ac), then a log on with the refresh token that login gave. From there: the account's licenses, products'
// information, depot keys, manifest request codes and Steam's content servers. A thread of its own reads what Steam
// sends, sends what calls queue, and keeps the heartbeat; calls wait for their answer.

#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "openac/base/types.h"
#include "openac/steam/keyvalues.h"
#include "openac/steam/protobuf.h"

namespace openac::steam {

class WebSocket;

// One message from Steam: its kind (EMsg), its header's fields that matter here, and its body.
struct Packet {
    u32 emsg = 0;
    u64 steam_id = 0;
    s32 session = 0;
    u64 job_target = ~0ull;
    s32 eresult = 2;
    std::string job_name;
    Bytes body;
};

class Client {
public:
    Client() = default;
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // To a connection manager from Steam's directory. False, with `error` set, when none answers.
    bool connect(std::string& error);
    bool connected() const;

    // A login by QR code: the code to show is `challenge_url` (it changes while waiting: show the new one).
    struct QrLogin {
        u64 client_id = 0;
        Bytes request_id;
        std::string challenge_url;
        float interval = 5; // seconds between polls
    };
    bool begin_qr_login(const std::string& device_name, QrLogin& out, std::string& error);
    // Once: `approved` true with the token and account when the phone has approved it. False on a failure (the login
    // expired or was declined).
    struct QrResult {
        bool approved = false;
        std::string refresh_token, account_name;
    };
    bool poll_qr_login(QrLogin& login, QrResult& result, std::string& error);

    // Logged on with a refresh token from a QR login. False, with `error` set, when Steam refuses it.
    bool log_on(const std::string& refresh_token, std::string& error);
    u64 steam_id() const { return steam_id_; }
    u32 cell_id() const { return cell_id_; }

    struct License {
        u32 package_id = 0;
        u64 access_token = 0;
    };
    // The account's licenses, as Steam sends them after the log on.
    std::vector<License> licenses(std::string& error);

    // Product information: each package's (binary KeyValues, under its id) and each app's (text, under "appinfo").
    std::map<u32, KeyValue> package_info(const std::vector<License>& packages, std::string& error);
    std::map<u32, KeyValue> app_info(const std::vector<u32>& apps, std::string& error);

    // A depot's key, for an account that owns it; `eresult` is Steam's answer (1: OK, 15: access denied).
    std::optional<Bytes> depot_key(u32 app, u32 depot, s32& eresult);
    // The code a manifest's download needs (0 when Steam gives none).
    u64 manifest_request_code(u32 app, u32 depot, u64 manifest, const std::string& branch, std::string& error);

    struct ContentServer {
        std::string type, host, vhost;
        bool https = false;
        int load = 0;
    };
    std::vector<ContentServer> content_servers(std::string& error);

    static std::string eresult_name(s32 eresult);

private:
    u64 send(u32 emsg, const pb::Writer& body, const std::string& job_name = {}, bool new_job = false);
    std::optional<Packet> wait_job(u64 job, int timeout_ms);
    std::optional<Packet> wait_emsg(u32 emsg, int timeout_ms);
    std::optional<Packet> call_service(const std::string& method, const pb::Writer& body, bool authed, std::string& error,
                                       int timeout_ms = 15000);
    void read_loop();
    void take(ByteSpan raw);
    void close();

    std::unique_ptr<WebSocket> ws_;
    std::thread reader_;
    mutable std::mutex mutex_; // what follows
    std::deque<Bytes> outbox_; // to send, by the reader's thread
    std::condition_variable arrived_;
    bool running_ = false, closed_ = false;
    std::map<u64, std::deque<Packet>> jobs_;
    std::deque<Packet> unsolicited_;
    u64 next_job_ = 1;
    u64 steam_id_ = 0;
    s32 session_ = 0;
    u32 cell_id_ = 0;
    int heartbeat_seconds_ = 0;
};

// The account a refresh token is for (a JWT's "sub"), 0 when it is not one; its expiry, seconds since 1970.
u64 token_steam_id(const std::string& token);
s64 token_expiry(const std::string& token);

} // namespace openac::steam
