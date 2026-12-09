#pragma once
// A headset's storage as files, through whichever route reaches it (docs/HEADSET_TRANSFER.md): MTP through the desktop's
// own service, libmtp, Windows Portable Devices, or a headset kept in memory. Paths are the storage's, from "/", with '/'
// between their parts. One caller at a time.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace openac::transfer {

struct Entry {
    std::string name;
    bool folder = false;
    std::uint64_t size = 0; // (a file's)
};

struct Room {
    std::uint64_t capacity = 0, free = 0;
};

class Device {
public:
    virtual ~Device() = default;
    // What a folder holds; nullopt when it is not there or not a folder, or the device is gone.
    virtual std::optional<std::vector<Entry>> list(const std::string& folder) = 0;
    // A folder made in one that is there; true when it is there after.
    virtual bool make_folder(const std::string& path) = 0;
    // A PC file sent to `to`, in a folder that is there, with no file of that name; `sent` is told the bytes so far as
    // they go, and stops the file by returning false (some routes only once it is there). A file not sent whole may be
    // left there.
    virtual bool send(const std::string& from, const std::string& to, const std::function<bool(std::uint64_t)>& sent) = 0;
    // A small file's text (the app's session).
    virtual std::optional<std::string> read_text(const std::string& path) = 0;
    // A file or a folder renamed in its folder; never over one there.
    virtual bool rename(const std::string& path, const std::string& name) = 0;
    // A file, or a folder with everything in it.
    virtual bool remove(const std::string& path) = 0;
    virtual std::optional<Room> room() = 0;
    // False once the cable is out or the device stopped answering: everything fails after.
    virtual bool connected() const = 0;
};

} // namespace openac::transfer
