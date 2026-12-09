#pragma once
// A Quest through KDE Plasma's own MTP service, kmtpd (kio-extras), on the session bus (docs/HEADSET_TRANSFER.md "Linux"):
// it opens every MTP device when one appears and holds it, so open-ac goes through it, never around it. It is never
// started from here (calling it would start it, and it would then take every device). Built with OPENAC_KMTP (GIO).

#include "openac/transfer/device.h"

#include <memory>
#include <string>
#include <vector>

namespace openac::transfer {

struct KmtpQuest {
    std::string object; // kmtpd's device object
    std::string name;   // its friendly name ("Quest 3")
};

// The Quests kmtpd has open (Oculus's USB vendor, 0x2833); none when it is not running, or without OPENAC_KMTP.
std::vector<KmtpQuest> kmtp_quests();

// One of them, on its first storage (the shared storage); null when it is gone. Used from one thread at a time.
std::unique_ptr<Device> open_kmtp(const KmtpQuest& quest);

} // namespace openac::transfer
