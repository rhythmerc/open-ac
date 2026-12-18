#include "session_picture.h"

#if GT3R_XR

#include "openac/formats/ac/picture.h"
#include "openac/ui/rml.h"

#include <SDL3/SDL.h>

#include <exception>

namespace openac::app {

SessionPicture session_picture(gt3r::xr::Session& session, const std::string& asset) {
    const std::string path = ui::asset(asset);
    const auto bytes = ui::read_file(path);
    ac::Picture p;
    try {
        if (bytes) p = ac::decode_picture(*bytes);
    } catch (const std::exception&) {
    }
    if (p.rgba.empty()) {
        SDL_Log("headset: the picture %s cannot be read", path.c_str());
        return {};
    }
    for (gt3r::u32& c : p.rgba) { // straight alpha to premultiplied
        const gt3r::u32 a = c >> 24;
        const auto mul = [a](gt3r::u32 v) { return (v * a + 127) / 255; };
        c = (a << 24) | (mul((c >> 16) & 255) << 16) | (mul((c >> 8) & 255) << 8) | mul(c & 255);
    }
    return {session.add_picture(p.rgba.data(), int(p.width), int(p.height)), int(p.width), int(p.height)};
}

} // namespace openac::app

#endif
