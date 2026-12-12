#include "openac/steam/client.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "base/gzip.h"
#include "openac/base/json.h"
#include "openac/steam/net.h"

namespace openac::steam {

namespace {

// Steam's message kinds (EMsg) used here.
enum : u32 {
    kMulti = 1,
    kServiceMethodResponse = 147,
    kServiceMethodCallFromClient = 151,
    kClientHeartBeat = 703,
    kClientLogOnResponse = 751,
    kClientLoggedOff = 757,
    kClientLicenseList = 780,
    kClientGetDepotDecryptionKey = 5438,
    kClientGetDepotDecryptionKeyResponse = 5439,
    kClientLogon = 5514,
    kClientPICSProductInfoRequest = 8903,
    kClientPICSProductInfoResponse = 8904,
    kClientPICSAccessTokenRequest = 8905,
    kServiceMethodCallFromClientNonAuthed = 9804,
    kClientHello = 9805,
};
constexpr u32 kProtobufFlag = 0x80000000u;
constexpr u32 kProtocolVersion = 65580;
constexpr u64 kNoJob = ~0ull;
constexpr s32 kOsLinux = -203; // EOSType: Linux, version unknown
constexpr u32 kPlatformSteamClient = 1; // EAuthTokenPlatformType

// OPENAC_STEAM_TRACE=1: each step and message on stderr.
template <typename... A>
void trace(const char* format, A... a) {
    static const bool on = std::getenv("OPENAC_STEAM_TRACE") != nullptr;
    if (!on) return;
    std::fprintf(stderr, "steam: ");
    std::fprintf(stderr, format, a...);
    std::fprintf(stderr, "\n");
}

} // namespace

Client::~Client() { close(); }

void Client::close() {
    {
        std::lock_guard lock(mutex_);
        running_ = false;
    }
    if (reader_.joinable()) reader_.join();
    ws_.reset();
}

bool Client::connected() const {
    std::lock_guard lock(mutex_);
    return running_ && !closed_;
}

bool Client::connect(std::string& error) {
    const HttpResponse list =
        http_get("https://api.steampowered.com/ISteamDirectory/GetCMListForConnect/v1/?cellid=0&cmtype=websockets");
    if (list.status != 200) {
        error = "Steam's directory: " + (list.error.empty() ? "HTTP " + std::to_string(list.status) : list.error);
        return false;
    }
    trace("directory: %zu bytes", list.body.size());
    std::vector<std::string> endpoints;
    std::string why;
    const std::optional<json::Value> v =
        json::parse(std::string_view(reinterpret_cast<const char*>(list.body.data()), list.body.size()), &why);
    if (!v) {
        error = "Steam's directory: " + why;
        return false;
    }
    for (const json::Value& s : (*v)["response"]["serverlist"].as_array())
        if (s["type"].as_string() == "websockets") endpoints.push_back(s["endpoint"].as_string());
    for (size_t i = 0; i < endpoints.size() && i < 5; ++i) {
        std::string host = endpoints[i];
        int port = 443;
        if (const size_t colon = host.rfind(':'); colon != std::string::npos) {
            port = std::atoi(host.c_str() + colon + 1);
            host.resize(colon);
        }
        trace("opening %s:%d", host.c_str(), port);
        ws_ = WebSocket::open(host, port, "/cmsocket/", error);
        trace("%s", ws_ ? "open" : error.c_str());
        if (ws_) break;
    }
    if (!ws_) {
        if (error.empty()) error = "Steam's directory listed no connection managers";
        return false;
    }
    running_ = true;
    closed_ = false;
    reader_ = std::thread([this] { read_loop(); });
    pb::Writer hello;
    hello.varint(1, kProtocolVersion);
    send(kClientHello, hello);
    return true;
}

u64 Client::send(u32 emsg, const pb::Writer& body, const std::string& job_name, bool new_job) {
    u64 job = kNoJob;
    pb::Writer header;
    {
        std::lock_guard lock(mutex_);
        if (new_job) job = next_job_++;
        header.fixed64(1, steam_id_);
        header.int32(2, emsg == kClientHello || emsg == kServiceMethodCallFromClientNonAuthed ? 0 : session_);
    }
    if (job != kNoJob) header.fixed64(10, job);
    if (!job_name.empty()) header.string(12, job_name);
    Bytes out;
    auto put32 = [&](u32 v) {
        for (int i = 0; i < 4; ++i) out.push_back(u8(v >> (8 * i)));
    };
    trace("send %u job %llu %s (%zu bytes)", emsg, (unsigned long long)job, job_name.c_str(), body.data().size());
    put32(emsg | kProtobufFlag);
    put32(u32(header.data().size()));
    out.insert(out.end(), header.data().begin(), header.data().end());
    out.insert(out.end(), body.data().begin(), body.data().end());
    std::lock_guard lock(mutex_);
    outbox_.push_back(std::move(out)); // the reader's thread sends it: one thread on the socket
    return job;
}

void Client::read_loop() {
    auto next_beat = std::chrono::steady_clock::now();
    for (;;) {
        {
            std::lock_guard lock(mutex_);
            if (!running_ || closed_) return;
        }
        std::deque<Bytes> outgoing;
        {
            std::lock_guard lock(mutex_);
            outgoing.swap(outbox_);
        }
        for (const Bytes& out : outgoing)
            if (!ws_->send_binary(out)) {
                std::lock_guard lock(mutex_);
                closed_ = true;
                arrived_.notify_all();
                return;
            }
        Bytes message;
        const int got = ws_->receive(message, 20);
        if (got < 0) {
            std::lock_guard lock(mutex_);
            closed_ = true;
            arrived_.notify_all();
            return;
        }
        if (got > 0) {
            try {
                take(message);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "steam: a message not understood: %s\n", e.what());
            }
        }
        int beat;
        {
            std::lock_guard lock(mutex_);
            beat = heartbeat_seconds_;
        }
        if (beat > 0 && std::chrono::steady_clock::now() >= next_beat) {
            if (next_beat.time_since_epoch().count() != 0) send(kClientHeartBeat, pb::Writer());
            next_beat = std::chrono::steady_clock::now() + std::chrono::seconds(beat);
        }
    }
}

