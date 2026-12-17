#include "openac/net/session.h"

#include "openac/net/lobby.h"
#include "openac/net/relay.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <set>

namespace openac::net {

namespace {

using gt3r::Bytes;
using gt3r::ByteSpan;
using gt3r::u8;
using gt3r::net::Address;
using gt3r::net::Channel;
using gt3r::net::LinkId;
using gt3r::net::NetEvent;

enum Msg : u8 { kJoin = 1, kRoster = 2, kRefuse = 3, kState = 4, kLeft = 5, kJoined = 6, kGame = 7 };

void put_str(Bytes& b, const std::string& s) {
    const size_t n = std::min<size_t>(s.size(), 255);
    b.push_back(u8(n));
    b.insert(b.end(), s.begin(), s.begin() + long(n));
}

void put_player(Bytes& b, const Player& p) {
    b.push_back(u8(p.id));
    put_str(b, p.name), put_str(b, p.car), put_str(b, p.skin);
}

struct Reader {
    ByteSpan d;
    size_t at = 1; // past the message's type
    bool ok = true;
    bool more() const { return at < d.size(); }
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

std::vector<Address> addresses(const std::vector<std::string>& texts) {
    std::vector<Address> out;
    for (const std::string& t : texts)
        if (Address a; gt3r::net::resolve(t, 0, a)) out.push_back(a);
    return out;
}

// The session's secret through a lobby: its code, which only its members know.
std::string lobby_secret(const std::string& code) { return "open-ac lobby " + code; }

} // namespace

std::vector<std::string> lobby_candidates(gt3r::net::Node& node, const std::string& stun_host, int stun_port, double wait_ms) {
    std::vector<std::string> out;
    if (Address stun; gt3r::net::resolve(stun_host, gt3r::u16(stun_port), stun)) {
        node.ask_public_address(stun, wait_ms);
        for (double t = 0; t < wait_ms && !node.public_address(); t += 10) sleep_ms(10);
        if (const auto a = node.public_address()) out.push_back(a->to_string());
    }
    const std::string port = std::to_string(node.local_port());
    for (const std::string& ip : gt3r::net::local_addresses()) {
        if (out.size() >= 4) break;
        if (ip.find('.') == std::string::npos || ip.rfind("127.", 0) == 0) continue; // (IPv4 off loopback)
        const std::string a = ip + ":" + port;
        if (std::find(out.begin(), out.end(), a) == out.end()) out.push_back(a);
    }
    if (out.empty()) out.push_back("127.0.0.1:" + port); // (the service wants one; good for a lobby on one machine)
    return out;
}

Session::~Session() { close(); }

void Session::close() {
    if (lobby_thread_.joinable()) lobby_stop_ = true, lobby_thread_.join();
    relay_.reset();
    if (lobby_ && !lobby_id_.empty()) {
        lobby_->set_timeout(3000); // (never long on the way out)
        if (options_.back_to_lobby) { // (back to the launchers' lobby: open again, nobody dropped; a guest's seat kept)
            PlayerStatus back = options_.status;
            back.where = "lobby";
            if (host_) lobby_->heartbeat(lobby_id_, std::nullopt, false, nullptr, nullptr, &back);
        } else if (host_) lobby_->close(lobby_id_);
        else lobby_->leave(lobby_id_);
        lobby_id_.clear();
    }
    node_.close();
}

void Session::set_roster() {
    std::lock_guard lock(roster_mu_);
    roster_.clear();
    for (const Guest& g : guests_)
        if (!g.key.empty()) roster_.push_back(g.key), expected_.erase(g.key);
}

void Session::start_relay(const std::string& ticket) {
    Address relay;
    std::string why;
    if (ticket.empty() || !lobby_ || !gt3r::net::resolve(lobby_->host_name(), kLobbyStunPort, relay, &why)) return;
    relay_ = Relay::start(relay, ticket, node_.local_port(), &why);
    if (!relay_) std::printf("multiplayer: no relay (%s)\n", why.c_str());
}

bool Session::beat(bool playing, std::string* why) {
    std::vector<std::string> roster; // (set_roster() on the thread that changes the guests)
    {
        std::lock_guard lock(roster_mu_);
        roster = roster_;
        const auto now = std::chrono::steady_clock::now(); // (and those still coming from the launcher's lobby)
        std::erase_if(expected_, [&](auto& e) { return now > e.second; });
        for (const auto& [key, until] : expected_) roster.push_back(key);
    }
    LobbyResult r;
    PlayerStatus status = options_.status;
    status.where = "driving";
    const auto beat = lobby_->heartbeat(lobby_id_, roster, playing, &r, nullptr, &status);
    const auto members = beat ? std::optional(beat->members) : std::nullopt;
    if (!members && (r.reason == "closed" || r.reason == "not_found")) {
        if (why) *why = "the lobby closed: " + r.error;
        return false;
    }
    for (const LobbyMember& m : members ? *members : std::vector<LobbyMember>{}) {
        std::string seen = m.key; // (a member again with new addresses: punched again)
        for (const std::string& c : m.candidates) seen += "|" + c;
        if (punched_.insert(seen).second) {
            node_.punch(addresses(m.candidates));
            if (punched_.insert(m.key).second) { // (once a player: its addresses may come anew, from its drive)
                std::printf("multiplayer: %s#%s is in the lobby; linking\n", m.name.c_str(), m.tag.c_str());
                std::fflush(stdout);
            }
        }
    }
    return true;
}

void Session::keep_lobby() {
    // During the drive: a heartbeat each 10 s, "playing" (a race's lobby refuses joins then, free roam's not), and at once
    // when the service says someone joined (an open session's), with the guests still linked.
    const bool open = options_.open;
    while (!lobby_stop_) {
        beat(true);
        for (int i = 0; i < 1000 && !lobby_stop_; ++i) {
            if (open && relay_ && relay_->take_changed()) break;
            sleep_ms(10);
        }
    }
}

std::optional<Player> Session::let_in(LinkId link, ByteSpan message) {
    Reader r{message};
    Player p;
    p.name = r.str(), p.car = r.str(), p.skin = r.str();
    const std::string track = r.str(), layout = r.str();
    const std::string key = r.more() ? r.str() : std::string();
    if (!r.ok) return std::nullopt;
    const auto refuse = [&](const std::string& why, const char* log) {
        Bytes b{kRefuse};
        put_str(b, why);
        node_.send(link, Channel::Reliable, b);
        refusing_.push_back({link, std::chrono::steady_clock::now()});
        std::printf("multiplayer: %s refused: %s\n", p.name.c_str(), log);
        return std::nullopt;
    };
    const SessionOptions& o = options_;
    if (track != o.track || layout != o.layout)
        return refuse("the host drives " + o.track + (o.layout.empty() ? "" : " (" + o.layout + ")") + ", not " + track +
                          (layout.empty() ? "" : " (" + layout + ")"),
                      ("on " + track + ", not this track").c_str());
    if (int(guests_.size()) >= o.players - 1) return refuse("the session is full", "the session is full");
    if (next_id_ > 255) return refuse("the session has had too many players", "out of numbers");
    p.id = next_id_++;
    guests_.push_back({link, p.id, key});
    others_.push_back(p);
    const auto info = node_.info(link);
    const bool relayed = relay_ && info && relay_->relayed(info->address);
    std::printf("multiplayer: %s joined as player %d in %s%s\n", p.name.c_str(), p.id, p.car.c_str(), relayed ? " (through the relay)" : "");
    if (o.open) {
        // The roster to it (all of us, its own number), it to the others.
        Bytes b{kRoster, u8(p.id), u8(others_.size() + 1)};
        put_player(b, me_);
        for (const Player& q : others_) put_player(b, q);
        node_.send(link, Channel::Reliable, b);
        Bytes j{kJoined};
        put_player(j, p);
        for (const Guest& g : guests_)
            if (g.link != link) node_.send(g.link, Channel::Reliable, j);
        set_roster();
    }
    return p;
}

void Session::close_refused() {
    const auto now = std::chrono::steady_clock::now();
    for (auto& [link, at] : refusing_)
        if (link && now - at > std::chrono::seconds(1)) node_.disconnect(link), link = 0;
    std::erase_if(refusing_, [](auto& r) { return r.first == 0; });
}

std::unique_ptr<Session> Session::start(const SessionOptions& o, std::string* error, const std::function<bool()>& cancelled) {
    std::unique_ptr<Session> s(new Session);
    s->options_ = o;
    s->host_ = o.host;
    s->me_ = o.me;
    const bool lobby = !o.lobby_url.empty();
    gt3r::net::NodeConfig config = o.node;
    config.magic = kMagic, config.protocol = kProtocol, config.secret = lobby ? "open-ac lobby" : o.secret;
    std::string why;
    const gt3r::u16 port = o.host ? o.port : 0;
    if (!s->node_.open(port, config, &why)) {
        if (error) *error = "couldn't open port " + std::to_string(port) + ": " + why;
        return nullptr;
    }
    const auto waited = [&, began = std::chrono::steady_clock::now()] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    };
    const auto fail = [&](const std::string& reason) -> std::unique_ptr<Session> {
        if (error) *error = reason;
        s->close();
        return nullptr;
    };
    s->node_.start();
    // Through the lobby service: signed in with the install's key, our addresses found.
    std::vector<std::string> candidates;
    if (lobby) {
        Identity id = make_identity();
        if (!o.identity_file.empty()) {
            const auto kept = load_identity(o.identity_file, &why);
            if (!kept) return fail(why);
            id = *kept;
        }
        s->lobby_ = std::make_unique<LobbyClient>(o.lobby_url, id);
        if (LobbyResult r = s->lobby_->sign_in(); !r.ok) return fail(r.error);
        candidates = lobby_candidates(s->node_, s->lobby_->host_name(), kLobbyStunPort);
        std::string listed;
        for (const std::string& c : candidates) listed += (listed.empty() ? "" : ", ") + c;
        std::printf("multiplayer: signed in to %s as %s#%s; reachable at %s\n", s->lobby_->host_name().c_str(), o.me.name.c_str(),
                    s->lobby_->tag().c_str(), listed.c_str());
    }

