#include "openac/steam/net.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <random>

#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/sha1.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

namespace openac::steam {

namespace {

std::string mbed_error(int code) {
    char text[160];
    mbedtls_strerror(code, text, sizeof text);
    return text;
}

void init_crypto() {
    static std::once_flag once;
    std::call_once(once, [] { psa_crypto_init(); });
}

// The system's certificate authorities, read once: a Linux distribution's bundle, or Android's folder of them.
const mbedtls_x509_crt* authorities(std::string& error) {
    static mbedtls_x509_crt chain;
    static bool loaded = false;
    static std::string why;
    static std::once_flag once;
    std::call_once(once, [] {
        mbedtls_x509_crt_init(&chain);
        const char* bundles[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                 "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"};
        for (const char* b : bundles) {
            std::error_code ec;
            if (std::filesystem::exists(b, ec) && mbedtls_x509_crt_parse_file(&chain, b) >= 0 && chain.version != 0) {
                loaded = true;
                return;
            }
        }
        std::error_code ec;
        if (std::filesystem::is_directory("/system/etc/security/cacerts", ec) &&
            mbedtls_x509_crt_parse_path(&chain, "/system/etc/security/cacerts") >= 0 && chain.version != 0) {
            loaded = true;
            return;
        }
        why = "no certificate authorities found on this system";
    });
    error = why;
    return loaded ? &chain : nullptr;
}

} // namespace

struct Connection::State {
    bool tls = false;
    mbedtls_net_context net;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    State() {
        mbedtls_net_init(&net);
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&conf);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
    }
    ~State() {
        if (tls) mbedtls_ssl_close_notify(&ssl);
        mbedtls_net_free(&net);
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&conf);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }
};

Connection::Connection() : s_(std::make_unique<State>()) {}
Connection::~Connection() = default;

std::unique_ptr<Connection> Connection::open(const std::string& host, int port, bool tls, std::string& error) {
    init_crypto();
    std::unique_ptr<Connection> c(new Connection());
    State& s = *c->s_;
    int r = mbedtls_net_connect(&s.net, host.c_str(), std::to_string(port).c_str(), MBEDTLS_NET_PROTO_TCP);
    if (r != 0) {
        error = host + ": " + mbed_error(r);
        return nullptr;
    }
    if (!tls) return c;
    const mbedtls_x509_crt* ca = authorities(error);
    if (!ca) return nullptr;
    const char* personal = "open-ac";
    if ((r = mbedtls_ctr_drbg_seed(&s.drbg, mbedtls_entropy_func, &s.entropy,
                                   reinterpret_cast<const unsigned char*>(personal), std::strlen(personal))) != 0 ||
        (r = mbedtls_ssl_config_defaults(&s.conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT)) != 0) {
        error = mbed_error(r);
        return nullptr;
    }
    mbedtls_ssl_conf_authmode(&s.conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&s.conf, const_cast<mbedtls_x509_crt*>(ca), nullptr);
    mbedtls_ssl_conf_rng(&s.conf, mbedtls_ctr_drbg_random, &s.drbg);
    mbedtls_ssl_conf_read_timeout(&s.conf, 30000);
    if ((r = mbedtls_ssl_setup(&s.ssl, &s.conf)) != 0 || (r = mbedtls_ssl_set_hostname(&s.ssl, host.c_str())) != 0) {
        error = mbed_error(r);
        return nullptr;
    }
    mbedtls_ssl_set_bio(&s.ssl, &s.net, mbedtls_net_send, mbedtls_net_recv, mbedtls_net_recv_timeout);
    while ((r = mbedtls_ssl_handshake(&s.ssl)) != 0) {
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        error = host + ": TLS: " + mbed_error(r);
        return nullptr;
    }
    s.tls = true;
    return c;
}

bool Connection::write(ByteSpan data) {
    size_t at = 0;
    while (at < data.size()) {
        const int r = s_->tls ? mbedtls_ssl_write(&s_->ssl, data.data() + at, data.size() - at)
                              : mbedtls_net_send(&s_->net, data.data() + at, data.size() - at);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) return false;
        at += size_t(r);
    }
    return true;
}

