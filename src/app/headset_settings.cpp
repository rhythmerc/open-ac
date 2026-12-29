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

void reset_quest_section(HeadsetOptions& h, const std::string& key) {
    const auto d = quest_defaults();
    if (key == "reset_view") {
        h.hud = d.hud; h.mirrors = d.mirrors; h.mirror_perspective = d.mirror_perspective;
        h.mirror_stereo = d.mirror_stereo; h.tutorial_always = d.tutorial_always;
    } else if (key == "reset_picture") {
        h.grass = d.grass; h.taa_sharpen = d.taa_sharpen; h.taa_sharpen_by_size = d.taa_sharpen_by_size;
        h.dynamic_resolution = d.dynamic_resolution; h.dynamic_least = d.dynamic_least;
        h.space_warp = d.space_warp; h.half_rate = d.half_rate; h.dynamic_hold = d.dynamic_hold;
    } else if (key == "reset_wheel") {
        h.wheel_degrees = d.wheel_degrees; h.haptics = d.haptics;
        h.steer_push_hz = d.steer_push_hz; h.other_hand = d.other_hand;
    }
}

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
    const auto haptics = [](const feel::HapticProfile& p, PlayerSettings::Haptics& to) {
        to.steering_force = percent(p.steer_push, {p.steer_push_strength}), to.wheel_lock = percent(p.lock_cue, {p.lock_strength});
        to.tires = percent(p.tire_cues, {p.lockup_cue, p.spin_cue, p.slide_cue});
        to.road = percent(p.road_feel, {p.bump_cue, p.surface_cue}), to.hits = percent(p.impacts, {p.hit_cue, p.scrape_cue});
        to.shifts = percent(p.shift_kick, {p.shift_cue}), to.abs = percent(p.abs_pulse, {p.abs_cue});
    };
    haptics(o.haptics.motion, s.motion_haptics), haptics(o.haptics.stick, s.stick_haptics);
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
    const auto haptics = [&](const PlayerSettings::Haptics& was, const PlayerSettings::Haptics& is, feel::HapticProfile& p) {
        strength(was.steering_force, is.steering_force, p.steer_push, {&p.steer_push_strength});
        strength(was.wheel_lock, is.wheel_lock, p.lock_cue, {&p.lock_strength});
        strength(was.tires, is.tires, p.tire_cues, {&p.lockup_cue, &p.spin_cue, &p.slide_cue});
        strength(was.road, is.road, p.road_feel, {&p.bump_cue, &p.surface_cue});
        strength(was.hits, is.hits, p.impacts, {&p.hit_cue, &p.scrape_cue});
        strength(was.shifts, is.shifts, p.shift_kick, {&p.shift_cue});
        strength(was.abs, is.abs, p.abs_pulse, {&p.abs_cue});
    };
    haptics(before.motion_haptics, after.motion_haptics, o.haptics.motion);
    haptics(before.stick_haptics, after.stick_haptics, o.haptics.stick);
}

} // namespace openac::app
