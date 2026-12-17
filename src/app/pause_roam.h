#pragma once
// Free roam's tabs on the pause screen (docs/PAUSE.md "Free roam") as a drive has them now: its weather and time of day,
// and its traffic. None outside free roam (a race, a hot lap), and no traffic without it.

#include "drive.h"

#include "openac/ui/pause_view.h"

#include <optional>

namespace openac::app {

std::optional<ui::PauseView::Options::Weather> roam_weather(const Drive& drive);
std::optional<ui::PauseView::Options::Traffic> roam_traffic(const Drive& drive);
// Online (docs/PAUSE.md "Online"): the players in the drive and the lobby's code; a guest's conditions locked once they
// are the host's (milestone 4). None alone.
std::optional<ui::PauseView::Options::Online> pause_online(const Drive& drive);

} // namespace openac::app
