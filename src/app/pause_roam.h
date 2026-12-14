#pragma once
// Free roam's tabs on the pause screen (docs/PAUSE.md "Free roam") as a drive has them now: its weather and time of day,
// and its traffic. None outside free roam (a race, a hot lap), and no traffic without it.

#include "drive.h"

#include "openac/ui/pause_view.h"

#include <optional>

namespace openac::app {

std::optional<ui::PauseView::Options::Weather> roam_weather(const Drive& drive);
std::optional<ui::PauseView::Options::Traffic> roam_traffic(const Drive& drive);

} // namespace openac::app
