#include "openac/launcher/job_queue.h"

#include <algorithm>

namespace openac::launcher {

namespace {
bool open_(const Job& j) { return j.open(); }
} // namespace

JobQueue::JobQueue(Run run, bool pictures) : run_(std::move(run)), pictures_(pictures) { thread_ = std::thread([this] { work(); }); }

JobQueue::~JobQueue() {
    {
        std::lock_guard lock(m_);
        quit_ = true, stop_ = true;
    }
    cv_.notify_all();
    thread_.join();
}

bool JobQueue::add(Job job) {
    const std::string key = job.key();
    job.state = Job::State::Waiting, job.step = 0, job.done = job.of = 0, job.share = 0, job.why.clear();
    {
        std::lock_guard lock(m_);
        const auto at = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.key() == key; });
        if (at != jobs_.end()) {
            if (open_(*at)) return false;
            jobs_.erase(at);
        }
        jobs_.push_back(std::move(job));
        ++changes_;
    }
    cv_.notify_all();
    return true;
}

void JobQueue::first(const std::string& key) {
    std::lock_guard lock(m_);
    const auto waits = [](const Job& j) { return j.state == Job::State::Waiting; };
    const auto at = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.key() == key && waits(j); });
    const auto to = std::find_if(jobs_.begin(), jobs_.end(), waits);
    if (at == jobs_.end() || at == to) return;
    std::rotate(to, at, at + 1);
    ++changes_;
}

void JobQueue::cancel(const std::string& key) {
    std::lock_guard lock(m_);
    if (key == going_) {
        stop_ = true; // (taken off when it has stopped)
        return;
    }
    std::erase_if(jobs_, [&](const Job& j) { return j.key() == key && j.state != Job::State::Done; });
    ++changes_;
}

void JobQueue::retry(const std::string& key) {
    {
        std::lock_guard lock(m_);
        const auto at = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.key() == key && j.state == Job::State::Failed; });
        if (at == jobs_.end()) return;
        Job j = std::move(*at);
        jobs_.erase(at);
        j.state = Job::State::Waiting, j.why.clear(), j.share = 0, j.done = j.of = 0, j.step = 0, j.installed = {}, j.packed = {}, j.before = j.after = 0, j.levels = 0;
        jobs_.push_back(std::move(j));
        ++changes_;
    }
    cv_.notify_all();
}

void JobQueue::dismiss(const std::string& key) {
    std::lock_guard lock(m_);
    std::erase_if(jobs_, [&](const Job& j) { return j.key() == key && !open_(j); });
    ++changes_;
}

void JobQueue::clear_finished() {
    std::lock_guard lock(m_);
    std::erase_if(jobs_, [](const Job& j) { return !open_(j); });
    ++changes_;
}

std::vector<Job> JobQueue::jobs() const {
    std::lock_guard lock(m_);
    return jobs_;
}

bool JobQueue::idle() const {
    std::lock_guard lock(m_);
    return std::none_of(jobs_.begin(), jobs_.end(), open_);
}

void JobQueue::wait_idle() const {
    std::unique_lock lock(m_);
    cv_.wait(lock, [&] { return std::none_of(jobs_.begin(), jobs_.end(), open_); });
}

void JobQueue::work() {
    std::unique_lock lock(m_);
    for (;;) {
        cv_.wait(lock, [&] { return quit_ || std::any_of(jobs_.begin(), jobs_.end(), [](const Job& j) { return j.state == Job::State::Waiting; }); });
        if (quit_) return;
        const auto at = std::find_if(jobs_.begin(), jobs_.end(), [](const Job& j) { return j.state == Job::State::Waiting; });
        at->state = Job::State::Going;
        Job job = *at;
        const std::string key = job.key();
        going_ = key, stop_ = false;
        ++changes_;
        cv_.notify_all();
        lock.unlock();
        const Progress progress = [&](int step, u64 done, u64 of) {
            const float f = of > 0 ? std::clamp(float(double(done) / double(of)), 0.0f, 1.0f) : 0.0f;
            const float share = job.kind == Job::Kind::Pack ? stream::pack_share(stream::PackStep(step), done, of, pictures_) : f;
            std::lock_guard l(m_);
            for (Job& j : jobs_)
                if (j.key() == key && j.state == Job::State::Going) j.step = step, j.done = done, j.of = of, j.share = std::max(j.share, share);
            ++changes_;
        };
        std::string why;
        bool ok = false, stopped = false;
        try {
            run_(job, progress, stop_);
            ok = true;
        } catch (const stream::PackStopped&) {
            stopped = true;
        } catch (const std::exception& e) {
            why = e.what();
        } catch (...) {
        }
        lock.lock();
        going_.clear();
        if (stop_ && !ok) stopped = true;
        for (auto j = jobs_.begin(); j != jobs_.end(); ++j)
            if (j->key() == key && j->state == Job::State::Going) {
                if (stopped) {
                    jobs_.erase(j);
                    break;
                }
                j->packed = std::move(job.packed), j->installed = std::move(job.installed), j->before = job.before, j->after = job.after, j->levels = job.levels;
                if (ok) j->state = Job::State::Done, j->share = 1;
                else j->state = Job::State::Failed, j->why = why.empty() ? "it failed" : why;
                break;
            }
        ++changes_;
        cv_.notify_all();
    }
}

} // namespace openac::launcher