void Client::take(ByteSpan raw) {
    if (raw.size() < 8) return;
    const u32 kind = rd32(raw, 0);
    if (!(kind & kProtobufFlag)) return; // the older struct headers: nothing used here comes with one
    Packet p;
    p.emsg = kind & ~kProtobufFlag;
    const u32 header_size = rd32(raw, 4);
    if (8 + size_t(header_size) > raw.size()) throw FormatError("a header runs past the end");
    const pb::Message header(raw.subspan(8, header_size));
    p.steam_id = header.number(1);
    p.session = header.int32(2);
    p.job_target = header.number(11, kNoJob);
    p.eresult = header.int32(13, 2);
    p.job_name = header.string(12);
    const ByteSpan body = raw.subspan(8 + header_size);
    trace("got %u job %llu eresult %d %s (%zu bytes)", p.emsg, (unsigned long long)p.job_target, p.eresult,
          p.job_name.c_str(), body.size());
    if (p.emsg == kMulti) {
        const pb::Message multi(body);
        const ByteSpan payload = multi.bytes(2);
        const u64 unzipped = multi.number(1);
        const Bytes inner = unzipped ? gt3r::inflate_gzip(payload, size_t(unzipped)) : Bytes(payload.begin(), payload.end());
        size_t at = 0;
        while (at + 4 <= inner.size()) {
            const u32 n = rd32(inner, at);
            if (at + 4 + n > inner.size()) throw FormatError("a message in a multi runs past the end");
            take(ByteSpan(inner).subspan(at + 4, n));
            at += 4 + n;
        }
        return;
    }
    p.body.assign(body.begin(), body.end());
    std::lock_guard lock(mutex_);
    if (p.emsg == kClientLoggedOff) closed_ = true;
    if (p.job_target != kNoJob) jobs_[p.job_target].push_back(std::move(p));
    else unsolicited_.push_back(std::move(p));
    arrived_.notify_all();
}

std::optional<Packet> Client::wait_job(u64 job, int timeout_ms) {
    std::unique_lock lock(mutex_);
    arrived_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return closed_ || !jobs_[job].empty(); });
    auto& q = jobs_[job];
    if (q.empty()) return std::nullopt;
    Packet p = std::move(q.front());
    q.pop_front();
    if (q.empty()) jobs_.erase(job);
    return p;
}

std::optional<Packet> Client::wait_emsg(u32 emsg, int timeout_ms) {
    std::unique_lock lock(mutex_);
    std::optional<Packet> found;
    arrived_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] {
        for (auto it = unsolicited_.begin(); it != unsolicited_.end(); ++it)
            if (it->emsg == emsg) {
                found = std::move(*it);
                unsolicited_.erase(it);
                return true;
            }
        return closed_;
    });
    return found;
}

std::optional<Packet> Client::call_service(const std::string& method, const pb::Writer& body, bool authed,
                                            std::string& error, int timeout_ms) {
    const u64 job = send(authed ? kServiceMethodCallFromClient : kServiceMethodCallFromClientNonAuthed, body, method, true);
    std::optional<Packet> p = wait_job(job, timeout_ms);
    if (!p) {
        error = method + ": no answer";
        return std::nullopt;
    }
    if (p->eresult != 1) {
        error = method + ": " + eresult_name(p->eresult);
        return std::nullopt;
    }
    return p;
}

