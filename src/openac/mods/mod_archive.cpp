#include "openac/mods/mod_archive.h"

#include "base/file.h"

#include <SDL3/SDL_iostream.h>
#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

namespace openac::mods {

namespace {

// The archive read through an SDL stream: libarchive asks for blocks, skips and seeks (7z reads its index at the end).
struct Source {
    SDL_IOStream* io = nullptr;
    std::vector<unsigned char> block = std::vector<unsigned char>(1 << 20);
};

la_ssize_t read_block(struct archive*, void* data, const void** buffer) {
    auto* s = static_cast<Source*>(data);
    *buffer = s->block.data();
    const size_t n = SDL_ReadIO(s->io, s->block.data(), s->block.size());
    return la_ssize_t(n);
}

la_int64_t seek_to(struct archive*, void* data, la_int64_t offset, int whence) {
    auto* s = static_cast<Source*>(data);
    const SDL_IOWhence w = whence == SEEK_SET ? SDL_IO_SEEK_SET : whence == SEEK_CUR ? SDL_IO_SEEK_CUR : SDL_IO_SEEK_END;
    return SDL_SeekIO(s->io, offset, w);
}

la_int64_t skip_by(struct archive* a, void* data, la_int64_t request) {
    auto* s = static_cast<Source*>(data);
    if (seek_to(a, data, request, SEEK_CUR) < 0) return 0;
    return request;
}

int close_source(struct archive*, void* data) {
    auto* s = static_cast<Source*>(data);
    if (s->io) SDL_CloseIO(s->io), s->io = nullptr;
    return ARCHIVE_OK;
}

struct Reader {
    struct archive* a = archive_read_new();
    Source source;
    ~Reader() {
        archive_read_free(a); // (closes the source)
    }
};

// The archive opened for reading, any format and filter libarchive knows; null and `error` why when it cannot be.
std::unique_ptr<Reader> open(const std::string& path, std::string& error) {
    auto r = std::make_unique<Reader>();
    r->source.io = SDL_IOFromFile(path.c_str(), "rb");
    if (!r->source.io) {
        error = std::string("cannot be opened: ") + SDL_GetError();
        return nullptr;
    }
    archive_read_support_format_all(r->a);
    archive_read_support_filter_all(r->a);
    archive_read_set_callback_data(r->a, &r->source);
    archive_read_set_read_callback(r->a, read_block);
    archive_read_set_seek_callback(r->a, seek_to);
    archive_read_set_skip_callback(r->a, skip_by);
    archive_read_set_close_callback(r->a, close_source);
    if (archive_read_open1(r->a) != ARCHIVE_OK) {
        error = "not a zip, 7z or RAR archive open-ac can read";
        return nullptr;
    }
    return r;
}

// The entry's path with '/' between folders and none at either end ("./" and backslashes too).
std::string clean_path(const char* name) {
    std::string p = name ? name : "";
    for (char& c : p)
        if (c == '\\') c = '/';
    while (p.compare(0, 2, "./") == 0) p.erase(0, 2);
    while (!p.empty() && p.front() == '/') p.erase(0, 1);
    while (!p.empty() && p.back() == '/') p.pop_back();
    return p;
}

// A path that would leave the folder it is written into ("..", or a drive's letter).
bool escapes(const std::string& p) {
    if (p.find(':') != std::string::npos) return true;
    size_t at = 0;
    while (at <= p.size()) {
        const size_t end = std::min(p.find('/', at), p.size());
        if (p.compare(at, end - at, "..") == 0 && end - at == 2) return true;
        at = end + 1;
    }
    return false;
}

std::string folder_of(const std::string& path) {
    const size_t cut = path.find_last_of('/');
    return cut == std::string::npos ? std::string() : path.substr(0, cut);
}

// `folder` and those it is in, made where missing.
bool make_folders(const std::string& folder) {
    if (folder.empty() || gt3r::host_path_exists(folder)) return true;
    return make_folders(folder_of(folder)) && gt3r::host_make_dir(folder);
}

} // namespace

std::optional<std::vector<ArchiveFile>> list_archive(const std::string& archive, std::string& error) {
    const auto r = open(archive, error);
    if (!r) return std::nullopt;
    std::vector<ArchiveFile> out;
    struct archive_entry* e = nullptr;
    for (;;) {
        const int got = archive_read_next_header(r->a, &e);
        if (got == ARCHIVE_EOF) break;
        if (got < ARCHIVE_WARN) {
            error = archive_error_string(r->a) ? archive_error_string(r->a) : "cannot be read";
            return std::nullopt;
        }
        if (archive_entry_filetype(e) != AE_IFREG) continue;
        const std::string p = clean_path(archive_entry_pathname_utf8(e) ? archive_entry_pathname_utf8(e) : archive_entry_pathname(e));
        if (p.empty() || escapes(p)) continue;
        out.push_back({p, archive_entry_size_is_set(e) ? uint64_t(archive_entry_size(e)) : 0});
    }
    return out;
}

bool extract_archive(const std::string& archive, const std::function<std::string(const std::string& path)>& to, std::string& error,
                     const std::function<void(uint64_t written)>& progress, const std::atomic<bool>* stop) {
    const auto r = open(archive, error);
    if (!r) return false;
    uint64_t written = 0;
    std::string made; // the last folder made (files come folder by folder)
    std::vector<unsigned char> buffer(1 << 20);
    struct archive_entry* e = nullptr;
    for (;;) {
        const int got = archive_read_next_header(r->a, &e);
        if (got == ARCHIVE_EOF) return true;
        if (got < ARCHIVE_WARN) {
            error = archive_error_string(r->a) ? archive_error_string(r->a) : "cannot be read";
            return false;
        }
        if (archive_entry_filetype(e) != AE_IFREG) continue;
        const std::string p = clean_path(archive_entry_pathname_utf8(e) ? archive_entry_pathname_utf8(e) : archive_entry_pathname(e));
        if (p.empty() || escapes(p)) continue;
        const std::string dest = to(p);
        if (dest.empty()) continue;
        if (const std::string folder = folder_of(dest); !folder.empty() && folder != made) {
            if (!make_folders(folder)) {
                error = folder + ": cannot be made";
                return false;
            }
            made = folder;
        }
        SDL_IOStream* out = gt3r::host_open_write(dest);
        if (!out) {
            error = dest + ": cannot be written";
            return false;
        }
        for (;;) {
            if (stop && stop->load()) { // (the file half written removed; those before it stay)
                SDL_CloseIO(out);
                gt3r::host_remove(dest);
                error = "stopped";
                return false;
            }
            const la_ssize_t n = archive_read_data(r->a, buffer.data(), buffer.size());
            if (n == 0) break;
            if (n < 0) {
                SDL_CloseIO(out);
                error = p + ": " + (archive_error_string(r->a) ? archive_error_string(r->a) : "cannot be read");
                return false;
            }
            if (SDL_WriteIO(out, buffer.data(), size_t(n)) != size_t(n)) {
                SDL_CloseIO(out);
                error = dest + ": cannot be written (out of room?)";
                return false;
            }
            written += uint64_t(n);
            if (progress) progress(written);
        }
        if (!SDL_CloseIO(out)) {
            error = dest + ": cannot be written";
            return false;
        }
    }
}

} // namespace openac::mods
