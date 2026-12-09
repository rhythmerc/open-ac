#include "openac/base/user_data.h"

#include "base/file.h"

#include <SDL3/SDL.h>

#include <cstdio>

namespace openac {

bool replace_user_file(const std::string& path, std::string_view text) {
    const std::string fresh = path + ".new";
    if (!gt3r::write_host_file(fresh, gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(text.data()), text.size())))
        return false;
    if (std::rename(fresh.c_str(), path.c_str()) == 0) return true;
    // Windows renames onto no file that is there.
    std::remove(path.c_str());
    if (std::rename(fresh.c_str(), path.c_str()) == 0) return true;
    std::remove(fresh.c_str());
    return false;
}

std::string user_data_folder() {
    std::string folder;
    if (const char* dir = SDL_getenv("OPENAC_DATA_DIR"); dir && *dir) {
        folder = dir;
    } else {
#if defined(SDL_PLATFORM_ANDROID)
        if (const char* ext = SDL_GetAndroidExternalStoragePath()) folder = ext;
#else
        if (char* pref = SDL_GetPrefPath("", "open-ac")) folder = pref, SDL_free(pref);
#endif
    }
    while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\')) folder.pop_back();
    return folder;
}

} // namespace openac