int Connection::read(u8* out, size_t size, int timeout_ms) {
    const u32 wait = u32(std::max(timeout_ms, 1)); // 0 would be forever
    for (;;) {
        int r;
        if (s_->tls) {
            mbedtls_ssl_conf_read_timeout(&s_->conf, wait);
            r = mbedtls_ssl_read(&s_->ssl, out, size);
        } else {
            r = mbedtls_net_recv_timeout(&s_->net, out, size, wait);
        }
        if (r > 0) return r;
        if (r == MBEDTLS_ERR_SSL_TIMEOUT || r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
        return -1;
    }
}

// --- HTTP ---

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

size_t find_bytes(const Bytes& b, std::string_view what, size_t from = 0) {
    if (b.size() < what.size()) return std::string::npos;
    for (size_t i = from; i + what.size() <= b.size(); ++i)
        if (std::memcmp(b.data() + i, what.data(), what.size()) == 0) return i;
    return std::string::npos;
}

struct Head {
    int status = 0;
    std::vector<std::pair<std::string, std::string>> fields; // names in lower case
    std::string get(const std::string& name) const {
        for (const auto& [n, v] : fields)
            if (n == name) return v;
        return {};
    }
};

Head parse_head(std::string_view text) {
    Head h;
    size_t line_end = text.find("\r\n");
    const std::string_view status = text.substr(0, line_end);
    const size_t sp = status.find(' ');
    if (sp != std::string_view::npos) h.status = std::atoi(std::string(status.substr(sp + 1, 3)).c_str());
    while (line_end != std::string_view::npos && line_end + 2 < text.size()) {
        const size_t start = line_end + 2;
        line_end = text.find("\r\n", start);
        const std::string_view line = text.substr(start, line_end - start);
        const size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        std::string value(line.substr(colon + 1));
        while (!value.empty() && value.front() == ' ') value.erase(value.begin());
        while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.pop_back();
        h.fields.emplace_back(lower(std::string(line.substr(0, colon))), value);
    }
    return h;
}

} // namespace

bool HttpClient::read_more(int timeout_ms) {
    u8 buf[65536];
    const int n = conn_->read(buf, sizeof buf, timeout_ms);
    if (n <= 0) return false;
    pending_.insert(pending_.end(), buf, buf + n);
    return true;
}

HttpResponse HttpClient::request(const std::string& method, const std::string& path, const std::vector<std::string>& headers,
                                 std::string_view body, int timeout_ms, const std::string& content_type) {
    const bool reused = conn_ != nullptr;
    HttpResponse r = request_once(method, path, headers, body, timeout_ms, content_type);
    if (r.status == 0 && reused) { // the server may have closed a kept-alive connection: once more on a new one
        conn_.reset();
        r = request_once(method, path, headers, body, timeout_ms, content_type);
    }
    return r;
}

HttpResponse HttpClient::request_once(const std::string& method, const std::string& path, const std::vector<std::string>& headers,
                                      std::string_view body, int timeout_ms, const std::string& content_type) {
    HttpResponse out;
    if (!conn_) {
        pending_.clear();
        conn_ = Connection::open(host_, port_, tls_, out.error);
        if (!conn_) return out;
    }
    std::string request = method + " " + path + " HTTP/1.1\r\nHost: " + host_ +
                          "\r\nUser-Agent: open-ac\r\nAccept-Encoding: identity\r\nConnection: keep-alive\r\n";
    for (const std::string& h : headers) request += h + "\r\n";
    if (!body.empty() || (method != "GET" && method != "HEAD"))
        request += (body.empty() ? "" : "Content-Type: " + content_type + "\r\n") + "Content-Length: " + std::to_string(body.size()) + "\r\n";
    request += "\r\n";
    request += body;
    if (!conn_->write(ByteSpan(reinterpret_cast<const u8*>(request.data()), request.size()))) {
        conn_.reset();
        out.error = host_ + ": the request could not be sent";
        return out;
    }
    size_t head_end;
    while ((head_end = find_bytes(pending_, "\r\n\r\n")) == std::string::npos) {
        if (!read_more(timeout_ms)) {
            conn_.reset();
            out.error = host_ + ": no answer";
            return out;
        }
    }
    const Head head = parse_head(std::string_view(reinterpret_cast<const char*>(pending_.data()), head_end + 2));
    pending_.erase(pending_.begin(), pending_.begin() + long(head_end + 4));
    bool keep = lower(head.get("connection")) != "close";
    auto fail = [&](const char* why) {
        conn_.reset();
        out.status = 0;
        out.error = host_ + ": " + why;
        return out;
    };
    if (lower(head.get("transfer-encoding")).find("chunked") != std::string::npos) {
        for (;;) {
            size_t line;
            while ((line = find_bytes(pending_, "\r\n")) == std::string::npos)
                if (!read_more(timeout_ms)) return fail("the answer stopped");
            const size_t n = std::strtoul(std::string(pending_.begin(), pending_.begin() + long(line)).c_str(), nullptr, 16);
            while (pending_.size() < line + 2 + n + 2)
                if (!read_more(timeout_ms)) return fail("the answer stopped");
            out.body.insert(out.body.end(), pending_.begin() + long(line + 2), pending_.begin() + long(line + 2 + n));
            pending_.erase(pending_.begin(), pending_.begin() + long(line + 2 + n + 2));
            if (n == 0) break; // (no trailers expected)
        }
    } else if (const std::string length = head.get("content-length"); !length.empty()) {
        const size_t n = std::strtoull(length.c_str(), nullptr, 10);
        while (pending_.size() < n)
            if (!read_more(timeout_ms)) return fail("the answer stopped");
        out.body.assign(pending_.begin(), pending_.begin() + long(n));
        pending_.erase(pending_.begin(), pending_.begin() + long(n));
    } else {
        while (read_more(timeout_ms)) {
        }
        out.body = std::move(pending_);
        pending_.clear();
        keep = false;
    }
    out.status = head.status;
    if (!keep) conn_.reset();
    return out;
}

