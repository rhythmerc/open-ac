#pragma once
// A headset kept in memory, for the tests and the Headset screen's pictures: folders and files by path (files as their
// size, and the text of the ones given some), Android's renaming that never replaces, and a cable that can come out
// partway through a file.

#include "openac/transfer/device.h"

#include <map>

namespace openac::transfer {

class MemoryDevice : public Device {
public:
    explicit MemoryDevice(std::uint64_t capacity = 128ull << 30, std::uint64_t others = 40ull << 30);

    // Made there, with the folders above it.
    void put_folder(const std::string& path);
    void put_file(const std::string& path, std::uint64_t size, std::string text = {});
    bool has(const std::string& path) const { return nodes_.count(path) != 0; }
    std::uint64_t size_of(const std::string& path) const; // (a file's, or 0)
    // The cable comes out once `bytes` more have been sent; reconnect() puts it back.
    void cut_after(std::uint64_t bytes) { cut_after_ = bytes; }
    void reconnect() { connected_ = true, cut_after_.reset(); }
    std::uint64_t bytes_sent() const { return bytes_sent_; }
    // Files sent whole, counted since made.
    int files_sent() const { return files_sent_; }

    std::optional<std::vector<Entry>> list(const std::string& folder) override;
    bool make_folder(const std::string& path) override;
    bool send(const std::string& from, const std::string& to, const std::function<bool(std::uint64_t)>& sent) override;
    std::optional<std::string> read_text(const std::string& path) override;
    bool rename(const std::string& path, const std::string& name) override;
    bool remove(const std::string& path) override;
    std::optional<Room> room() override;
    bool connected() const override { return connected_; }

private:
    struct Node {
        bool folder = false;
        std::uint64_t size = 0;
        std::string text;
    };
    std::map<std::string, Node> nodes_; // by path; "/" is there
    std::uint64_t capacity_, others_, bytes_sent_ = 0;
    std::optional<std::uint64_t> cut_after_;
    bool connected_ = true;
    int files_sent_ = 0;
};

} // namespace openac::transfer
