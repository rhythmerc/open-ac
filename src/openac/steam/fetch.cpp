#include "openac/steam/fetch.h"

#include <algorithm>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include <SDL3/SDL.h>

#include "base/file.h"
#include "openac/steam/net.h"

namespace openac::steam {

namespace {

// Chunks held, decoded, before their turn to be written: past this, no new chunk is asked for.
constexpr u64 kMostHeld = 96ull << 20;

std::string parent_of(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

} // namespace

bool fetch_files(const std::vector<Client::ContentServer>& servers, const std::vector<FetchFile>& files, FetchProgress& progress,
                 const std::atomic<bool>& stop, std::string& error, int threads) {
    if (servers.empty()) {
        error = "no content servers";
        return false;
    }
    // The chunks in the files' order, each file's by offset: a file's next chunk is always asked for before its later
    // ones, so what is held is always written in the end.
    struct Task {
        size_t file;
        const ChunkRef* chunk;
    };
    struct Out {
        std::vector<const ChunkRef*> chunks; // by offset
        size_t next = 0;                     // the chunk to write next
        u64 written = 0;
        SDL_IOStream* io = nullptr;
        std::map<size_t, Bytes> held;
    };
    std::vector<Task> tasks;
    std::vector<Out> outs(files.size());
    std::set<std::string> made; // folders made
    const auto make_parent = [&](const std::string& path) {
        const std::string dir = parent_of(path);
        if (!dir.empty() && made.insert(dir).second) gt3r::host_make_dir(dir);
    };
    for (size_t i = 0; i < files.size(); ++i) {
        Out& o = outs[i];
        for (const ChunkRef& c : files[i].file->chunks) o.chunks.push_back(&c);
        std::sort(o.chunks.begin(), o.chunks.end(), [](const ChunkRef* a, const ChunkRef* b) { return a->offset < b->offset; });
        for (const ChunkRef* c : o.chunks) tasks.push_back({i, c});
        if (o.chunks.empty()) { // an empty file
            make_parent(files[i].to);
            if (!gt3r::write_host_file(files[i].to, {})) {
                error = files[i].file->path + " cannot be written: " + SDL_GetError();
                return false;
            }
        }
    }

    std::mutex m;
    std::condition_variable room;
    u64 held = 0;
    bool failed = false;
    std::atomic<size_t> next{0};
    const auto fail = [&](const std::string& why) { // (m held)
        if (!failed) failed = true, error = why;
        room.notify_all();
    };
    // Writes what is held of file `i` in order (m held).
    const auto write_ready = [&](size_t i) {
        Out& o = outs[i];
        for (auto it = o.held.find(o.next); it != o.held.end() && !failed; it = o.held.find(o.next)) {
            const ChunkRef& c = *o.chunks[o.next];
            if (c.offset != o.written) return fail(files[i].file->path + ": its chunks leave a gap");
            if (!o.io) {
                make_parent(files[i].to);
                o.io = gt3r::host_open_write(files[i].to);
                if (!o.io) return fail(files[i].file->path + " cannot be written: " + SDL_GetError());
            }
            if (SDL_WriteIO(o.io, it->second.data(), it->second.size()) != it->second.size())
                return fail(files[i].file->path + " cannot be written: " + SDL_GetError());
            o.written += it->second.size(), progress.done += it->second.size(), held -= it->second.size();
            o.held.erase(it), ++o.next;
            if (o.next == o.chunks.size()) {
                const bool closed = SDL_CloseIO(o.io);
                o.io = nullptr;
                if (!closed) return fail(files[i].file->path + " cannot be written: " + SDL_GetError());
            }
        }
        room.notify_all();
    };
    const auto worker = [&] {
        std::map<std::string, std::unique_ptr<HttpClient>> connections;
        for (;;) {
            {
                std::unique_lock lock(m);
                room.wait(lock, [&] { return failed || stop || held < kMostHeld; });
                if (failed) return;
                if (stop) return fail("stopped");
            }
            const size_t at = next.fetch_add(1);
            if (at >= tasks.size()) return;
            const Task& t = tasks[at];
            const FetchFile& f = files[t.file];
            Bytes plain;
            std::string why;
            // All from the first server (the least loaded); the others in turn when it fails.
            for (size_t attempt = 0; attempt < servers.size() * 2 && plain.empty() && !stop; ++attempt) {
                const Client::ContentServer& server = servers[(attempt / 2) % servers.size()];
                auto& c = connections[server.host];
                if (!c) c = std::make_unique<HttpClient>(server.host, server.https ? 443 : 80, server.https);
                const HttpResponse r = c->get("/depot/" + std::to_string(f.depot) + "/chunk/" + hex(t.chunk->sha));
                if (r.status != 200) {
                    why = server.host + ": " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error);
                    continue;
                }
                progress.wire += r.body.size();
                try {
                    plain = read_chunk(r.body, *f.key, *t.chunk);
                } catch (const std::exception& e) {
                    why = e.what();
                }
            }
            std::lock_guard lock(m);
            if (failed) return;
            if (plain.empty()) return fail(f.file->path + ": a chunk did not come: " + (stop ? "stopped" : why));
            Out& o = outs[t.file];
            const size_t index = size_t(std::find(o.chunks.begin(), o.chunks.end(), t.chunk) - o.chunks.begin());
            held += plain.size();
            o.held.emplace(index, std::move(plain));
            write_ready(t.file);
        }
    };
    std::vector<std::thread> pool;
    for (int i = 0; i < std::max(threads, 1); ++i) pool.emplace_back(worker);
    for (std::thread& t : pool) t.join();
    for (Out& o : outs)
        if (o.io) SDL_CloseIO(o.io);
    return !failed;
}

} // namespace openac::steam
