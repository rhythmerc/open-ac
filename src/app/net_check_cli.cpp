#include "net_check_cli.h"

#include "net/node.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>

namespace openac::app {

namespace {

using namespace gt3r;

constexpr u32 kMagic = 0x4E43414F; // "OACN"
constexpr u16 kProtocol = 1;
constexpr u8 kState = 1, kNumbered = 2;
constexpr size_t kStateBytes = 70;

struct Received {
    int states = 0;
    double age_sum = 0, age_min = 1e9, age_max = -1e9;
    u32 next_numbered = 0;
    int numbered = 0;
    bool out_of_order = false;
};

void put32(Bytes& b, u32 v) {
    for (int i = 0; i < 4; ++i) b.push_back(u8(v >> (8 * i)));
}
void put_f64(Bytes& b, double v) {
    u64 u;
    std::memcpy(&u, &v, 8);
    for (int i = 0; i < 8; ++i) b.push_back(u8(u >> (8 * i)));
}

int usage() {
    std::fprintf(stderr, "usage: open-ac --net-check host [--port <n>] | connect <address[:port]>  [--seconds <s>] "
                         "[--secret <text>] [--loss <0..1>] [--latency <ms>] [--jitter <ms>]\n");
    return 2;
}

} // namespace

int net_check_cli(int argc, char** argv) {
    if (argc < 3) return usage();
    std::string mode = argv[2], address;
    int i = 3;
    if (mode == "connect") {
        if (argc < 4) return usage();
        address = argv[3];
        i = 4;
    } else if (mode != "host") {
        return usage();
    }
    net::NodeConfig config;
    config.magic = kMagic;
    config.protocol = kProtocol;
    config.secret = "net-check";
    u16 port = mode == "host" ? net::kDefaultPort : 0;
    double seconds = mode == "host" ? 0 : 10;
    for (; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        const char* v = next();
        if (!v) return usage();
        if (a == "--port") port = u16(std::atoi(v));
        else if (a == "--seconds") seconds = std::atof(v);
        else if (a == "--secret") config.secret = v;
        else if (a == "--loss") config.sim_loss = std::atof(v);
        else if (a == "--latency") config.sim_latency_ms = std::atof(v);
        else if (a == "--jitter") config.sim_jitter_ms = std::atof(v);
        else return usage();
    }

    net::Node node;
    std::string error;
    if (!node.open(port, config, &error)) {
        std::fprintf(stderr, "net-check: couldn't open port %u: %s\n", unsigned(port), error.c_str());
        return 1;
    }
    net::LinkId host_link = 0;
    if (mode == "host") {
        node.set_accepting(true);
        std::printf("net-check: hosting on port %u; join with --net-check connect <this machine>:%u\n",
                    unsigned(node.local_port()), unsigned(node.local_port()));
        for (const std::string& a : net::local_addresses()) std::printf("net-check:   this machine: %s\n", a.c_str());
    } else {
        net::Address to;
        if (!net::resolve(address, net::kDefaultPort, to, &error)) {
            std::fprintf(stderr, "net-check: %s: %s\n", address.c_str(), error.c_str());
            return 1;
        }
        host_link = node.connect({to});
        node.sync_clock_to(host_link);
        std::printf("net-check: connecting to %s\n", to.to_string().c_str());
    }
    std::fflush(stdout);
    node.start();

    std::map<net::LinkId, Received> got;
    std::map<net::LinkId, u32> numbered_sent;
    bool connected = false, lost = false, refused = false;
    u32 states_sent = 0;
    using clock = std::chrono::steady_clock;
    auto began = clock::now();
    auto next_state = began, next_numbered = began, next_report = began + std::chrono::seconds(2);
    for (;;) {
        auto now = clock::now();
        double elapsed = std::chrono::duration<double>(now - began).count();
        if (seconds > 0 && elapsed >= seconds) break;
        if (mode == "connect" && (lost || refused)) break;
        while (auto e = node.next_event()) {
            switch (e->kind) {
            case net::NetEvent::Kind::Connected:
                connected = true;
                got[e->link];
                std::printf("net-check: linked to %s\n", node.info(e->link)->address.to_string().c_str());
                break;
            case net::NetEvent::Kind::Lost:
                std::printf("net-check: link lost (%s)\n", e->reason.c_str());
                got.erase(e->link);
                numbered_sent.erase(e->link);
                if (e->link == host_link) lost = true;
                break;
            case net::NetEvent::Kind::Refused:
                std::printf("net-check: refused: the host speaks protocol %u, we %u\n", unsigned(e->protocol),
                            unsigned(kProtocol));
                refused = true;
                break;
            case net::NetEvent::Kind::Message: {
                Received& r = got[e->link];
                if (e->data.empty()) break;
                if (e->data[0] == kState && e->data.size() == kStateBytes) {
                    double stamp;
                    std::memcpy(&stamp, e->data.data() + 1, 8);
                    double age = node.session_ms() - stamp;
                    ++r.states;
                    r.age_sum += age;
                    r.age_min = std::min(r.age_min, age);
                    r.age_max = std::max(r.age_max, age);
                } else if (e->data[0] == kNumbered && e->data.size() == 5) {
                    u32 n = rd32(e->data, 1);
                    if (n != r.next_numbered) r.out_of_order = true;
                    r.next_numbered = n + 1;
                    ++r.numbered;
                }
                break;
            }
            }
        }
        bool clock_ok = node.clock_locked();
        if (now >= next_state) {
            next_state += std::chrono::microseconds(33333);
            if (clock_ok) {
                Bytes b;
                b.push_back(kState);
                put_f64(b, node.session_ms());
                put32(b, states_sent++);
                b.resize(kStateBytes, 0);
                for (auto& [link, r] : got) node.send(link, net::Channel::Unreliable, b);
            }
        }
        if (now >= next_numbered) {
            next_numbered += std::chrono::milliseconds(200);
            for (auto& [link, r] : got) {
                Bytes b{kNumbered};
                put32(b, numbered_sent[link]++);
                node.send(link, net::Channel::Reliable, b);
            }
        }
        if (now >= next_report) {
            next_report += std::chrono::seconds(2);
            if (got.empty()) std::printf("net-check: %.0f s, no links\n", elapsed);
            for (auto& [link, r] : got) {
                auto info = node.info(link);
                if (!info) continue;
                std::printf("net-check: %.0f s, %s: rtt %.1f ms (least %.1f), loss %.1f%%, session %.1f ms%s; "
                            "states %d (age %.1f ms, %.1f to %.1f), reliable %d %s; %.1f KB/s out, %.1f in\n",
                            elapsed, info->address.to_string().c_str(), info->rtt_ms, info->rtt_min_ms,
                            info->loss * 100, node.session_ms(), clock_ok ? "" : " (clock not locked)", r.states,
                            r.states ? r.age_sum / r.states : 0.0, r.states ? r.age_min : 0.0,
                            r.states ? r.age_max : 0.0, r.numbered, r.out_of_order ? "OUT OF ORDER" : "in order",
                            info->bytes_sent / 1024.0 / std::max(1.0, elapsed),
                            info->bytes_received / 1024.0 / std::max(1.0, elapsed));
                r.states = 0;
                r.age_sum = 0, r.age_min = 1e9, r.age_max = -1e9;
            }
            std::fflush(stdout);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    bool in_order = true;
    for (auto& [link, r] : got) in_order = in_order && !r.out_of_order && r.numbered > 0;
    node.close();
    if (mode == "host") return 0;
    bool ok = connected && !lost && !refused && in_order;
    std::printf("net-check: %s\n", ok ? "the link held; every reliable message came in order" : "FAILED");
    return ok ? 0 : 1;
}

} // namespace openac::app