// --- login ---

bool Client::begin_qr_login(const std::string& device_name, QrLogin& out, std::string& error) {
    pb::Writer details;
    details.string(1, device_name);
    details.varint(2, kPlatformSteamClient);
    details.int32(3, kOsLinux);
    details.varint(4, 1); // a PC
    pb::Writer body;
    body.string(1, device_name);
    body.varint(2, kPlatformSteamClient);
    body.message(3, details);
    body.string(4, "Client");
    const std::optional<Packet> p = call_service("Authentication.BeginAuthSessionViaQR#1", body, false, error);
    if (!p) return false;
    const pb::Message m(p->body);
    out.client_id = m.number(1);
    const ByteSpan id = m.bytes(3);
    out.request_id.assign(id.begin(), id.end());
    out.challenge_url = m.string(2);
    out.interval = m.float32(4, 5);
    if (out.challenge_url.empty()) {
        error = "Steam gave no QR code";
        return false;
    }
    return true;
}

bool Client::poll_qr_login(QrLogin& login, QrResult& result, std::string& error) {
    pb::Writer body;
    body.varint(1, login.client_id);
    body.bytes(2, login.request_id);
    const std::optional<Packet> p = call_service("Authentication.PollAuthSessionStatus#1", body, false, error);
    if (!p) return false;
    const pb::Message m(p->body);
    if (m.has(1)) login.client_id = m.number(1);
    if (m.has(2)) login.challenge_url = m.string(2);
    result.refresh_token = m.string(3);
    result.account_name = m.string(6);
    result.approved = !result.refresh_token.empty();
    return true;
}

bool Client::log_on(const std::string& refresh_token, std::string& error) {
    const u64 id = token_steam_id(refresh_token);
    if (!id) {
        error = "the saved login is not one Steam gave";
        return false;
    }
    {
        std::lock_guard lock(mutex_);
        steam_id_ = id;
    }
    pb::Writer body;
    body.varint(1, kProtocolVersion);
    body.varint(3, 0); // cell
    body.string(6, "english");
    body.varint(7, u32(kOsLinux));
    body.boolean(8, true);
    body.string(96, "open-ac");
    body.string(108, refresh_token);
    send(kClientLogon, body);
    const std::optional<Packet> p = wait_emsg(kClientLogOnResponse, 20000);
    if (!p) {
        error = "Steam did not answer the log on";
        return false;
    }
    const pb::Message m(p->body);
    const s32 result = m.int32(1, 2);
    if (result != 1) {
        error = "Steam refused the log on: " + eresult_name(result);
        return false;
    }
    std::lock_guard lock(mutex_);
    steam_id_ = p->steam_id;
    session_ = p->session;
    cell_id_ = u32(m.number(7));
    heartbeat_seconds_ = std::max(5, int(m.int32(3, 9)));
    return true;
}

// --- what the account has ---

std::vector<Client::License> Client::licenses(std::string& error) {
    std::vector<License> out;
    const std::optional<Packet> p = wait_emsg(kClientLicenseList, 20000);
    if (!p) {
        error = "Steam sent no license list";
        return out;
    }
    const pb::Message m(p->body);
    for (ByteSpan l : m.all_bytes(2)) {
        const pb::Message lm(l);
        out.push_back({u32(lm.number(1)), lm.number(17)});
    }
    return out;
}

std::map<u32, KeyValue> Client::package_info(const std::vector<License>& packages, std::string& error) {
    std::map<u32, KeyValue> out;
    pb::Writer body;
    for (const License& l : packages) {
        pb::Writer one;
        one.varint(1, l.package_id);
        if (l.access_token) one.varint(2, l.access_token);
        body.message(1, one);
    }
    body.boolean(7, true);
    const u64 job = send(kClientPICSProductInfoRequest, body, {}, true);
    for (;;) {
        const std::optional<Packet> p = wait_job(job, 30000);
        if (!p) {
            error = "Steam did not send the packages' information";
            return out;
        }
        const pb::Message m(p->body);
        for (ByteSpan pkg : m.all_bytes(3)) {
            const pb::Message pm(pkg);
            const ByteSpan buffer = pm.bytes(5);
            if (buffer.size() > 4) out[u32(pm.number(1))] = parse_binary_keyvalues(buffer.subspan(4));
        }
        if (!m.number(6)) return out; // response_pending
    }
}

