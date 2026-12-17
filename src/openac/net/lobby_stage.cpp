#include "openac/net/lobby_stage.h"

#include "openac/net/relay.h"

#include <chrono>

namespace openac::net {

namespace {
// The launcher has no node of its own to be reached at: the drive gives its addresses when it takes the lobby over (the
// service wants one now). Port 9 discards.
const std::vector<std::string> kNowhere{"127.0.0.1:9"};
} // namespace

std::unique_ptr<LobbyStage> LobbyStage::open(const LobbyStageOptions& o, std::string* error) {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return nullptr;
    };
    Identity id = make_identity();
    if (!o.identity_file.empty()) {
        std::string why;
        const auto kept = load_identity(o.identity_file, &why);
        if (!kept) return fail(why);
        id = *kept;
    }
    std::unique_ptr<LobbyStage> s(new LobbyStage);
    s->host_ = o.host;
    s->client_ = std::make_unique<LobbyClient>(o.lobby_url, id);
    if (LobbyResult r = s->client_->sign_in(); !r.ok) return fail(r.error);
    std::string ticket;
    LobbyResult r;
    s->status_ = o.status, s->status_new_ = true;
    if (o.host && !o.lobby_id.empty()) {
        // Back from the drive: ours again, open in the launchers; nobody dropped (they're coming back too).
        const auto took = s->client_->heartbeat(o.lobby_id, std::nullopt, false, &r, &kNowhere, &o.status);
        if (!took) return fail(r.reason == "closed" || r.reason == "not_found" ? "The lobby has closed" : r.error);
        s->view_.id = o.lobby_id, s->view_.code = o.code, s->view_.state = took->state, s->view_.settings = o.settings;
        s->view_.members = took->members, s->status_new_ = false;
        s->keep_all_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        ticket = took->relay;
    } else if (o.host) {
        const auto hosted = s->client_->host(o.name, o.settings, kNowhere, &r);
        if (!hosted) return fail(r.error);
        s->view_.id = hosted->id, s->view_.code = hosted->code, s->view_.state = "open", s->view_.settings = o.settings;
        ticket = hosted->relay;
    } else {
        const auto joined = s->client_->join(o.code, o.name, kNowhere, &r);
        if (!joined) return fail(r.error);
        s->view_.id = joined->id, s->view_.code = joined->code, s->view_.state = joined->state;
        s->view_.settings = joined->settings, s->view_.members = joined->members, s->view_.seat = joined->seat;
        ticket = joined->relay;
    }
    s->view_.version = 1;
    if (gt3r::net::Address relay; !ticket.empty() && gt3r::net::resolve(s->client_->host_name(), kLobbyStunPort, relay))
        s->relay_ = Relay::start(relay, ticket, 9);
    s->thread_ = std::thread([p = s.get()] { p->loop(); });
    return s;
}

LobbyStage::~LobbyStage() {
    {
        std::lock_guard lock(mu_);
        stop_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    relay_.reset();
    if (!handed_ && client_ && view_.gone.empty()) { // (handed over: the drive's now)
        client_->set_timeout(3000);
        if (host_) client_->close(view_.id);
        else client_->leave(view_.id);
    }
}

LobbyStage::View LobbyStage::view() const {
    std::lock_guard lock(mu_);
    return view_;
}

void LobbyStage::start() {
    {
        std::lock_guard lock(mu_);
        start_ = true;
    }
    wake_.notify_all();
}

void LobbyStage::set_settings(const LobbySettings& settings) {
    {
        std::lock_guard lock(mu_);
        to_send_ = settings;
    }
    wake_.notify_all();
}

void LobbyStage::set_status(const PlayerStatus& status) {
    {
        std::lock_guard lock(mu_);
        if (status == status_) return;
        status_ = status, status_new_ = true;
    }
    wake_.notify_all();
}

void LobbyStage::hand_over() {
    PlayerStatus driving;
    {
        std::lock_guard lock(mu_);
        stop_ = true, handed_ = true;
        driving = status_;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    relay_.reset(); // (the drive keeps our place at the relay from now on)
    if (!host_ && client_) { // (the host's drive says its own on its heartbeat)
        driving.where = "driving";
        client_->set_timeout(3000);
        client_->set_status(view_.id, driving);
    }
}

void LobbyStage::loop() {
    using clock = std::chrono::steady_clock;
    auto next = clock::now(); // (at once: the members who came meanwhile)
    for (;;) {
        bool starting = false;
        std::optional<LobbySettings> sending;
        std::string id;
        std::vector<std::string> roster;
        PlayerStatus status;
        {
            std::unique_lock lock(mu_);
            // A call every 10 s (a guest's 3 s), at once when the service says the lobby changed, the host starts it or
            // changes its settings.
            while (!stop_ && !(start_ && view_.state != "playing") && !to_send_ && !status_new_ && clock::now() < next) {
                if (relay_ && relay_->take_changed()) break;
                wake_.wait_for(lock, std::chrono::milliseconds(50));
            }
            if (stop_ || !view_.gone.empty()) return;
            starting = start_, id = view_.id;
            sending = to_send_ ? std::move(to_send_) : std::move(retry_), to_send_.reset(), retry_.reset();
            // The host's roster: nobody (the guests' own calls keep them in), but everyone a minute after taking the lobby
            // back from the drive, while their launchers come back to it.
            if (clock::now() < keep_all_until_)
                for (const LobbyMember& m : view_.members) roster.push_back(m.key);
            status = status_, status_new_ = false;
        }
        next = clock::now() + std::chrono::seconds(host_ ? 10 : 3);
        LobbyResult r;
        if (sending && host_) {
            const LobbyResult sent = client_->set_settings(id, *sending);
            std::lock_guard lock(mu_);
            if (sent.ok) view_.settings = *sending, ++view_.version;
            else if (!to_send_ && sent.reason != "seats") retry_ = sending; // (offline a while: again at the next; too few seats: not)
        }
        View got;
        bool ok = false;
        if (host_) {
            if (const auto beat = client_->heartbeat(id, roster, starting, &r, nullptr, &status))
                got.state = beat->state, got.members = beat->members, ok = true;
        } else if (const auto now = client_->set_status(id, status, &r)) { // (which keeps us in it)
            got.state = now->state, got.members = now->members, got.settings = now->settings, ok = true;
        }
        std::lock_guard lock(mu_);
        if (!ok) {
            if (r.reason == "closed" || r.reason == "not_found" || r.reason == "not_pending") // (not_pending: no longer a member)
                view_.gone = r.reason == "not_pending" ? "You're no longer in the lobby" : "The lobby has closed", ++view_.version;
            continue; // (offline a while: again at the next)
        }
        const auto same = [](const std::vector<LobbyMember>& a, const std::vector<LobbyMember>& b) {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i)
                if (a[i].key != b[i].key || a[i].name != b[i].name || !(a[i].status == b[i].status)) return false;
            return true;
        };
        const auto same_settings = [](const LobbySettings& a, const LobbySettings& b) {
            return a.seats == b.seats && a.mode == b.mode && a.track == b.track && a.layout == b.layout && a.name == b.name &&
                   a.extra.write() == b.extra.write();
        };
        if (got.state != view_.state || !same(got.members, view_.members) || (!host_ && !same_settings(got.settings, view_.settings))) {
            if (view_.state == "open" && got.state == "playing") view_.started = true;
            view_.state = got.state, view_.members = got.members;
            if (!host_) view_.settings = got.settings;
            ++view_.version;
        }
    }
}

} // namespace openac::net
