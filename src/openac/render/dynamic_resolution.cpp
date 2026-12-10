#include "openac/render/dynamic_resolution.h"

#include <algorithm>
#include <cmath>

namespace openac::render {

namespace {
constexpr double kPauseMs = 250, kQuietMs = 1000, kWindowMs = 500, kLateMs = 2000, kMomentMs = 500;
constexpr double kToldMs = 250; // by when missed frames' own times have come
constexpr double kUpMs = 250, kLongestUpMs = 4000, kUndoneMs = 1000, kUpForgetMs = 10000;
constexpr double kCleanMs = 2000; // untimed
constexpr int kEnough = 12;       // readings within the window, for a step up
constexpr int kLearnFrames = 4;   // either side of a change
} // namespace

void DynamicResolution::set_most(float most) {
    if (most == most_) return;
    *this = DynamicResolution{};
    most_ = size_ = most;
    least_ = std::min(most, std::max(kLeast, most * 0.5f));
}

void DynamicResolution::restart() {
    if (most_ <= 0) return;
    const float most = most_, size = size_;
    const double now = now_;
    *this = DynamicResolution{};
    set_most(most);
    size_ = size, now_ = now, misses_from_ = now + kQuietMs;
}

const DynamicResolution::Reading& DynamicResolution::reading(int ago) const {
    const int n = int(readings_.size());
    return readings_[size_t((next_ - ago + n) % n)];
}

float DynamicResolution::fitting(double cost) const {
    const double left = kAim * budget_ms_ / cost - fixed_; // the pixels
    if (left <= 0) return least_;
    return std::clamp(most_ - kStep * std::ceil((most_ - float(std::sqrt(left))) / kStep - 1e-3f), least_, most_);
}

void DynamicResolution::change(float to, const char* why) {
    to = std::clamp(to, least_, most_);
    if (to == size_) return;
    before_size_ = std::fabs(to * to - size_ * size_) >= 0.08f ? size_ : 0; // (to learn from)
    if (to > size_) {
        went_up_ = now_;
    } else {
        if (now_ - went_up_ < kUndoneMs) wait_ms_ = std::min(std::max(2 * wait_ms_, 2 * kUpMs), kLongestUpMs);
        else if (now_ - went_up_ > kUpForgetMs) wait_ms_ = kUpMs;
    }
    size_ = to, changed_ = now_, why_ = why;
}

// The last frames at the size before and the first at this one, side by side.
void DynamicResolution::learn() {
    if (before_size_ <= 0 || count_ < 2 * kLearnFrames) return;
    if (now_ - changed_ > kMomentMs) {
        before_size_ = 0;
        return;
    }
    double before = 0, after = 0;
    for (int i = 1; i <= kLearnFrames; ++i) {
        const Reading &to = reading(i), &from = reading(kLearnFrames + i);
        if (std::fabs(to.size - size_) > 1e-3f || std::fabs(from.size - before_size_) > 1e-3f) return;
        after += to.ms / kLearnFrames, before += from.ms / kLearnFrames;
    }
    const double a = double(before_size_) * before_size_, b = double(size_) * size_, a_pixel = (before - after) / (a - b);
    before_size_ = 0;
    if (a_pixel <= 0) return; // the scene changed more than the size did
    fixed_ += 0.2 * (std::clamp(before / a_pixel - a, 0.5, 9.0) - fixed_);
}

double DynamicResolution::cost_of_slow() const {
    std::array<double, 64> costs;
    int n = 0;
    for (int i = 1; i <= count_ && now_ - reading(i).at <= kWindowMs; ++i) costs[size_t(n++)] = cost(reading(i));
    if (n < kEnough) return -1;
    const auto at = costs.begin() + n * 9 / 10;
    std::nth_element(costs.begin(), at, costs.begin() + n);
    return *at;
}

double DynamicResolution::slow_ms() const {
    const double slow = cost_of_slow();
    return slow > 0 ? slow * pixels(size_) : -1;
}

void DynamicResolution::drawn(double gpu_ms, float size) {
    if (most_ <= 0 || budget_ms_ <= 0 || now_ < quiet_until_ || gpu_ms <= 0.5 || gpu_ms > 4 * budget_ms_ || size <= 0) return;
    readings_[size_t(next_)] = {gpu_ms, size, now_};
    next_ = (next_ + 1) % int(readings_.size()), count_ = std::min(count_ + 1, int(readings_.size()));
    learn();
    // The last five, at the size now.
    const double full = kFull * budget_ms_ / pixels(size_);
    std::array<double, 5> over;
    int n = 0;
    for (int i = 1; i <= std::min(count_, 5); ++i)
        if (const double c = cost(reading(i)); c > full && now_ - reading(i).at < kWindowMs) over[size_t(n++)] = c;
    if (n < 3 || size_ <= least_) return;
    std::sort(over.begin(), over.begin() + n);
    change(std::min(fitting(over[size_t(n / 2)]), size_ - kStep), "the GPU is full");
    brake_at_ = 0; // that was why frames were missed
    for (double& t : late_) t = -1e9;
}

float DynamicResolution::frame(double ms, double budget_ms, double cpu_ms) {
    if (ms <= 0 || budget_ms <= 0 || most_ <= 0) return share();
    if (budget_ms_ > 0 && std::fabs(budget_ms - budget_ms_) > 0.01 * budget_ms_) restart();
    now_ += ms, budget_ms_ = budget_ms;
    if (ms > kPauseMs) { // a load or a pause
        count_ = next_ = 0, before_size_ = 0;
        quiet_until_ = now_ + kQuietMs;
        brake_at_ = 0;
        for (double& t : late_) t = -1e9;
    }
    if (now_ < quiet_until_) return share();
    const bool timed = count_ > 0;
    const double slow = cost_of_slow();
    // (Not the frames a heavy moment made late, for which it has just gone down.)
    if (ms > 1.5 * budget_ms && now_ >= misses_from_ && !(timed && now_ - changed_ < kMomentMs)) {
        late_[0] = late_[1], late_[1] = late_[2], late_[2] = now_;
        const bool gpus = timed ? slow > 0 && slow * pixels(size_) > 0.85 * budget_ms : cpu_ms < 0.8 * budget_ms;
        if (gpus && now_ - late_[0] < kLateMs && brake_at_ <= 0) brake_at_ = now_ + (timed ? kToldMs : 0);
    }
    if (brake_at_ > 0 && now_ >= brake_at_) {
        brake_at_ = 0;
        for (double& t : late_) t = -1e9;
        const double shortest = timed ? 4000 : 15000, longest = timed ? 30000 : 60000;
        hold_ms_ = hold_ms_ > 0 && now_ < ceiling_until_ + 15000 ? std::min(2 * hold_ms_, longest) : shortest;
        ceiling_ = std::max(size_ - 2 * kStep, least_), ceiling_until_ = now_ + hold_ms_;
        change(ceiling_, "frames were missed");
    }
    if (ms > 1.5 * budget_ms) return share();
    const float top = now_ < ceiling_until_ ? std::max(ceiling_, size_) : most_;
    if (top <= size_) return share();
    if (timed) {
        if (slow > 0 && now_ - changed_ >= std::max(wait_ms_, kUpMs))
            if (const float to = std::min(fitting(slow), top); to > size_ + 1e-4f) change(to, "there is room");
    } else if (now_ - changed_ >= kCleanMs && now_ - late_[2] >= kCleanMs) {
        change(std::min(size_ + kStep, top), "there is room");
    }
    return share();
}

} // namespace openac::render