HttpResponse http_get(const std::string& url, int timeout_ms) {
    HttpResponse bad;
    const size_t scheme_end = url.find("://");
    if (scheme_end == std::string::npos) {
        bad.error = "not a URL: " + url;
        return bad;
    }
    const bool tls = url.compare(0, scheme_end, "https") == 0;
    const size_t host_start = scheme_end + 3;
    const size_t path_start = url.find('/', host_start);
    std::string host = url.substr(host_start, path_start - host_start);
    const std::string path = path_start == std::string::npos ? "/" : url.substr(path_start);
    int port = tls ? 443 : 80;
    if (const size_t colon = host.find(':'); colon != std::string::npos) {
        port = std::atoi(host.c_str() + colon + 1);
        host.resize(colon);
    }
    HttpClient client(host, port, tls);
    return client.get(path, timeout_ms);
}

namespace {

struct Url {
    bool tls = false;
    std::string host, path;
    int port = 0;
};

bool split_url(const std::string& url, Url& out) {
    const size_t scheme_end = url.find("://");
    if (scheme_end == std::string::npos) return false;
    out.tls = url.compare(0, scheme_end, "https") == 0;
    const size_t host_start = scheme_end + 3;
    const size_t path_start = url.find('/', host_start);
    out.host = url.substr(host_start, path_start - host_start);
    out.path = path_start == std::string::npos ? "/" : url.substr(path_start);
    out.port = out.tls ? 443 : 80;
    if (const size_t colon = out.host.find(':'); colon != std::string::npos) {
        out.port = std::atoi(out.host.c_str() + colon + 1);
        out.host.resize(colon);
    }
    return !out.host.empty();
}

} // namespace

