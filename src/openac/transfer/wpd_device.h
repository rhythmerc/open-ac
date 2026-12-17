#pragma once
// A Quest on a Windows PC through Windows Portable Devices (docs/HEADSET_TRANSFER.md "Windows"), the COM API Explorer's
// own device folders use: nothing to install. Its headers come from mingw-w64 (third_party/mingw-w64-wpd). Every call is
// logged when it fails (headset_log.h), with Windows' own words for why.

#include "openac/transfer/headset_link.h"

#include <memory>
#include <string>

namespace openac::transfer {

// The headset among the PC's portable devices (Oculus's USB vendor, 0x2833, in its device id); without one, a Quest on
// the USB bus with no portable device is one with file access off. Null on other systems.
std::unique_ptr<Finder> wpd_finder();

// What this PC sees, for a player to send back (open-ac-manager --headset-check): the Quest's USB devices and their
// drivers, the portable devices, and with a Quest there, it opened, read, and a small folder sent to it, read back,
// renamed and removed, each step timed with what Windows answered. Elsewhere a line saying it is Windows' only.
std::string wpd_report();

} // namespace openac::transfer
