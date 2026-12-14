#include "openac/sim/wet_grip.h"

#include "openac/sim/car_spec.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace openac::sim {

TyreKind tyre_kind(std::string_view name) {
    std::string n(name);
    for (char& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
    const auto has = [&](const char* w) { return n.find(w) != std::string::npos; };
    if (has("rain") || has("wet") || has("inter")) return TyreKind::Rain;
    if (has("semi")) return TyreKind::Semislick;
    if (has("slick")) return TyreKind::Slick;
    if (n == "hard" || n == "medium" || n == "soft" || n == "supersoft" || n == "super soft") return TyreKind::Slick;
    return TyreKind::Treaded;
}

double wet_grip(double wetness, double water, TyreKind kind, bool kerb) {
    wetness = std::clamp(wetness, 0.0, 1.0), water = std::clamp(water, 0.0, 1.0);
    // The share lost on a road wet through, and more for each unit of standing water. Road tyres keep about three
    // quarters of their grip on a wet road (as wet asphalt's friction against dry's is commonly given), slicks under
    // half once water stands.
    double film = 0.22, standing = 0.12;
    switch (kind) {
    case TyreKind::Treaded: break;
    case TyreKind::Semislick: film = 0.3, standing = 0.25; break;
    case TyreKind::Slick: film = 0.38, standing = 0.45; break;
    case TyreKind::Rain: film = 0.1, standing = 0.05; break;
    }
    double grip = 1 - film * wetness - standing * water;
    if (kerb) grip *= 1 - 0.12 * wetness;
    return std::clamp(grip, 0.2, 1.0);
}

double wet_grip(const CarSpec& spec, double wetness, double water, bool kerb) {
    return std::min(wet_grip(wetness, water, tyre_kind(spec.front.tyre.name), kerb), wet_grip(wetness, water, tyre_kind(spec.rear.tyre.name), kerb));
}

} // namespace openac::sim
