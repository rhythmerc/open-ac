#include "openac/net/session.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

namespace openac::net {

namespace {

using gt3r::Bytes;
using gt3r::ByteSpan;
using gt3r::u8;
using gt3r::net::Channel;
using gt3r::net::LinkId;
using gt3r::net::NetEvent;

enum Msg : u8 { kJoin = 1, kRoster = 2, kRefuse = 3, kState = 4, kLeft = 5 };

void put_str(Bytes& b, const std::string& s) {
    const size_t n = std::min<size_t>(s.size(), 255);
    b.push_back(u8(n));
    b.insert(b.end(), s.begin(), s.begin() + long(n));
}

struct Reader {
    ByteSpan d;
    size_t at = 1; // past the message's type
    bool ok = true;
    u8 u8_() {
        if (at >= d.size()) return ok = false, 0;
        return d[at++];
    }
    std::string str() {
        const size_t n = u8_();
        if (!ok || n > d.size() - at) return ok = false, std::string();
        std::string s(reinterpret_cast<const char*>(d.data() + at), n);
        at += n;
        return s;
    }
};

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

} // namespace

Session::~Session() { close(); }

void Session::close() { node_.close(); }

std::unique_ptr<Session> Session::start(const SessionOptions& o, std::string* error, const std::function<bool()>& cancelled) {
    std::unique_ptr<Session> s(new Session);
    s->host_ = o.host;
    s->me_ = o.me;
    gt3r::net::NodeConfig config = o.node;
    config.magic = kMagic, config.protocol = kProtocol, config.secret = o.secret;
    std::string why;
    if (!s->node_.open(o.host ? o.port : 0, config, &why)) {
        if (error) *error = "couldn't open port " + std::to_string(o.host ? o.port : 0) + ": " + why;
        return nullptr;
    }
    const auto waited = [&, began = std::chrono::steady_clock::now()] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    };
    const auto fail = [&](const std::string& reason) -> std::unique_ptr<Session> {
        if (error) *error = reason;
        s->node_.close();
        return nullptr;
    };
    s->node_.start();
    if (o.host) {
        s->me_.id = 0;
        s->node_.set_accepting(true);
        std::printf("multiplayer: hosting on port %u, waiting for %d more player%s\n", unsigned(s->node_.local_port()), o.players - 1,
                    o.players == 2 ? "" : "s");
        for (const std::string& a : gt3r::net::local_addresses()) std::printf("multiplayer:   this machine: %s\n", a.c_str());
        std::fflush(stdout);
        int next_id = 1;
        std::vector<std::pair<LinkId, double>> refusing; // links told why, closed a moment later
        while (int(s->guests_.size()) < o.players - 1) {
            if (cancelled && cancelled()) return fail("cancelled");
            if (waited() > o.wait_s) return fail("no one joined in time");
            while (auto e = s->node_.next_event()) {
                if (e->kind == NetEvent::Kind::Lost) {
                    const auto it = std::find_if(s->guests_.begin(), s->guests_.end(), [&](auto& g) { return g.first == e->link; });
                    if (it == s->guests_.end()) continue;
                    std::printf("multiplayer: player %d left (%s)\n", it->second, e->reason.c_str());
                    std::erase_if(s->others_, [&](const Player& p) { return p.id == it->second; });
                    s->guests_.erase(it);
                } else if (e->kind == NetEvent::Kind::Message && e->channel == Channel::Reliable && !e->data.empty() && e->data[0] == kJoin) {
                    Reader r{e->data};
                    Player p;
                    p.name = r.str(), p.car = r.str(), p.skin = r.str();
                    const std::string track = r.str(), layout = r.str();
                    if (!r.ok) continue;
                    if (track != o.track || layout != o.layout) {
                        Bytes b{kRefuse};
                        put_str(b, "the host drives " + o.track + (o.layout.empty() ? "" : " (" + o.layout + ")") + ", not " + track +
                                       (layout.empty() ? "" : " (" + layout + ")"));
                        s->node_.send(e->link, Channel::Reliable, b);
                        refusing.push_back({e->link, waited()});
                        std::printf("multiplayer: %s refused: on %s, not this track\n", p.name.c_str(), track.c_str());
                        continue;
                    }
                    p.id = next_id++;
                    s->guests_.push_back({e->link, p.id});
                    s->others_.push_back(p);
                    std::printf("multiplayer: %s joined as player %d in %s\n", p.name.c_str(), p.id, p.car.c_str());
                }
            }
            for (auto& [link, at] : refusing)
                if (waited() - at > 1) s->node_.disconnect(link), at = 1e300;
            std::fflush(stdout);
            sleep_ms(2);
        }
        // The roster to each guest, with its own number.
        for (const auto& [link, id] : s->guests_) {
            Bytes b{kRoster, u8(id), u8(s->others_.size() + 1)};
            auto add = [&](const Player& p) {
                b.push_back(u8(p.id));
                put_str(b, p.name), put_str(b, p.car), put_str(b, p.skin);
            };
            add(s->me_);
            for (const Player& p : s->others_) add(p);
            s->node_.send(link, Channel::Reliable, b);
        }
        std::printf("multiplayer: %zu player%s with us; driving\n", s->others_.size(), s->others_.size() == 1 ? "" : "s");
        return s;
    }