HttpResponse http_get_streamed(const std::string& start, const std::vector<std::string>& headers, const StreamHead& head,
                               const StreamBody& body, int timeout_ms) {
    HttpResponse out;
    std::string url = start;
    for (int hop = 0; hop <= 5; ++hop) {
        Url u;
        if (!split_url(url, u)) {
            out.error = "not a URL: " + url;
            return out;
        }
        std::unique_ptr<Connection> conn = Connection::open(u.host, u.port, u.tls, out.error);
        if (!conn) return out;
        std::string request = "GET " + u.path + " HTTP/1.1\r\nHost: " + u.host +
                              "\r\nUser-Agent: open-ac\r\nAccept-Encoding: identity\r\nConnection: close\r\n";
        for (const std::string& h : headers) request += h + "\r\n";
        request += "\r\n";
        if (!conn->write(ByteSpan(reinterpret_cast<const u8*>(request.data()), request.size()))) {
            out.error = u.host + ": the request could not be sent";
            return out;
        }
        Bytes pending;
        auto more = [&] {
            u8 buf[65536];
            const int n = conn->read(buf, sizeof buf, timeout_ms);
            if (n <= 0) return false;
            pending.insert(pending.end(), buf, buf + n);
            return true;
        };
        size_t head_end;
        while ((head_end = find_bytes(pending, "\r\n\r\n")) == std::string::npos) {
            if (!more()) {
                out.error = u.host + ": no answer";
                return out;
            }
        }
        const Head h = parse_head(std::string_view(reinterpret_cast<const char*>(pending.data()), head_end + 2));
        pending.erase(pending.begin(), pending.begin() + long(head_end + 4));
        if (h.status >= 300 && h.status < 400 && h.status != 304 && !h.get("location").empty()) {
            const std::string to = h.get("location");
            url = to.find("://") != std::string::npos ? to
                  : (u.tls ? "https://" : "http://") + u.host + (u.port != (u.tls ? 443 : 80) ? ":" + std::to_string(u.port) : "") + to;
            continue;
        }
        auto stopped = [&] {
            out.status = 0;
            out.error = "stopped";
            return out;
        };
        auto cut = [&] {
            out.status = 0;
            out.error = u.host + ": the answer stopped";
            return out;
        };
        const std::string length = h.get("content-length");
        const bool chunked = lower(h.get("transfer-encoding")).find("chunked") != std::string::npos;
        const u64 n = chunked || length.empty() ? 0 : std::strtoull(length.c_str(), nullptr, 10);
        if (head && !head(h.status, n)) return stopped();
        out.status = h.status;
        if (chunked) {
            for (;;) {
                size_t line;
                while ((line = find_bytes(pending, "\r\n")) == std::string::npos)
                    if (!more()) return cut();
                u64 left = std::strtoull(std::string(pending.begin(), pending.begin() + long(line)).c_str(), nullptr, 16);
                pending.erase(pending.begin(), pending.begin() + long(line + 2));
                if (left == 0) break; // (no trailers expected)
                while (left > 0) {
                    if (pending.empty() && !more()) return cut();
                    const size_t take = size_t(std::min<u64>(left, pending.size()));
                    if (body && !body(ByteSpan(pending.data(), take))) return stopped();
                    pending.erase(pending.begin(), pending.begin() + long(take));
                    left -= take;
                }
                while (pending.size() < 2)
                    if (!more()) return cut();
                pending.erase(pending.begin(), pending.begin() + 2);
            }
        } else {
            u64 got = 0;
            for (;;) {
                if (!pending.empty()) {
                    const size_t take = length.empty() ? pending.size() : size_t(std::min<u64>(n - got, pending.size()));
                    if (take > 0 && body && !body(ByteSpan(pending.data(), take))) return stopped();
                    got += take;
                    pending.clear();
                }
                if (!length.empty() && got >= n) break;
                if (!more()) {
                    if (length.empty()) break; // (the body ends with the connection)
                    return cut();
                }
            }
        }
        return out;
    }
    out.error = "too many redirects: " + url;
    return out;
}

// --- WebSocket (RFC 6455) ---

std::unique_ptr<WebSocket> WebSocket::open(const std::string& host, int port, const std::string& path, std::string& error) {
    std::unique_ptr<WebSocket> ws(new WebSocket());
    ws->conn_ = Connection::open(host, port, true, error);
    if (!ws->conn_) return nullptr;
    const std::string key = base64_encode(random_bytes(16));
    const std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + host +
                                "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
                                "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: open-ac\r\n\r\n";
    if (!ws->conn_->write(ByteSpan(reinterpret_cast<const u8*>(request.data()), request.size()))) {
        error = host + ": the WebSocket request could not be sent";
        return nullptr;
    }
    size_t head_end;
    while ((head_end = find_bytes(ws->in_, "\r\n\r\n")) == std::string::npos) {
        u8 buf[4096];
        const int n = ws->conn_->read(buf, sizeof buf, 15000);
        if (n <= 0) {
            error = host + ": no WebSocket answer";
            return nullptr;
        }
        ws->in_.insert(ws->in_.end(), buf, buf + n);
    }
    const Head head = parse_head(std::string_view(reinterpret_cast<const char*>(ws->in_.data()), head_end + 2));
    ws->in_.erase(ws->in_.begin(), ws->in_.begin() + long(head_end + 4));
    const std::string accept_from = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    u8 sha[20];
    mbedtls_sha1(reinterpret_cast<const u8*>(accept_from.data()), accept_from.size(), sha);
    if (head.status != 101 || head.get("sec-websocket-accept") != base64_encode(ByteSpan(sha, 20))) {
        error = host + ": the WebSocket was refused (HTTP " + std::to_string(head.status) + ")";
        return nullptr;
    }
    return ws;
}

