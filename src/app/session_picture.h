#pragma once
// A picture of the app's own (assets/) given to the headset's session, to show as a layer of its own in space
// (xr::Session::add_picture, show_picture).

#if GT3R_XR

#include "xr/xr_session.h"

#include <string>

namespace openac::app {

struct SessionPicture {
    int id = -1; // the session's; below 0: it cannot be read or shown (said why)
    int width = 0, height = 0; // pixels
};
// `asset`: its path in assets/ ("hints/brake.png").
SessionPicture session_picture(gt3r::xr::Session& session, const std::string& asset);

} // namespace openac::app

#endif
