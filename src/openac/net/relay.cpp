#include "openac/net/relay.h"

#include <chrono>
#include <cstring>
#include <vector>

namespace openac::net {

namespace {
constexpr char kMagic[4] = {'X', 'N', 'R', 'L'};
constexpr gt3r::u8 kKeep = 255;
constexpr gt3r::u8 kChanged = 254; // from the service: our lobby changed
} // namespace

std::unique_ptr<Relay> Relay::start(const gt3r::net::Address& relay, const std::string& ticket, gt3r::u16 node_port, std::string* error) {
    if (ticket.size() != 32) {
        if (error) *error = "no relay ticket";
        return nullptr;
    }
    std::unique_ptr<Relay> r(new Relay);
    for (size_t i = 0; i < 16; ++i) r->ticket_[i] = gt3r::u8(std::stoi(ticket.substr(i * 2, 2), nullptr, 16));
    r->relay_ = relay;
    gt3r::net::resolve("127.0.0.1", node_port, r->node_);
    if (!r->socket_.open_for(relay, error)) return nullptr;
    r->thread_ = std::thread([p = r.get()] { p->loop(); });
    return r;
}

Relay::~Relay() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

Relay::Seat& Relay::seat_locked(int seat) {
    Seat& s = seats_[seat];
    if (!s.socket) {
        s.socket = std::make_unique<gt3r::net::UdpSocket>();
        if (s.socket->open_for(node_)) gt3r::net::resolve("127.0.0.1", s.socket->local_port(), s.address);
    }
    return s;
}

gt3r::net::Address Relay::seat(int seat) {
    std::lock_guard lock(mu_);
    return seat_locked(seat).address;
}

bool Relay::relayed(const gt3r::net::Address& a, int* seat) const {
    std::lock_guard lock(mu_);
    for (const auto& [k, s] : seats_)
        if (s.address.valid() && s.address.port() == a.port()) {
            gt3r::u8 x[16], y[16];
            s.address.ip16(x), a.ip16(y);
            if (std::memcmp(x, y, 16) == 0) {
                if (seat) *seat = k;
                return true;
            }
        }
    return false;
}

void Relay::loop() {
    std::vector<gt3r::u8> buf(2048), out;
    double next_keep = 0;
    const auto wrapped = [&](gt3r::u8 to, const gt3r::u8* data, size_t n) {
        out.assign(kMagic, kMagic + 4);
        out.insert(out.end(), ticket_, ticket_ + 16);
        out.push_back(to);
        out.insert(out.end(), data, data + n);
        return gt3r::ByteSpan(out.data(), out.size());
    };
    while (!stop_) {
        const double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (t >= next_keep) next_keep = t + kKeepMs, socket_.send_to(relay_, wrapped(kKeep, nullptr, 0));
        // From the relay: to the node, from the seat's port.
        gt3r::net::Address from;
        while (size_t n = socket_.recv_from(from, buf.data(), buf.size())) {
            if (n < 5 || std::memcmp(buf.data(), kMagic, 4) != 0 || from != relay_) continue;
            if (buf[4] == kChanged) {
                changed_ = true;
                continue;
            }
            std::lock_guard lock(mu_);
            Seat& s = seat_locked(buf[4]);
            if (s.socket && s.socket->is_open()) s.socket->send_to(node_, gt3r::ByteSpan(buf.data() + 5, n - 5)), ++received_;
        }
        // From the node, at a seat's port: to the relay, for that seat.
        {
            std::lock_guard lock(mu_);
            for (auto& [k, s] : seats_) {
                if (!s.socket || !s.socket->is_open()) continue;
                while (size_t n = s.socket->recv_from(from, buf.data(), buf.size())) {
                    if (from.port() != node_.port()) continue; // (only our node's)
                    socket_.send_to(relay_, wrapped(gt3r::u8(k), buf.data(), n)), ++sent_;
                }
            }
        }
        socket_.wait_readable(1);
    }
}

} // namespace openac::net
