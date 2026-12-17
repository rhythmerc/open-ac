#pragma once
// Connections for Steam (docs/STEAM.md): TCP, TLS over it (Mbed TLS, the system's certificate authorities), HTTP/1.1
// GETs on a kept-alive connection, and a WebSocket client. Each object is for one thread at a time.

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openac/base/types.h"

namespace openac::steam {

class Connection {
public:
    // To host:port, over TLS when `tls` (the host's certificate checked). Null, with `error` set, when it fails.
    static std::unique_ptr<Connection> open(const std::string& host, int port, bool tls, std::string& error);
    ~Connection();

    bool write(ByteSpan data);
    // Up to `size` bytes into `out`: how many, 0 when nothing came within `timeout_ms`, -1 when closed or failed.
    int read(u8* out, size_t size, int timeout_ms);

private:
    Connection();
    struct State;
    std::unique_ptr<State> s_;
};

struct HttpResponse {
    int status = 0; // 0: no answer (`error` says why)
    Bytes body;
    std::string error;
};

// Requests to one host on one connection, opened again when the server closed it.
class HttpClient {
public:
    HttpClient(std::string host, int port, bool tls) : host_(std::move(host)), port_(port), tls_(tls) {}
    HttpResponse get(const std::string& path, int timeout_ms = 30000) { return request("GET", path, {}, {}, timeout_ms); }
    // Any method; `headers` as "Name: value" lines without their CRLF; `body` sent with its Content-Length (and
    // `content_type`, when there is a body).
    HttpResponse request(const std::string& method, const std::string& path, const std::vector<std::string>& headers,
                         std::string_view body, int timeout_ms = 30000, const std::string& content_type = "application/json");

private:
    HttpResponse request_once(const std::string& method, const std::string& path, const std::vector<std::string>& headers,
                              std::string_view body, int timeout_ms, const std::string& content_type);
    bool read_more(int timeout_ms);
    std::string host_;
    int port_;
    bool tls_;
    std::unique_ptr<Connection> conn_;
    Bytes pending_; // read past the last response
};

// A GET of a whole URL (http:// or https://), on a connection of its own.
HttpResponse http_get(const std::string& url, int timeout_ms = 30000);

// A GET of a whole URL whose body is handed on as it comes rather than kept: a large file. Redirects are followed (at
// most 5; `headers` sent to each). `head` is told the final answer's status and its body's length (0: not said) before
// any of its body; `body` each piece of it. Either returning false stops it (the response's error "stopped"). The
// response has the status and no body; status 0 with `error` when no whole answer came.
using StreamHead = std::function<bool(int status, u64 length)>;
using StreamBody = std::function<bool(ByteSpan piece)>;
HttpResponse http_get_streamed(const std::string& url, const std::vector<std::string>& headers, const StreamHead& head,
                               const StreamBody& body, int timeout_ms = 30000);

class WebSocket {
public:
    // wss://host:port/path. Null, with `error` set, when it fails.
    static std::unique_ptr<WebSocket> open(const std::string& host, int port, const std::string& path, std::string& error);

    bool send_binary(ByteSpan message);
    // The next whole message: 1 with it in `message`, 0 when none came within `timeout_ms`, -1 when closed or failed.
    // Pings are answered here.
    int receive(Bytes& message, int timeout_ms);

private:
    bool send_frame(u8 opcode, ByteSpan payload);
    std::unique_ptr<Connection> conn_;
    Bytes in_;       // received, not yet a whole frame
    Bytes partial_;  // a fragmented message so far
};

// Base64 (RFC 4648), standard alphabet; `url` for the URL-safe one without padding (JWTs).
std::string base64_encode(ByteSpan data);
Bytes base64_decode(std::string_view text, bool url = false);

// Random bytes from the system's entropy.
Bytes random_bytes(size_t n);

} // namespace openac::steam
