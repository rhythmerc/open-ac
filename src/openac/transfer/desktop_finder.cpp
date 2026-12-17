// The headset on a Linux desktop (docs/HEADSET_TRANSFER.md "Linux"): through KDE's MTP service when it holds the Quest;
// otherwise what the USB bus shows of it, read from sysfs without opening it. On Windows, Windows Portable Devices.

#include "openac/transfer/headset_link.h"
#include "openac/transfer/kmtp_device.h"
#include "openac/transfer/wpd_device.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>

namespace openac::transfer {

namespace {

[[maybe_unused]] std::string first_line(const std::filesystem::path& file) {
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    return line;
}

// A Quest on the bus (Oculus's vendor, 0x2833): with file access, an interface named "MTP" (its class is vendor-specific,
// like Link's interfaces), measured on a Quest 3.
[[maybe_unused]] Plug on_the_bus(std::string& name) {
#if defined(__linux__)
    namespace fs = std::filesystem;
    std::error_code e;
    for (const fs::directory_entry& d : fs::directory_iterator("/sys/bus/usb/devices", e)) {
        const std::string device = d.path().filename().string();
        if (device.find(':') != std::string::npos || first_line(d.path() / "idVendor") != "2833") continue;
        name = first_line(d.path() / "product");
        if (name.empty()) name = "Quest";
        for (const fs::directory_entry& i : fs::directory_iterator(d.path(), e))
            if (i.path().filename().string().rfind(device + ":", 0) == 0 && first_line(i.path() / "interface") == "MTP")
                return Plug::Unreachable;
        return Plug::AccessOff;
    }
#else
    (void)name;
#endif
    return Plug::None;
}

#if defined(OPENAC_KMTP)

class DesktopFinder : public Finder {
public:
    Plug look(std::string& name) override {
        if (const std::vector<KmtpQuest> quests = kmtp_quests(); !quests.empty()) {
            quest_ = quests.front(), name = quest_.name, unreachable_since.reset();
            return Plug::Connected;
        }
        const Plug plug = on_the_bus(name);
        if (plug != Plug::Unreachable) {
            unreachable_since.reset();
            return plug;
        }
        // File access just turned on: KDE's service takes a few seconds to open it. Until then it is still coming.
        const auto now = std::chrono::steady_clock::now();
        if (!unreachable_since) unreachable_since = now;
        return now - *unreachable_since < std::chrono::seconds(10) ? Plug::AccessOff : Plug::Unreachable;
    }
    std::unique_ptr<Device> open() override { return open_kmtp(quest_); }

private:
    KmtpQuest quest_;
    std::optional<std::chrono::steady_clock::time_point> unreachable_since;
};

#endif

} // namespace

std::unique_ptr<Finder> desktop_finder() {
#if defined(OPENAC_KMTP)
    return std::make_unique<DesktopFinder>();
#elif defined(_WIN32)
    return wpd_finder();
#else
    return nullptr;
#endif
}

} // namespace openac::transfer
