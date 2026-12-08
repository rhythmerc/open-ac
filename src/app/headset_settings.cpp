#include "headset.h"

#include <algorithm>
#include <cmath>

namespace openac::app {

using launcher::PlayerSettings;
using Mirrors = PlayerSettings::Mirrors;
using Antialiasing = PlayerSettings::Antialiasing;

namespace {

// One strength for what the debug panel has several of: the strongest.
int percent(bool on, std::initializer_list<float> strengths) {
    return on ? int(std::lround(std::clamp(std::max(strengths), 0.0f, 1.0f) * 100)) : 0;
}

} // namespace

PlayerSettings player_settings(const HeadsetOptions& o) {
    PlayerSettings s;
    s.in_car = true, s.hud = o.hud;
    s.mirrors = !o.mirrors ? Mirrors::Off : o.mirror_perspective ? Mirrors::Perspective : Mirrors::Basic;
    s.antialiasing = o.taa ? Antialiasing::Taa : o.msaa >= 4 ? Antialiasing::Msaa4 : o.msaa >= 2 ? Antialiasing::Msaa2 : Antialiasing::Off;
    s.sharpen = o.sharpen, s.dynamic_resolution = o.dynamic_resolution, s.space_warp = o.space_warp;
    s.wheel_degrees = o.wheel_degrees;
    s.steering_force = percent(o.steer_push, {o.steer_push_strength}), s.wheel_lock = percent(o.lock_cue, {o.lock_strength});
    s.tires = percent(o.tire_cues, {o.lockup_cue, o.spin_cue, o.slide_cue});
    s.road = percent(o.road_feel, {o.bump_cue, o.surface_cue}), s.hits = percent(o.impacts, {o.hit_cue, o.scrape_cue});
    return s;
}

void use_settings(HeadsetOptions& o, const PlayerSettings& before, const PlayerSettings& after) {
    if (after.hud != before.hud) o.hud = after.hud;
    if (after.mirrors != before.mirrors) {
        o.mirrors = after.mirrors != Mirrors::Off;
        o.mirror_perspective = o.mirror_stereo = after.mirrors == Mirrors::Perspective;
    }
    if (after.sharpen != before.sharpen) o.sharpen = after.sharpen;
    if (after.antialiasing != before.antialiasing) {
        // TAA keeps two samples under it. Sharpening is for its softness: on with it, off (and not offered) without.
        o.taa = o.sharpen = after.antialiasing == Antialiasing::Taa, o.taa_car = false;
        o.msaa = after.antialiasing == Antialiasing::Off ? 1 : after.antialiasing == Antialiasing::Msaa4 ? 4 : 2;
    }
    if (after.dynamic_resolution != before.dynamic_resolution) o.dynamic_resolution = after.dynamic_resolution;
    if (after.space_warp != before.space_warp) o.space_warp = after.space_warp;
    if (after.wheel_degrees != before.wheel_degrees) o.wheel_degrees = after.wheel_degrees;
    const auto strength = [](int was, int is, bool& on, std::initializer_list<float*> to) {
        if (is == was) return;
        on = is > 0;
        for (float* s : to) *s = float(is) / 100;
    };
    strength(before.steering_force, after.steering_force, o.steer_push, {&o.steer_push_strength});
    strength(before.wheel_lock, after.wheel_lock, o.lock_cue, {&o.lock_strength});
    strength(before.tires, after.tires, o.tire_cues, {&o.lockup_cue, &o.spin_cue, &o.slide_cue});
    strength(before.road, after.road, o.road_feel, {&o.bump_cue, &o.surface_cue});
    strength(before.hits, after.hits, o.impacts, {&o.hit_cue, &o.scrape_cue});
}

} // namespace openac::app
