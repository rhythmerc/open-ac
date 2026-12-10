#include "launched.h"

#include "openac/base/user_data.h"

#include "base/file.h"

#include <cstdio>

namespace openac::app {

static bool on_ = false;

void set_launched(bool on) { on_ = on; }
bool launched() { return on_; }

void tell_launcher(const char* stage) {
    if (!on_) return;
    std::printf("%s%s\n", kLaunchedMark, stage);
    std::fflush(stdout);
}

static std::string results_file() { return user_data_folder() + "/race-results.json"; }

bool keep_race_results(const race::Kept& kept) {
    if (user_data_folder().empty()) return false;
    gt3r::host_make_dir(user_data_folder());
    const std::string text = race::write_kept(kept);
    return gt3r::write_host_file(results_file(), gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size()));
}

std::optional<race::Kept> take_race_results() {
    if (user_data_folder().empty()) return std::nullopt;
    const auto bytes = gt3r::read_host_file(results_file());
    if (!bytes) return std::nullopt;
    gt3r::host_remove(results_file());
    return race::read_kept(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
}

} // namespace openac::app
