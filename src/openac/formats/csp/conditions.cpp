#include "openac/formats/csp/conditions.h"

#include "openac/formats/ac/ac_text.h"

#include "base/file.h"

#include <cctype>
#include <cmath>
#include <cstdlib>

namespace openac::csp {

namespace {

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// "(|0=0|88=0|88=1|180=1)": its points; an x=r,g,b point's first number.
std::vector<std::pair<float, float>> inline_lut(std::string_view text) {
    std::vector<std::pair<float, float>> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t bar = text.find('|', at);
        if (bar == std::string_view::npos) bar = text.size();
        const std::string_view part = text.substr(at, bar - at);
        if (const size_t eq = part.find('='); eq != std::string_view::npos) {
            const std::string x(part.substr(0, eq)), y(part.substr(eq + 1));
            char* end = nullptr;
            const float fx = std::strtof(x.c_str(), &end);
            const bool xs = end != x.c_str();
            const float fy = std::strtof(y.c_str(), &end);
            if (xs && end != y.c_str()) out.emplace_back(fx, fy);
        }
        at = bar + 1;
    }
    return out;
}

std::vector<std::pair<float, float>> read_lut(const std::string& value, const std::string& folder, std::vector<std::string>& notes,
                                              const std::string& who) {
    if (value.find('(') != std::string::npos || value.find('|') != std::string::npos) return inline_lut(value);
    if (value.empty()) return {};
    if (const auto text = gt3r::read_host_file(folder + "/" + value)) {
        auto lut = ac::parse_lut(std::string_view(reinterpret_cast<const char*>(text->data()), text->size()));
        if (!lut.empty()) return lut;
    }
    notes.push_back(who + ": no table " + value);
    return {};
}

Condition::Input input_of(const std::string& s) {
    const std::string u = upper(s);
    if (u == "ONE") return Condition::Input::One;
    if (u == "ZERO" || u == "NONE") return Condition::Input::Zero;
    if (u == "SUN") return Condition::Input::Sun;
    if (u == "TIME") return Condition::Input::Time;
    if (u == "TIME_SMOOTH") return Condition::Input::TimeSmooth;
    return Condition::Input::Unknown;
}

Condition from_section(const Section& s, const std::string& folder, std::vector<std::string>& notes) {
    Condition c;
    c.name = s.get("NAME").value_or("");
    const std::string who = "condition " + c.name;
    const std::string input = s.get("INPUT").value_or("ONE");
    c.input = input_of(input);
    if (c.input == Condition::Input::Unknown) notes.push_back(who + ": input " + input + " not read (taken as 0)");
    if (const auto lut = s.get("LUT")) c.lut = read_lut(*lut, folder, notes, who);
    c.lag = std::clamp(s.number("LAG").value_or(0), 0.0f, 0.9999f);
    c.flash_hz = s.number("FLASHING_FREQUENCY").value_or(0);
    c.flash_min = s.number("FLASHING_MIN_VALUE").value_or(0);
    const std::string smooth = upper(s.get("FLASHING_SMOOTHNESS").value_or("1"));
    c.flash_linear = smooth == "LINEAR";
    if (!c.flash_linear) c.flash_power = std::max(s.number("FLASHING_SMOOTHNESS").value_or(1), 0.0f);
    c.flash_skip_off = s.number("FLASHING_SKIP_OFF_STATE").value_or(0) != 0;
    c.flash_skip_downhill = s.number("FLASHING_SKIP_DOWNHILL_STATE").value_or(0) != 0;
    if (const auto lut = s.get("FLASHING_LUT"); lut && *lut != "0") c.flash_lut = read_lut(*lut, folder, notes, who);
    if (s.number("FLASHING_NOISE_AMPLITUDE").value_or(0) > 0) notes.push_back(who + ": flashing noise not drawn");
    return c;
}

// CSP's shared conditions (its config/tracks/common/conditions.ini, which track configs include), as its wiki and
// that file describe them: on with the sun 88 degrees from straight up (2 above the horizon), smoothly or at once;
// on with it 85 down; always on; hazard lights flashing four times a second; a light at full strength by day that
// dims as the sun sets.
std::vector<Condition> shared() {
    auto night = [](const char* name, float from, float lag) {
        Condition c;
        c.name = name, c.input = Condition::Input::Sun, c.lag = lag;
        c.lut = {{0, 0}, {from, 0}, {from, 1}, {180, 1}};
        return c;
    };
    std::vector<Condition> out{night("NIGHT_SMOOTH", 88, 0.97f), night("NIGHT_SHARP", 88, 0), night("NIGHT_SMOOTH_HEATING", 88, 0.97f),
                               night("NIGHT_SLOW_HEATING", 88, 0.97f), night("SHARP_SUN_A", 85, 0), night("SMOOTH_SUN_A", 85, 0.97f)};
    Condition on;
    on.name = "ALWAYS_ON";
    out.push_back(on);
    Condition hazards;
    hazards.name = "HAZARDS", hazards.flash_hz = 4, hazards.flash_power = 0.3f;
    out.push_back(hazards);
    Condition days;
    days.name = "ALL_DAYS", days.input = Condition::Input::Sun, days.lut = {{0, 1}, {83, 1}, {92, 0.15f}, {170, 0.15f}};
    out.push_back(days);
    return out;
}

} // namespace