    if (o.host) {
        s->me_.id = 0;
        s->node_.set_accepting(true);
        int players = o.players;
        if (lobby && !o.lobby_id.empty()) {
            // The launcher's lobby, started: ours from now on, with our addresses; its members expected.
            LobbyResult r;
            // (no roster: nobody dropped, whenever they joined; ours from the next beat)
            const auto took = s->lobby_->heartbeat(o.lobby_id, std::nullopt, true, &r, &candidates);
            if (!took) return fail(r.error);
            s->lobby_id_ = o.lobby_id, s->code_ = o.code;
            s->node_.set_secret(lobby_secret(s->code_));
            s->start_relay(took->relay);
            {
                std::lock_guard lock(s->roster_mu_);
                for (const LobbyMember& m : took->members)
                    s->expected_[m.key] = std::chrono::steady_clock::now() + std::chrono::seconds(180);
            }
            if (!o.open) players = int(took->members.size()) + 1, s->options_.players = players; // (a race: those who are in)
            std::printf("multiplayer: lobby %s taken over, %zu player%s coming\n", s->code_.c_str(), took->members.size(),
                        took->members.size() == 1 ? "" : "s");
            if (o.on_code) o.on_code(s->code_);
        } else if (lobby) {
            LobbyResult r;
            LobbySettings settings;
            settings.seats = o.players, settings.mode = o.open ? "free_roam" : "race", settings.track = o.track, settings.layout = o.layout;
            const auto hosted = s->lobby_->host(o.me.name, settings, candidates, &r);
            if (!hosted) return fail(r.error);
            s->lobby_id_ = hosted->id, s->code_ = hosted->code;
            s->node_.set_secret(lobby_secret(s->code_));
            s->start_relay(hosted->relay); // (a guest who can't reach us comes through it: nothing more to do here)
            if (o.open)
                std::printf("multiplayer: lobby %s open: up to %d more join with --join %s\n", s->code_.c_str(), o.players - 1,
                            s->code_.c_str());
            else
                std::printf("multiplayer: lobby %s open, waiting for %d more player%s (they join with --join %s)\n", s->code_.c_str(),
                            o.players - 1, o.players == 2 ? "" : "s", s->code_.c_str());
            if (o.on_code) o.on_code(s->code_);
        } else {
            std::printf("multiplayer: hosting on port %u, %s %d more player%s\n", unsigned(s->node_.local_port()),
                        o.open ? "open to" : "waiting for", o.players - 1, o.players == 2 ? "" : "s");
            for (const std::string& a : gt3r::net::local_addresses()) std::printf("multiplayer:   this machine: %s\n", a.c_str());
        }
        std::fflush(stdout);
        if (o.open) { // driving at once: they join while we drive (poll())
            if (lobby) s->lobby_thread_ = std::thread([p = s.get()] { p->keep_lobby(); });
            return s;
        }
        double next_beat = 0;
        while (int(s->guests_.size()) < players - 1) {
            if (cancelled && cancelled()) return fail("cancelled");
            if (o.start_after_s > 0 && waited() > o.start_after_s && !s->guests_.empty()) {
                std::printf("multiplayer: %zu of %d came; driving with them\n", s->guests_.size(), players - 1);
                break;
            }
            if (waited() > o.wait_s) return fail("no one joined in time");
            // The lobby: alive, and our NAT opened towards each member who joined. The service tells us at once when
            // someone joins, through our place at its relay; the beat every 10 s keeps the lobby open and brings a change
            // whose word was lost. (A service without the relay: every 2 s.)
            const bool changed = s->relay_ && s->relay_->take_changed();
            if (lobby && (waited() >= next_beat || changed)) {
                next_beat = waited() + (s->relay_ ? 10 : 2);
                s->set_roster();
                if (std::string why_not; !s->beat(!o.lobby_id.empty(), &why_not)) return fail(why_not);
            }
            while (auto e = s->node_.next_event()) {
                if (e->kind == NetEvent::Kind::Lost) {
                    const auto it = std::find_if(s->guests_.begin(), s->guests_.end(), [&](auto& g) { return g.link == e->link; });
                    if (it == s->guests_.end()) continue;
                    std::printf("multiplayer: player %d left (%s)\n", it->id, e->reason.c_str());
                    std::erase_if(s->others_, [&](const Player& p) { return p.id == it->id; });
                    s->guests_.erase(it);
                } else if (e->kind == NetEvent::Kind::Message && e->channel == Channel::Reliable && !e->data.empty() && e->data[0] == kJoin) {
                    s->let_in(e->link, e->data);
                }
            }
            s->close_refused();
            std::fflush(stdout);
            sleep_ms(2);
        }
        // The roster to each guest, with its own number.
        for (const Guest& g : s->guests_) {
            Bytes b{kRoster, u8(g.id), u8(s->others_.size() + 1)};
            put_player(b, s->me_);
            for (const Player& p : s->others_) put_player(b, p);
            s->node_.send(g.link, Channel::Reliable, b);
        }
        if (lobby) {
            s->set_roster();
            s->lobby_thread_ = std::thread([p = s.get()] { p->keep_lobby(); });
        }
        std::printf("multiplayer: %zu player%s with us; driving\n", s->others_.size(), s->others_.size() == 1 ? "" : "s");
        return s;
    }

