#include "openac/base/user_data.h"

#include <SDL3/SDL.h>

namespace openac {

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