std::vector<Condition> read_conditions(const Ini& ini, const std::string& folder, std::vector<std::string>& notes) {
    std::vector<Condition> out = shared();
    for (const Section* s : ini.starting("CONDITION_")) {
        Condition c = from_section(*s, folder, notes);
        if (c.name.empty()) continue;
        const std::string u = upper(c.name);
        auto same = std::find_if(out.begin(), out.end(), [&](const Condition& o) { return upper(o.name) == u; });
        if (same != out.end()) *same = std::move(c);
        else out.push_back(std::move(c));
    }
    return out;
}

float condition_target(const Condition& c, const ConditionInputs& in) {
    float x = 0;
    switch (c.input) {
    case Condition::Input::One: x = 1; break;
    case Condition::Input::Zero: case Condition::Input::Unknown: x = 0; break;
    case Condition::Input::Sun: x = in.sun; break;
    case Condition::Input::Time: x = std::round(in.seconds); break;
    case Condition::Input::TimeSmooth: x = in.seconds; break;
    }
    float v = c.lut.empty() ? x : ac::lut_at(c.lut, x);
    if (c.flash_hz != 0) {
        // A sine wave a second `flash_hz` times (its lower half off; skipped: its rises and falls alike, or only its
        // rises); or a straight up and down; to a power (0: on wherever it is above 0); through its table; from
        // `flash_min` to 1. A negative frequency: the same wave half a cycle later.
        constexpr double kTau = 6.283185307179586;
        const double phase = std::fmod(in.clock * std::fabs(double(c.flash_hz)) + (c.flash_hz < 0 ? 0.5 : 0.0), 1.0);
        double w;
        if (c.flash_linear) w = c.flash_skip_downhill ? phase : 1 - std::fabs(2 * phase - 1);
        else if (c.flash_skip_downhill) w = std::sin(phase * kTau / 4);
        else if (c.flash_skip_off) w = std::fabs(std::sin(phase * kTau / 2));
        else w = std::max(std::sin(phase * kTau), 0.0);
        w = w > 0 ? std::pow(std::min(w, 1.0), double(c.flash_power)) : 0.0;
        if (!c.flash_lut.empty()) w = ac::lut_at(c.flash_lut, float(w));
        v *= float(c.flash_min + (1 - c.flash_min) * w);
    }
    return v;
}

void Conditions::update(const ConditionInputs& in, float seconds) {
    for (size_t i = 0; i < list_.size(); ++i) {
        const float target = condition_target(list_[i], in);
        float& v = values_[i];
        if (v < 0 || list_[i].lag <= 0) v = target;
        else v = target + (v - target) * std::pow(list_[i].lag, std::max(seconds, 0.0f) * 60);
    }
}

int Conditions::find(std::string_view name) const {
    const std::string u = upper(name);
    for (size_t i = list_.size(); i-- > 0;)
        if (upper(list_[i].name) == u) return int(i);
    return -1;
}

} // namespace openac::csp