    gt3r::net::Address to;
    if (!gt3r::net::resolve(o.address, kDefaultPort, to, &why)) return fail(o.address + ": " + why);
    s->host_link_ = s->node_.connect({to});
    s->node_.sync_clock_to(s->host_link_);
    std::printf("multiplayer: joining %s\n", to.to_string().c_str());
    std::fflush(stdout);
    bool rostered = false;
    while (!rostered || !s->node_.clock_locked()) {
        if (cancelled && cancelled()) return fail("cancelled");
        if (waited() > o.wait_s) return fail("the host didn't answer in time");
        while (auto e = s->node_.next_event()) {
            if (e->kind == NetEvent::Kind::Connected) {
                Bytes b{kJoin};
                put_str(b, o.me.name), put_str(b, o.me.car), put_str(b, o.me.skin), put_str(b, o.track), put_str(b, o.layout);
                s->node_.send(e->link, Channel::Reliable, b);
                std::printf("multiplayer: linked to the host; waiting for the other players\n");
            } else if (e->kind == NetEvent::Kind::Lost) {
                return fail("the host " + std::string(e->reason == "couldn't connect" ? "couldn't be reached" : "left (" + e->reason + ")"));
            } else if (e->kind == NetEvent::Kind::Refused) {
                return fail("the host runs another open-ac (protocol " + std::to_string(e->protocol) + ", ours " +
                            std::to_string(kProtocol) + ")");
            } else if (e->kind == NetEvent::Kind::Message && !e->data.empty() && e->data[0] == kRefuse) {
                Reader r{e->data};
                return fail("refused: " + r.str());
            } else if (e->kind == NetEvent::Kind::Message && !e->data.empty() && e->data[0] == kRoster) {
                Reader r{e->data};
                s->me_.id = r.u8_();
                for (int n = r.u8_(); n > 0 && r.ok; --n) {
                    Player p;
                    p.id = r.u8_();
                    p.name = r.str(), p.car = r.str(), p.skin = r.str();
                    if (r.ok && p.id != s->me_.id) s->others_.push_back(p);
                }
                rostered = r.ok;
            }
        }
        std::fflush(stdout);
        sleep_ms(2);
    }
    std::printf("multiplayer: player %d of %zu; driving\n", s->me_.id, s->others_.size() + 1);
    return s;
}

void Session::send_state(const CarSnapshot& snap) {
    Bytes b{kState, u8(me_.id)};
    const Bytes p = pack(snap);
    b.insert(b.end(), p.begin(), p.end());
    if (host_)
        for (const auto& [link, id] : guests_) node_.send(link, Channel::Unreliable, b);
    else if (host_link_)
        node_.send(host_link_, Channel::Unreliable, b);
}

void Session::poll(const std::function<void(int, const CarSnapshot&)>& state, const std::function<void(int)>& left) {
    while (auto e = node_.next_event()) {
        if (e->kind == NetEvent::Kind::Lost) {
            if (!host_) {
                if (e->link == host_link_) over_ = true, over_reason_ = "the host left (" + e->reason + ")";
                continue;
            }
            const auto it = std::find_if(guests_.begin(), guests_.end(), [&](auto& g) { return g.first == e->link; });
            if (it == guests_.end()) continue;
            const int id = it->second;
            guests_.erase(it);
            std::erase_if(others_, [&](const Player& p) { return p.id == id; });
            for (const auto& [link, other] : guests_) node_.send(link, Channel::Reliable, Bytes{kLeft, u8(id)});
            if (left) left(id);
            continue;
        }
        if (e->kind == NetEvent::Kind::Connected && host_) { // past the start: not now (joining later is to come)
            Bytes b{kRefuse};
            put_str(b, "the session has started");
            node_.send(e->link, Channel::Reliable, b);
            continue;
        }
        if (e->kind != NetEvent::Kind::Message || e->data.empty()) continue;
        if (e->data[0] == kState && e->data.size() == 2 + kSnapshotBytes) {
            const int id = e->data[1];
            if (host_) { // only a guest's own car, passed on to the others
                const auto from = std::find_if(guests_.begin(), guests_.end(), [&](auto& g) { return g.first == e->link; });
                if (from == guests_.end() || from->second != id) continue;
                for (const auto& [link, other] : guests_)
                    if (link != e->link) node_.send(link, Channel::Unreliable, e->data);
            }
            if (id == me_.id) continue;
            if (const auto snap = unpack({e->data.data() + 2, kSnapshotBytes}); snap && state) state(id, *snap);
        } else if (e->data[0] == kLeft && e->data.size() == 2 && !host_) {
            const int id = e->data[1];
            std::erase_if(others_, [&](const Player& p) { return p.id == id; });
            if (left) left(id);
        }
    }
}

std::optional<gt3r::net::LinkInfo> Session::link(int id) const {
    if (!host_) return node_.info(host_link_);
    for (const auto& [link, other] : guests_)
        if (other == id) return node_.info(link);
    return std::nullopt;
}

} // namespace openac::net
