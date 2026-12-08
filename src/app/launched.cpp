#include "launched.h"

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

} // namespace openac::app
