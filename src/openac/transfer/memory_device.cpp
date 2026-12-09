#include "openac/transfer/memory_device.h"

#include "base/file.h"

#include <algorithm>

namespace openac::transfer {

namespace {

std::string parent_of(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == 0 || slash == std::string::npos ? "/" : path.substr(0, slash);
}

bool inside(const std::string& path, const std::string& folder) {
    return path.size() > folder.size() && path.compare(0, folder.size(), folder) == 0 &&
           (folder == "/" || path[folder.size()] == '/');
}

} // namespace

MemoryDevice::MemoryDevice(std::uint64_t capacity, std::uint64_t others) : capacity_(capacity), others_(others) {
    nodes_["/"].folder = true;
}

void MemoryDevice::put_folder(const std::string& path) {
    if (path.empty() || path == "/") return;
    put_folder(parent_of(path));
    nodes_[path].folder = true;
}

void MemoryDevice::put_file(const std::string& path, std::uint64_t size, std::string text) {
    put_folder(parent_of(path));
    nodes_[path] = Node{false, size, std::move(text)};
}

std::uint64_t MemoryDevice::size_of(const std::string& path) const {
    const auto n = nodes_.find(path);
    return n == nodes_.end() || n->second.folder ? 0 : n->second.size;
}

std::optional<std::vector<Entry>> MemoryDevice::list(const std::string& folder) {
    const auto f = nodes_.find(folder);
    if (!connected_ || f == nodes_.end() || !f->second.folder) return std::nullopt;
    std::vector<Entry> out;
    for (const auto& [path, node] : nodes_)
        if (path != "/" && parent_of(path) == folder) out.push_back({path.substr(path.rfind('/') + 1), node.folder, node.size});
    return out;
}

bool MemoryDevice::make_folder(const std::string& path) {
    const auto p = nodes_.find(parent_of(path));
    if (!connected_ || p == nodes_.end() || !p->second.folder) return false;
    const auto n = nodes_.find(path);
    if (n != nodes_.end()) return n->second.folder;
    nodes_[path].folder = true;
    return true;
}

bool MemoryDevice::send(const std::string& from, const std::string& to, const std::function<bool(std::uint64_t)>& sent) {
    const auto p = nodes_.find(parent_of(to));
    if (!connected_ || p == nodes_.end() || !p->second.folder) return false;
    const auto n = nodes_.find(to);
    if (n != nodes_.end() && n->second.folder) return false;
    const auto file = gt3r::File::open(from);
    if (!file) return false;
    const std::uint64_t size = file->size();
    if (const auto r = room(); r && size > r->free + (n == nodes_.end() ? 0 : n->second.size)) return false;
    Node& node = nodes_[to];
    node = Node{};
    constexpr std::uint64_t kPart = 1 << 20;
    for (std::uint64_t at = 0; at < size || size == 0;) {
        std::uint64_t part = std::min(kPart, size - at);
        if (cut_after_) {
            part = std::min(part, *cut_after_);
            *cut_after_ -= part;
        }
        at += part, node.size = at, bytes_sent_ += part;
        if (cut_after_ && *cut_after_ == 0 && at < size) return connected_ = false;
        if (!sent(at)) return false;
        if (size == 0) break;
    }
    if (size <= 4096)
        if (const auto bytes = gt3r::read_host_file(from)) node.text.assign(bytes->begin(), bytes->end());
    ++files_sent_;
    return true;
}

std::optional<std::string> MemoryDevice::read_text(const std::string& path) {
    const auto n = nodes_.find(path);
    if (!connected_ || n == nodes_.end() || n->second.folder) return std::nullopt;
    return n->second.text;
}

bool MemoryDevice::rename(const std::string& path, const std::string& name) {
    const std::string to = (parent_of(path) == "/" ? "" : parent_of(path)) + "/" + name;
    if (!connected_ || path == "/" || !nodes_.count(path) || nodes_.count(to)) return false;
    std::map<std::string, Node> moved;
    for (auto it = nodes_.begin(); it != nodes_.end();)
        if (it->first == path || inside(it->first, path)) {
            moved[to + it->first.substr(path.size())] = std::move(it->second);
            it = nodes_.erase(it);
        } else {
            ++it;
        }
    nodes_.merge(moved);
    return true;
}

bool MemoryDevice::remove(const std::string& path) {
    if (!connected_ || path == "/" || !nodes_.count(path)) return false;
    std::erase_if(nodes_, [&](const auto& n) { return n.first == path || inside(n.first, path); });
    return true;
}

std::optional<Room> MemoryDevice::room() {
    if (!connected_) return std::nullopt;
    std::uint64_t used = others_;
    for (const auto& [path, node] : nodes_) used += node.size;
    return Room{capacity_, used > capacity_ ? 0 : capacity_ - used};
}

} // namespace openac::transfer
