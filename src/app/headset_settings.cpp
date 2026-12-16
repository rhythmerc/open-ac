#include "headset.h"

#include <algorithm>
#include <cmath>

namespace openac::app {

using launcher::PlayerSettings;
using Mirrors = PlayerSettings::Mirrors;

namespace {

// One strength for what the debug panel has several of: the strongest.
int percent(bool on, std::initializer_list<float> strengths) {
    return on ? int(std::lround(std::clamp(std::max(strengths), 0.0f, 1.0f) * 100)) : 0;
}

} // namespace

PlayerSettings player_settings(const HeadsetOptions& o) {
    PlayerSettings s;
    s.in_car = true, s.hud = o.hud, s.tutorial = o.tutorial_always;
    s.mirrors = !o.mirrors ? Mirrors::Off : o.mirror_perspective ? Mirrors::Perspective : Mirrors::Basic;
    s.msaa = PlayerSettings::msaa_of(std::min(o.msaa, 4)), s.taa = o.taa;
    s.reflections = PlayerSettings::reflections_of(o.reflection_size), s.grass = o.grass;
    s.sharpen = o.taa_sharpen > 0; // (TAA's sharpening, RCAS: not the compositor's)
    s.dynamic_resolution = o.dynamic_resolution, s.space_warp = o.space_warp;
    s.min_resolution = o.dynamic_least;
    s.wheel_degrees = o.wheel_degrees;
    s.steering_force = percent(o.steer_push, {o.steer_push_strength}), s.wheel_lock = percent(o.lock_cue, {o.lock_strength});
    s.tires = percent(o.tire_cues, {o.lockup_cue, o.spin_cue, o.slide_cue});
    s.road = percent(o.road_feel, {o.bump_cue, o.surface_cue}), s.hits = percent(o.impacts, {o.hit_cue, o.scrape_cue});
    return s;
}

void use_settings(HeadsetOptions& o, const PlayerSettings& before, const PlayerSettings& after) {
    if (after.hud != before.hud) o.hud = after.hud;
    if (after.tutorial != before.tutorial) o.tutorial_always = after.tutorial;
    if (after.mirrors != before.mirrors) {
        o.mirrors = after.mirrors != Mirrors::Off;
        o.mirror_perspective = o.mirror_stereo = after.mirrors == Mirrors::Perspective;
    }
    // Sharpen: TAA's own (RCAS), on as it is by default (all of it from 1.5 times the drawn size), or off.
    if (after.sharpen != before.sharpen) o.taa_sharpen = after.sharpen ? 1.0f : 0.0f, o.taa_sharpen_by_size = true;
    // (The antialiasing is not the player's in the headset: the pause screen does not offer it.)
    if (after.reflections != before.reflections) o.reflection_size = PlayerSettings::texels(after.reflections);
    if (after.grass != before.grass) o.grass = after.grass;
    if (after.dynamic_resolution != before.dynamic_resolution) o.dynamic_resolution = after.dynamic_resolution;
    if (after.min_resolution != before.min_resolution) o.dynamic_least = after.min_resolution;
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
