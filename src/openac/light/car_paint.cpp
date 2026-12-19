#include "openac/light/look.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace openac::light {

namespace {
struct Named {
    const char* name;
    float CarPaint::*value;
    float most;
};
constexpr Named kNamed[] = {{"coat", &CarPaint::coat, 1},   {"around", &CarPaint::around, 2}, {"sharp", &CarPaint::sharp, 1}, {"metal", &CarPaint::metal, 4},       {"glass", &CarPaint::glass, 4},
                            {"sun", &CarPaint::sun, 8},     {"sheen", &CarPaint::sheen, 1}, {"shoulder", &CarPaint::shoulder, 1}, {"steady", &CarPaint::steady, 4}};
} // namespace

bool read_car_paint(std::string_view text, CarPaint& p) {
    CarPaint out = p;
    while (!text.empty()) {
        const size_t comma = text.find(',');
        const std::string_view one = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        const size_t eq = one.find('=');
        if (eq == std::string_view::npos) return false;
        const std::string_view name = one.substr(0, eq);
        const std::string number(one.substr(eq + 1));
        char* end = nullptr;
        const float v = std::strtof(number.c_str(), &end);
        if (number.empty() || *end || !std::isfinite(v) || v < 0) return false;
        if (name == "own_place") {
            out.own_place = v != 0;
            continue;
        }
        bool known = false;
        for (const Named& n : kNamed)
            if (name == n.name) out.*n.value = v < n.most ? v : n.most, known = true;
        if (!known) return false;
    }
    p = out;
    return true;
}

std::string car_paint_text(const CarPaint& p) {
    std::string out;
    char one[40];
    for (const Named& n : kNamed) std::snprintf(one, sizeof one, "%s=%.3g,", n.name, double(p.*n.value)), out += one;
    return out + (p.own_place ? "own_place=1" : "own_place=0");
}

} // namespace openac::light
