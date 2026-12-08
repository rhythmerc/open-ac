#include "openac/ui/pictures.h"

#include "openac/formats/ac/picture.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace openac::ui {

Pixels fit_picture(const ac::Picture& p, const PictureWanted& want) {
    Pixels out;
    if (p.width == 0 || p.height == 0 || want.width <= 0 || want.height <= 0) return out;
    const double pw = p.width, ph = p.height, ww = want.width, wh = want.height;
    // The part of the picture taken, and the size it is made.
    double x0 = 0, y0 = 0, cw = pw, ch = ph;
    const double scale = want.cover ? std::max(ww / pw, wh / ph) : std::min(ww / pw, wh / ph);
    if (want.cover) cw = std::min(pw, ww / scale), ch = std::min(ph, wh / scale), x0 = (pw - cw) / 2, y0 = (ph - ch) / 2;
    const double shrink = std::min(scale, 1.0);
    out.width = std::max(1, int(std::lround(cw * shrink))), out.height = std::max(1, int(std::lround(ch * shrink)));
    out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);

    // Each pixel the mean of the texels it covers: along the rows first, then down the columns.
    struct Span {
        int first = 0;
        std::vector<float> weights;
    };
    const auto spans = [](double from, double size, int n, int limit) {
        std::vector<Span> s(static_cast<size_t>(n));
        const double step = size / n;
        for (int i = 0; i < n; ++i) {
            const double a = from + step * i, b = a + step;
            Span& sp = s[size_t(i)];
            sp.first = std::clamp(int(std::floor(a)), 0, limit - 1);
            const int last = std::clamp(int(std::ceil(b)) - 1, sp.first, limit - 1);
            double sum = 0;
            for (int t = sp.first; t <= last; ++t) sum += std::max(0.0, std::min(b, t + 1.0) - std::max(a, double(t)));
            for (int t = sp.first; t <= last; ++t)
                sp.weights.push_back(sum > 0 ? float(std::max(0.0, std::min(b, t + 1.0) - std::max(a, double(t))) / sum) : 1.0f);
        }
        return s;
    };
    const std::vector<Span> cols = spans(x0, cw, out.width, int(p.width)), rows = spans(y0, ch, out.height, int(p.height));
    const int row0 = rows.front().first, row1 = rows.back().first + int(rows.back().weights.size());
    std::vector<float> mid(size_t(row1 - row0) * size_t(out.width) * 4);
    for (int y = row0; y < row1; ++y) {
        const auto* src = reinterpret_cast<const u8*>(p.rgba.data() + size_t(y) * p.width);
        float* to = &mid[size_t(y - row0) * size_t(out.width) * 4];
        for (int x = 0; x < out.width; ++x, to += 4) {
            const Span& s = cols[size_t(x)];
            for (size_t k = 0; k < s.weights.size(); ++k) {
                const u8* t = src + (size_t(s.first) + k) * 4;
                const float a = s.weights[k] * float(t[3]) / 255.0f; // premultiplied
                to[0] += a * t[0], to[1] += a * t[1], to[2] += a * t[2], to[3] += a * 255.0f;
            }
        }
    }
    for (int y = 0; y < out.height; ++y) {
        const Span& s = rows[size_t(y)];
        u8* to = &out.rgba[size_t(y) * size_t(out.width) * 4];
        for (int x = 0; x < out.width; ++x, to += 4) {
            float c[4] = {};
            for (size_t k = 0; k < s.weights.size(); ++k) {
                const float* t = &mid[(size_t(s.first - row0) + k) * size_t(out.width) * 4 + size_t(x) * 4];
                for (int i = 0; i < 4; ++i) c[i] += s.weights[k] * t[i];
            }
            if (want.screen) {
                for (size_t i = 0; i < 3; ++i) c[i] = 255 - (255 - c[i]) * (255 - float(want.ground[i])) / 255;
                c[3] = 255;
            }
            for (int i = 0; i < 4; ++i) to[i] = u8(std::clamp(c[i] + 0.5f, 0.0f, 255.0f));
        }
    }
    return out;
}

std::shared_ptr<const Pixels> Pictures::get(const PictureWanted& w) {
    const std::string key = std::to_string(w.width) + "x" + std::to_string(w.height) + (w.cover ? "c" : "i") +
                            (w.screen ? "s" + std::to_string(w.ground[0] << 16 | w.ground[1] << 8 | w.ground[2]) : "") + ":" + w.path;
    std::lock_guard lock(m_);
    Entry& e = entries_[key];
    e.asked = ++clock_;
    if (e.pixels) return e.pixels;
    if (e.wanted.path.empty()) {
        e.wanted = w, ++waiting_;
        if (threads_.empty()) {
            stop_ = false;
            const unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
            for (unsigned i = 0; i < n; ++i) threads_.emplace_back([this] { work(); });
        }
        wake_.notify_one();
    }
    return nullptr;
}

unsigned Pictures::arrivals() {
    std::lock_guard lock(m_);
    return arrivals_;
}

bool Pictures::reading() {
    std::lock_guard lock(m_);
    return waiting_ > 0;
}

void Pictures::stop() {
    {
        std::lock_guard lock(m_);
        stop_ = true;
    }
    wake_.notify_all();
    for (std::thread& t : threads_) t.join();
    threads_.clear();
    entries_.clear();
    bytes_ = 0, waiting_ = 0;
}

void Pictures::make_room() {
    while (bytes_ > budget) {
        auto oldest = entries_.end();
        for (auto i = entries_.begin(); i != entries_.end(); ++i)
            if (i->second.pixels && !i->second.pixels->rgba.empty() && (oldest == entries_.end() || i->second.asked < oldest->second.asked)) oldest = i;
        if (oldest == entries_.end()) return;
        bytes_ -= oldest->second.pixels->rgba.size();
        entries_.erase(oldest);
    }
}

void Pictures::work() {
    std::unique_lock lock(m_);
    for (;;) {
        Entry* next = nullptr;
        std::string key;
        for (auto& [k, e] : entries_)
            if (!e.pixels && !e.taken && (!next || e.asked > next->asked)) next = &e, key = k;
        if (stop_) return;
        if (!next) {
            wake_.wait(lock);
            continue;
        }
        next->taken = true;
        const PictureWanted w = next->wanted;
        lock.unlock();
        auto pixels = std::make_shared<Pixels>();
        try {
            if (const auto file = gt3r::read_host_file(w.path)) *pixels = fit_picture(ac::decode_picture(*file), w);
        } catch (const std::exception&) { // (not a picture: none is shown)
        }
        lock.lock();
        bytes_ += pixels->rgba.size();
        entries_[key].pixels = std::move(pixels);
        ++arrivals_, --waiting_;
        make_room();
    }
}

Pictures& pictures() {
    static Pictures p;
    return p;
}

} // namespace openac::ui