bool WebSocket::send_frame(u8 opcode, ByteSpan payload) {
    Bytes f;
    f.push_back(u8(0x80 | opcode));
    const size_t n = payload.size();
    if (n < 126) {
        f.push_back(u8(0x80 | n));
    } else if (n < 65536) {
        f.push_back(0x80 | 126);
        f.push_back(u8(n >> 8));
        f.push_back(u8(n));
    } else {
        f.push_back(0x80 | 127);
        for (int i = 7; i >= 0; --i) f.push_back(u8(u64(n) >> (8 * i)));
    }
    static thread_local std::mt19937 mix([] {
        const Bytes seed = random_bytes(4);
        return u32(seed[0]) | u32(seed[1]) << 8 | u32(seed[2]) << 16 | u32(seed[3]) << 24;
    }());
    const u32 m = mix();
    const u8 mask[4] = {u8(m), u8(m >> 8), u8(m >> 16), u8(m >> 24)};
    f.insert(f.end(), mask, mask + 4);
    for (size_t i = 0; i < n; ++i) f.push_back(payload[i] ^ mask[i & 3]);
    return conn_->write(f);
}

bool WebSocket::send_binary(ByteSpan message) { return send_frame(2, message); }

int WebSocket::receive(Bytes& message, int timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        // A whole frame in what came?
        if (in_.size() >= 2) {
            const u8 opcode = in_[0] & 0x0f;
            const bool fin = in_[0] & 0x80;
            const bool masked = in_[1] & 0x80;
            u64 n = in_[1] & 0x7f;
            size_t at = 2;
            bool whole = true;
            if (n == 126) {
                if (in_.size() < 4) whole = false;
                else n = u64(in_[2]) << 8 | in_[3], at = 4;
            } else if (n == 127) {
                if (in_.size() < 10) whole = false;
                else {
                    n = 0;
                    for (int i = 0; i < 8; ++i) n = n << 8 | in_[2 + i];
                    at = 10;
                }
            }
            u8 mask[4] = {};
            if (whole && masked) {
                if (in_.size() < at + 4) whole = false;
                else std::memcpy(mask, in_.data() + at, 4), at += 4;
            }
            if (whole && in_.size() >= at + n) {
                Bytes payload(in_.begin() + long(at), in_.begin() + long(at + n));
                if (masked)
                    for (size_t i = 0; i < payload.size(); ++i) payload[i] ^= mask[i & 3];
                in_.erase(in_.begin(), in_.begin() + long(at + n));
                if (opcode == 8) return -1; // close
                if (opcode == 9) {
                    send_frame(10, payload);
                    continue;
                }
                if (opcode == 10) continue;
                partial_.insert(partial_.end(), payload.begin(), payload.end());
                if (fin) {
                    message = std::move(partial_);
                    partial_.clear();
                    return 1;
                }
                continue;
            }
        }
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (left.count() <= 0) return 0;
        u8 buf[65536];
        const int got = conn_->read(buf, sizeof buf, int(left.count()));
        if (got < 0) return -1;
        in_.insert(in_.end(), buf, buf + got);
    }
}

// --- small helpers ---

std::string base64_encode(ByteSpan data) {
    std::string out(4 * ((data.size() + 2) / 3) + 1, '\0');
    size_t n = 0;
    mbedtls_base64_encode(reinterpret_cast<unsigned char*>(out.data()), out.size(), &n, data.data(), data.size());
    out.resize(n);
    return out;
}

Bytes base64_decode(std::string_view text, bool url) {
    std::string t(text);
    if (url) {
        for (char& c : t) c = c == '-' ? '+' : c == '_' ? '/' : c;
        while (t.size() % 4) t.push_back('=');
    }
    Bytes out(t.size() / 4 * 3 + 3);
    size_t n = 0;
    if (mbedtls_base64_decode(out.data(), out.size(), &n, reinterpret_cast<const unsigned char*>(t.data()), t.size()) != 0)
        return {};
    out.resize(n);
    return out;
}

Bytes random_bytes(size_t n) {
    init_crypto();
    Bytes out(n);
    psa_generate_random(out.data(), n);
    return out;
}

} // namespace openac::steam