    std::vector<Address> to;
    std::vector<std::string> host_candidates; // as the lobby gave them last
    if (lobby) {
        LobbyResult r;
        const auto joined = s->lobby_->join(o.code, o.me.name, candidates, &r);
        if (!joined) return fail(r.error);
        s->lobby_id_ = joined->id, s->code_ = joined->code;
        s->node_.set_secret(lobby_secret(s->code_));
        s->start_relay(joined->relay);
        for (const LobbyMember& m : joined->members)
            if (m.seat == 0)
                to = addresses(m.candidates), host_candidates = m.candidates,
                std::printf("multiplayer: in %s's lobby %s\n", m.name.c_str(), s->code_.c_str());
        if (to.empty()) return fail("the lobby's host gave no address");
        if (o.relay_only) {
            if (!s->relay_) return fail("no relay");
            to = {s->relay_->seat(0)};
        }
    } else {
        Address a;
        if (!gt3r::net::resolve(o.address, kDefaultPort, a, &why)) return fail(o.address + ": " + why);
        to.push_back(a);
    }
    s->host_link_ = s->node_.connect(to);
    s->node_.sync_clock_to(s->host_link_);
    std::string listed;
    for (const Address& a : to) listed += (listed.empty() ? "" : ", ") + a.to_string();
    std::printf("multiplayer: linking to the host at %s\n", listed.c_str());
    std::fflush(stdout);
    bool rostered = false, relaying = o.relay_only;
    double next_look = waited() + 3;
    const double linking = waited();
    while (!rostered || !s->node_.clock_locked()) {
        if (cancelled && cancelled()) return fail("cancelled");
        if (waited() > o.wait_s) return fail("the host didn't answer in time");
        // The host's addresses anew (its drive took the launcher's lobby over after we asked): those too, when the service
        // says so, and every 3 s while unanswered (its word may have gone to where we were before).
        if (s->lobby_ && !o.relay_only && ((s->relay_ && s->relay_->take_changed()) || waited() > next_look)) {
            next_look = waited() + 3;
            if (const auto now = s->lobby_->status(s->lobby_id_))
                for (const LobbyMember& m : now->members)
                    if (m.seat == 0 && m.candidates != host_candidates && s->node_.add_candidates(s->host_link_, addresses(m.candidates))) {
                        host_candidates = m.candidates;
                        std::printf("multiplayer: the host's addresses came anew; linking to those too\n");
                    }
        }
        // Unanswered a while (a NAT that won't be punched through): the relay too.
        if (!relaying && s->relay_ && waited() - linking > o.relay_after_s) {
            relaying = true;
            if (s->node_.add_candidates(s->host_link_, {s->relay_->seat(0)}))
                std::printf("multiplayer: the host hasn't answered directly; trying through the lobby service's relay\n");
        }
        while (auto e = s->node_.next_event()) {
            if (e->kind == NetEvent::Kind::Connected) {
                Bytes b{kJoin};
                put_str(b, o.me.name), put_str(b, o.me.car), put_str(b, o.me.skin), put_str(b, o.track), put_str(b, o.layout);
                put_str(b, s->lobby_ ? s->lobby_->key() : std::string());
                s->node_.send(e->link, Channel::Reliable, b);
                const auto info = s->node_.info(e->link);
                const bool relayed = s->relay_ && info && s->relay_->relayed(info->address);
                std::printf("multiplayer: linked to the host%s; waiting for the other players\n", relayed ? " through the relay" : "");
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
    std::printf("multiplayer: in as player %d, with %zu other%s; driving\n", s->me_.id, s->others_.size(), s->others_.size() == 1 ? "" : "s");
    return s;
}

void Session::send_state(const CarSnapshot& snap) {
    Bytes b{kState, u8(me_.id)};
    const Bytes p = pack(snap);
    b.insert(b.end(), p.begin(), p.end());
    if (host_)
        for (const Guest& g : guests_) node_.send(g.link, Channel::Unreliable, b);
    else if (host_link_)
        node_.send(host_link_, Channel::Unreliable, b);
}

bool Session::send_message(gt3r::ByteSpan body, bool reliable) {
    if (body.size() > kMaxGameMessage) return false;
    Bytes b{kGame, u8(me_.id)};
    b.insert(b.end(), body.begin(), body.end());
    const Channel channel = reliable ? Channel::Reliable : Channel::Unreliable;
    if (host_)
        for (const Guest& g : guests_) node_.send(g.link, channel, b);
    else if (host_link_)
        node_.send(host_link_, channel, b);
    return true;
}

void Session::poll(const std::function<void(int, const CarSnapshot&)>& state, const std::function<void(int)>& left,
                   const std::function<void(const Player&)>& joined, const std::function<void(int, gt3r::ByteSpan)>& message) {
    if (host_) close_refused();
    while (auto e = node_.next_event()) {
        if (e->kind == NetEvent::Kind::Lost) {
            if (!host_) {
                if (e->link == host_link_) over_ = true, over_reason_ = "the host left (" + e->reason + ")";
                continue;
            }
            const auto it = std::find_if(guests_.begin(), guests_.end(), [&](auto& g) { return g.link == e->link; });
            if (it == guests_.end()) continue;
            const int id = it->id;
            guests_.erase(it);
            set_roster();
            std::erase_if(others_, [&](const Player& p) { return p.id == id; });
            for (const Guest& g : guests_) node_.send(g.link, Channel::Reliable, Bytes{kLeft, u8(id)});
            if (left) left(id);
            continue;
        }
        if (e->kind == NetEvent::Kind::Connected && host_ && !options_.open) { // past the start: not in a closed session
            Bytes b{kRefuse};
            put_str(b, "the session has started");
            node_.send(e->link, Channel::Reliable, b);
            refusing_.push_back({e->link, std::chrono::steady_clock::now()});
            continue;
        }
        if (e->kind != NetEvent::Kind::Message || e->data.empty()) continue;
        if (e->data[0] == kJoin && host_ && options_.open && e->channel == Channel::Reliable) {
            if (std::none_of(guests_.begin(), guests_.end(), [&](auto& g) { return g.link == e->link; }))
                if (const auto p = let_in(e->link, e->data); p && joined) joined(*p);
            continue;
        }
        if (e->data[0] == kJoined && !host_) {
            Reader r{e->data};
            Player p;
            p.id = r.u8_();
            p.name = r.str(), p.car = r.str(), p.skin = r.str();
            if (!r.ok || p.id == me_.id || std::any_of(others_.begin(), others_.end(), [&](auto& q) { return q.id == p.id; })) continue;
            others_.push_back(p);
            std::printf("multiplayer: %s joined as player %d in %s\n", p.name.c_str(), p.id, p.car.c_str());
            if (joined) joined(p);
            continue;
        }
        if (e->data[0] == kState && e->data.size() == 2 + kSnapshotBytes) {
            const int id = e->data[1];
            if (host_) { // only a guest's own car, passed on to the others
                const auto from = std::find_if(guests_.begin(), guests_.end(), [&](auto& g) { return g.link == e->link; });
                if (from == guests_.end() || from->id != id) continue;
                for (const Guest& g : guests_)
                    if (g.link != e->link) node_.send(g.link, Channel::Unreliable, e->data);
            }
            if (id == me_.id) continue;
            if (const auto snap = unpack({e->data.data() + 2, kSnapshotBytes}); snap && state) state(id, *snap);
        } else if (e->data[0] == kGame && e->data.size() >= 3) {
            const int id = e->data[1];
            if (host_) { // a guest's own, passed on to the others as it came
                const auto from = std::find_if(guests_.begin(), guests_.end(), [&](auto& g) { return g.link == e->link; });
                if (from == guests_.end() || from->id != id) continue;
                for (const Guest& g : guests_)
                    if (g.link != e->link) node_.send(g.link, e->channel, e->data);
            }
            if (id != me_.id && message) message(id, {e->data.data() + 2, e->data.size() - 2});
        } else if (e->data[0] == kLeft && e->data.size() == 2 && !host_) {
            const int id = e->data[1];
            std::erase_if(others_, [&](const Player& p) { return p.id == id; });
            if (left) left(id);
        }
    }
}

std::optional<gt3r::net::LinkInfo> Session::link(int id) const {
    if (!host_) return node_.info(host_link_);
    for (const Guest& g : guests_)
        if (g.id == id) return node_.info(g.link);
    return std::nullopt;
}

} // namespace openac::net
