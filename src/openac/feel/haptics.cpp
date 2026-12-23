#include "openac/feel/haptics.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace openac::feel {

namespace {

struct Switch {
    const char* name;
    bool HapticProfile::*on;
    bool motion_only;
};
struct Strength {
    const char* name;
    float HapticProfile::*value;
    bool motion_only;
};

constexpr Switch kSwitches[] = {
    {"lock-cue", &HapticProfile::lock_cue, true},     {"steer-push", &HapticProfile::steer_push, true},
    {"push-car-level", &HapticProfile::push_car_level, true}, {"push-light", &HapticProfile::push_light, true},
    {"tire-cues", &HapticProfile::tire_cues, false},  {"road-feel", &HapticProfile::road_feel, false},
    {"impacts", &HapticProfile::impacts, false},      {"shift-kick", &HapticProfile::shift_kick, false},
    {"abs-pulse", &HapticProfile::abs_pulse, false},  {"rev-limiter", &HapticProfile::rev_limiter, false},
};
constexpr Strength kStrengths[] = {
    {"lock-strength", &HapticProfile::lock_strength, true}, {"steer-push", &HapticProfile::steer_push_strength, true},
    {"push-light", &HapticProfile::push_light_strength, true},
    {"lockup-cue", &HapticProfile::lockup_cue, false},      {"spin-cue", &HapticProfile::spin_cue, false},
    {"slide-cue", &HapticProfile::slide_cue, false},        {"bump-cue", &HapticProfile::bump_cue, false},
    {"surface-cue", &HapticProfile::surface_cue, false},    {"hit-cue", &HapticProfile::hit_cue, false},
    {"scrape-cue", &HapticProfile::scrape_cue, false},      {"shift-cue", &HapticProfile::shift_cue, false},
    {"abs-cue", &HapticProfile::abs_cue, false},            {"rev-cue", &HapticProfile::rev_cue, false},
};

// "--<name>", "--no-<name>"; Stick's "--stick-<name>", "--no-stick-<name>".
std::string key(const char* name, bool stick, bool no) {
    return std::string("--") + (no ? "no-" : "") + (stick ? "stick-" : "") + name;
}

std::string figure(float v) {
    char text[32];
    std::snprintf(text, sizeof text, "%g", double(v));
    return text;
}

} // namespace

HapticProfile stick_haptics() {
    HapticProfile p;
    p.lock_cue = p.steer_push = p.push_car_level = p.push_light = false;
    p.lockup_cue = p.spin_cue = p.slide_cue = 0.35f;
    p.surface_cue = 0.3f;
    return p;
}

std::vector<std::string> haptic_args(const Haptics& h) {
    std::vector<std::string> out;
    for (const bool stick : {false, true}) {
        const HapticProfile& p = stick ? h.stick : h.motion;
        for (const Switch& s : kSwitches)
            if (!(stick && s.motion_only) && !(p.*s.on)) out.push_back(key(s.name, stick, true));
        for (const Strength& s : kStrengths)
            if (!(stick && s.motion_only)) out.push_back(key(s.name, stick, false)), out.push_back(figure(p.*s.value));
    }
    return out;
}

const std::vector<std::string>& haptic_value_keys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> k;
        for (const bool stick : {false, true})
            for (const Strength& s : kStrengths)
                if (!(stick && s.motion_only)) k.push_back(key(s.name, stick, false));
        return k;
    }();
    return keys;
}

const std::vector<std::string>& haptic_switch_keys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> k;
        for (const bool stick : {false, true})
            for (const Switch& s : kSwitches)
                if (!(stick && s.motion_only)) k.push_back(key(s.name, stick, true));
        return k;
    }();
    return keys;
}

int read_haptic_arg(Haptics& h, const std::string& a, const std::string* next) {
    for (const bool stick : {false, true}) {
        HapticProfile& p = stick ? h.stick : h.motion;
        for (const Switch& s : kSwitches)
            if (!(stick && s.motion_only) && a == key(s.name, stick, true)) return p.*s.on = false, 1;
        if (!next) continue;
        for (const Strength& s : kStrengths)
            if (!(stick && s.motion_only) && a == key(s.name, stick, false))
                return p.*s.value = std::clamp(float(std::atof(next->c_str())), 0.0f, 1.0f), 2;
    }
    return 0;
}

} // namespace openac::feel