std::map<u32, KeyValue> Client::app_info(const std::vector<u32>& apps, std::string& error) {
    std::map<u32, KeyValue> out;
    // Each app's access token first: without one, some apps' information comes without its depots.
    pb::Writer token_request;
    for (u32 a : apps) token_request.varint(2, a);
    const u64 token_job = send(kClientPICSAccessTokenRequest, token_request, {}, true);
    std::map<u32, u64> tokens;
    if (const std::optional<Packet> t = wait_job(token_job, 15000)) {
        const pb::Message tm(t->body);
        for (ByteSpan at : tm.all_bytes(3)) {
            const pb::Message am(at);
            tokens[u32(am.number(1))] = am.number(2);
        }
    }
    pb::Writer body;
    for (u32 a : apps) {
        pb::Writer one;
        one.varint(1, a);
        if (tokens[a]) one.varint(2, tokens[a]);
        body.message(2, one);
    }
    body.boolean(7, true);
    const u64 job = send(kClientPICSProductInfoRequest, body, {}, true);
    for (;;) {
        const std::optional<Packet> p = wait_job(job, 30000);
        if (!p) {
            error = "Steam did not send the apps' information";
            return out;
        }
        const pb::Message m(p->body);
        for (ByteSpan app : m.all_bytes(1)) {
            const pb::Message am(app);
            ByteSpan buffer = am.bytes(5);
            while (!buffer.empty() && buffer.back() == 0) buffer = buffer.first(buffer.size() - 1);
            out[u32(am.number(1))] =
                parse_text_keyvalues(std::string_view(reinterpret_cast<const char*>(buffer.data()), buffer.size()));
        }
        if (!m.number(6)) return out;
    }
}

std::optional<Bytes> Client::depot_key(u32 app, u32 depot, s32& eresult) {
    pb::Writer body;
    body.varint(1, depot);
    body.varint(2, app);
    const u64 job = send(kClientGetDepotDecryptionKey, body, {}, true);
    const std::optional<Packet> p = wait_job(job, 15000);
    eresult = 2;
    if (!p) return std::nullopt;
    const pb::Message m(p->body);
    eresult = m.int32(1, 2);
    if (eresult != 1) return std::nullopt;
    const ByteSpan key = m.bytes(3);
    if (key.size() != 32) return std::nullopt;
    return Bytes(key.begin(), key.end());
}

u64 Client::manifest_request_code(u32 app, u32 depot, u64 manifest, const std::string& branch, std::string& error) {
    pb::Writer body;
    body.varint(1, app);
    body.varint(2, depot);
    body.varint(3, manifest);
    body.string(4, branch);
    const std::optional<Packet> p = call_service("ContentServerDirectory.GetManifestRequestCode#1", body, true, error);
    return p ? pb::Message(p->body).number(1) : 0;
}

std::vector<Client::ContentServer> Client::content_servers(std::string& error) {
    std::vector<ContentServer> out;
    pb::Writer body;
    body.varint(1, cell_id_);
    body.varint(2, 20);
    const std::optional<Packet> p = call_service("ContentServerDirectory.GetServersForSteamPipe#1", body, true, error);
    if (!p) return out;
    const pb::Message m(p->body);
    for (ByteSpan s : m.all_bytes(1)) {
        const pb::Message sm(s);
        ContentServer c;
        c.type = sm.string(1);
        c.load = sm.int32(4);
        c.host = sm.string(8);
        c.vhost = sm.string(9);
        const std::string https = sm.string(12);
        c.https = https == "mandatory" || https == "optional";
        if (sm.number(7)) continue; // Steam China's only
        out.push_back(c);
    }
    return out;
}

std::string Client::eresult_name(s32 r) {
    switch (r) {
    case 1: return "OK";
    case 2: return "failed";
    case 3: return "no connection";
    case 5: return "invalid password or token";
    case 8: return "invalid parameter";
    case 9: return "not found";
    case 15: return "access denied";
    case 16: return "timed out";
    case 27: return "expired";
    case 84: return "rate limited";
    case 88: return "two-factor code mismatch";
    default: return "EResult " + std::to_string(r);
    }
}

// --- tokens ---

namespace {

std::optional<json::Value> token_claims(const std::string& token) {
    const size_t a = token.find('.');
    const size_t b = a == std::string::npos ? a : token.find('.', a + 1);
    if (b == std::string::npos) return std::nullopt;
    const Bytes payload = base64_decode(std::string_view(token).substr(a + 1, b - a - 1), true);
    return json::parse(std::string_view(reinterpret_cast<const char*>(payload.data()), payload.size()));
}

} // namespace

u64 token_steam_id(const std::string& token) {
    const std::optional<json::Value> c = token_claims(token);
    return c ? std::strtoull((*c)["sub"].as_string().c_str(), nullptr, 10) : 0;
}

s64 token_expiry(const std::string& token) {
    const std::optional<json::Value> c = token_claims(token);
    return c ? s64((*c)["exp"].as_number()) : 0;
}

} // namespace openac::steam
