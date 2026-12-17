#include "openac/transfer/headset_log.h"

#include "openac/base/user_data.h"

#include "base/file.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>

namespace openac::transfer {

namespace {

constexpr long kKeep = 1 << 20;

std::mutex& lock() {
    static std::mutex m;
    return m;
}

std::string now_text() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    const int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char out[40];
    std::snprintf(out, sizeof out, "%04d-%02d-%02d %02d:%02d:%02d.%03d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec, ms);
    return out;
}

} // namespace

std::string log_file() {
    const std::string folder = user_data_folder();
    return folder.empty() ? std::string() : folder + "/headset-log.txt";
}

void log_line(const std::string& line) {
    const std::string text = now_text() + "  " + line + "\n";
    std::fputs(text.c_str(), stderr);
    const std::string path = log_file();
    if (path.empty()) return;
    std::lock_guard guard(lock());
    gt3r::host_make_dir(user_data_folder());
    SDL_IOStream* f = SDL_IOFromFile(path.c_str(), "ab"); // (SDL's: a UTF-8 path on Windows too)
    if (!f) return;
    if (SDL_GetIOSize(f) > kKeep) {
        SDL_CloseIO(f);
        const std::string old = user_data_folder() + "/headset-log.old.txt";
        gt3r::host_remove(old);
        gt3r::host_rename(path, old);
        if (!(f = SDL_IOFromFile(path.c_str(), "ab"))) return;
    }
    SDL_WriteIO(f, text.data(), text.size());
    SDL_CloseIO(f);
}

} // namespace openac::transfer
