#include "openac/sim/car_spec.h"
#include "openac/sim/math.h"

#include "openac/formats/ac/acd.h"
#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/kn5.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cctype>

namespace openac::sim {

double ShiftSpec::Profile::engagement(double t) const {
    if (!on || t >= at[2]) return 1;
    if (t < at[0]) return 1 - t / at[0];
    return t < at[1] ? 0 : (t - at[1]) / (at[2] - at[1]);
}

double EdlSpec::Side::brake(double faster) const {
    if (faster <= dead_zone) return 0;
    return torque * std::clamp((faster - dead_zone) / std::max(1e-3, double(max_spin) - dead_zone), 0.0, 1.0);
}

double ShiftSpec::blip_at(double t) const {
    if (t >= blip[2]) return 0;
    if (t < blip[0]) return blip_level * t / blip[0];
    return t < blip[1] ? blip_level : blip_level * (blip[2] - t) / (blip[2] - blip[1]);
}

namespace {

constexpr double kPi = 3.14159265358979323846;

std::string base_name(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The files by lower-case name.
struct Files {
    std::map<std::string, std::string> by_name;
    const std::string* find(const std::string& name) const {
        const auto it = by_name.find(lower(name));
        return it == by_name.end() ? nullptr : &it->second;
    }
};

// Reads keys into numbers, noting the missing ones.
struct Reader {
    const ac::AcIni& ini;
    std::string file;
    std::vector<std::string>& notes;
    void get(const std::string& section, const char* key, float& out) const {
        if (const auto v = ini.number(section, key)) out = *v;
        else notes.push_back(file + " [" + section + "] " + key + " missing: " + std::to_string(out));
    }
    void opt(const std::string& section, const char* key, float& out) const {
        if (const auto v = ini.number(section, key)) out = *v;
    }
};

Lut lut_file(const Files& files, const std::optional<std::string>& name, std::vector<std::string>& notes) {
    if (!name || name->empty()) return {};
    if (const std::string* text = files.find(*name)) return ac::parse_lut(*text);
    notes.push_back("table " + *name + " is not among the data files");
    return {};
}

void read_tyre(const Reader& r, const std::string& section, TyreSpec& t) {
    t.name = r.ini.get(section, "NAME").value_or("");
    r.get(section, "RADIUS", t.radius);
    r.get(section, "WIDTH", t.width);
    r.get(section, "ANGULAR_INERTIA", t.angular_inertia);
    r.get(section, "RATE", t.rate);
    r.opt(section, "DAMP", t.damp);
    r.get(section, "DX_REF", t.dx_ref);
    r.get(section, "DY_REF", t.dy_ref);
    r.get(section, "FZ0", t.fz0);
    r.get(section, "LS_EXPX", t.ls_expx);
    r.get(section, "LS_EXPY", t.ls_expy);
    r.get(section, "FRICTION_LIMIT_ANGLE", t.friction_limit_angle);
    r.opt(section, "FALLOFF_LEVEL", t.falloff_level);
    r.opt(section, "FALLOFF_SPEED", t.falloff_speed);
    r.opt(section, "CX_MULT", t.cx_mult);
    r.opt(section, "FLEX_GAIN", t.flex_gain);
    r.opt(section, "PRESSURE_IDEAL", t.pressure_ideal);
    r.opt(section, "PRESSURE_D_GAIN", t.pressure_d_gain);
    r.opt(section, "PRESSURE_FLEX_GAIN", t.pressure_flex_gain);
    r.opt(section, "PRESSURE_RR_GAIN", t.pressure_rr_gain);
    r.opt(section, "CAMBER_GAIN", t.camber_gain);
    r.opt(section, "DCAMBER_0", t.dcamber0);
    r.opt(section, "DCAMBER_1", t.dcamber1);
    r.opt(section, "ROLLING_RESISTANCE_0", t.rolling_resistance_0);
    r.opt(section, "ROLLING_RESISTANCE_1", t.rolling_resistance_1);
    r.opt(section, "ROLLING_RESISTANCE_SLIP", t.rolling_resistance_slip);
    r.opt(section, "RELAXATION_LENGTH", t.relaxation_length);
    r.opt(section, "SPEED_SENSITIVITY", t.speed_sensitivity);
}

void read_spring(const Reader& r, const std::string& section, SpringSpec& a) {
    r.get(section, "SPRING_RATE", a.spring_rate);
    r.opt(section, "PROGRESSIVE_SPRING_RATE", a.progressive_rate);
    r.opt(section, "ROD_LENGTH", a.rod_length);
    r.opt(section, "BUMP_STOP_RATE", a.bump_stop_rate);
    r.opt(section, "BUMPSTOP_UP", a.bumpstop_up);
    r.opt(section, "BUMPSTOP_DN", a.bumpstop_dn);
    r.opt(section, "PACKER_RANGE", a.packer_range);
    r.get(section, "DAMP_BUMP", a.damp_bump);
    r.get(section, "DAMP_REBOUND", a.damp_rebound);
    a.damp_fast_bump = a.damp_bump, a.damp_fast_rebound = a.damp_rebound;
    r.opt(section, "DAMP_FAST_BUMP", a.damp_fast_bump);
    r.opt(section, "DAMP_FAST_BUMPTHRESHOLD", a.damp_fast_bump_threshold);
    r.opt(section, "DAMP_FAST_REBOUND", a.damp_fast_rebound);
    r.opt(section, "DAMP_FAST_REBOUNDTHRESHOLD", a.damp_fast_rebound_threshold);
}

void read_axle(const Reader& r, const std::string& section, AxleSpec& a) {
    a.type = r.ini.get(section, "TYPE").value_or("");
    r.get(section, "TRACK", a.track);
    r.get(section, "BASEY", a.basey);
    r.opt(section, "HUB_MASS", a.hub_mass);
    read_spring(r, section, a);
    // The heave spring: its own keys, its bump stop's rate the corners' without one.
    const std::string heave = "HEAVE_" + section;
    a.has_heave = r.ini.has(heave);
    if (a.has_heave) {
        a.heave.bump_stop_rate = a.bump_stop_rate;
        read_spring(r, heave, a.heave);
        a.heave.rod_length = a.rod_length; // (its own does nothing in the game: docs/REFERENCE.md)
    }
    r.opt(section, "STATIC_CAMBER", a.static_camber);
    r.opt(section, "TOE_OUT", a.toe_out);
    const auto top = r.ini.vec3(section, a.type == "STRUT" ? "STRUT_CAR" : "WBTYRE_TOP");
    const auto bottom = r.ini.vec3(section, "WBTYRE_BOTTOM");
    a.has_axis = (a.type == "DWB" || a.type == "STRUT") && top && bottom && (*top)[1] > (*bottom)[1];
    if (a.has_axis) a.axis_top = *top, a.axis_bottom = *bottom;
    const auto bf = r.ini.vec3(section, "WBCAR_BOTTOM_FRONT"), br = r.ini.vec3(section, "WBCAR_BOTTOM_REAR");
    const auto tf = r.ini.vec3(section, "WBCAR_TOP_FRONT"), tr = r.ini.vec3(section, "WBCAR_TOP_REAR");
    const auto tie_wheel = r.ini.vec3(section, "WBTYRE_STEER"), tie_car = r.ini.vec3(section, "WBCAR_STEER");
    a.has_tie = a.has_axis && tie_wheel && tie_car;
    if (a.has_tie) a.tie_wheel = *tie_wheel, a.tie_car = *tie_car;
    a.has_arms = a.has_axis && bf && br && (a.type == "STRUT" || (tf && tr));
    if (a.has_arms) {
        a.arm_bottom_front = *bf, a.arm_bottom_rear = *br;
        if (tf && tr) a.arm_top_front = *tf, a.arm_top_rear = *tr;
    }
}

} // namespace

SteeringAxis steering_axis(const AxleSpec& a, double radius) {
    SteeringAxis out;
    if (!a.has_axis) return out;
    const double dx = double(a.axis_top[0]) - a.axis_bottom[0], dy = double(a.axis_top[1]) - a.axis_bottom[1],
                 dz = double(a.axis_top[2]) - a.axis_bottom[2];
    if (dy <= 1e-6) return out;
    out.caster = std::atan2(-dz, dy), out.kingpin = std::atan2(dx, dy);
    // Down the axis from the lower joint to the ground (radius below the wheel's center).
    const double down = -radius - a.axis_bottom[1];
    out.trail = a.axis_bottom[2] + down * dz / dy;
    out.scrub = a.axis_bottom[0] + down * dx / dy;
    return out;
}

double Kinematics::heading_at(double travel, double rack_at, bool left) const {
    const double sign = left ? 1 : -1;
    const double x = std::clamp((travel - from) / step, 0.0, kPoints - 1.001);
    const double y = rack > 0 ? std::clamp((sign * rack_at / rack + 1) * 0.5 * (kRacks - 1), 0.0, kRacks - 1.001) : (kRacks - 1) / 2.0;
    const size_t i = size_t(x), j = size_t(y);
    const double s = x - double(i), u = y - double(j);
    const auto across = [&](size_t n) { return heading[n][j] * (1 - u) + heading[n][j + 1] * u; };
    return sign * (across(i) * (1 - s) + across(i + 1) * s);
}

Kinematics suspension_kinematics(const AxleSpec& a, double rack) {
    Kinematics k;
    k.from = -a.bumpstop_dn, k.step = std::max(1e-4, double(a.bumpstop_up + a.bumpstop_dn) / (Kinematics::kPoints - 1));
    k.beam = a.type == "AXLE";
    // (the hardpoints' x is inboard: a left wheel's axle points to -x there, + in the body's frame)
    const double camber = a.static_camber * kPi / 180;
    // (negative camber: the wheel's top leans in, its axle's outer end up)
    const V3 axle0{-std::cos(camber), -std::sin(camber), 0};
    const auto v = [](const std::array<float, 3>& p) { return V3{p[0], p[1], p[2]}; };
    const V3 top = v(a.axis_top), bottom = v(a.axis_bottom);
    const V3 up0 = a.has_axis ? normalize(top - bottom) : V3{0, 1, 0};
    // An arm's outer end turned about the line through its two chassis ends.
    const auto turned = [](const V3& p, const V3& front, const V3& rear, double by) {
        return rear + Quat::axis_angle(front - rear, by).matrix() * (p - rear);
    };
    const bool strut = a.type == "STRUT";
    const double link = length(top - bottom);
    const V3 bf = v(a.arm_bottom_front), br = v(a.arm_bottom_rear), tf = v(a.arm_top_front), tr = v(a.arm_top_rear);
    const auto between = [](const V3& from, const V3& to) { // the turn that takes one direction to another
        const V3 axis = cross(from, to);
        const double s = length(axis);
        return s > 1e-9 ? Quat::axis_angle(axis / s, std::asin(std::min(1.0, s))).matrix() : Quat{}.matrix();
    };
    // Both arms' turns (rad), followed from the design position out to each stop (so always the linkage's own pose, never
    // its mirror one): the wheel's center risen by the travel, and the upright keeping its length (a strut's top stays).
    struct Pose {
        double low = 0, high = 0;
    };
    const auto errors = [&](const Pose& p, double travel, V3& up) {
        const V3 low = turned(bottom, bf, br, p.low), high = strut ? top : turned(top, tf, tr, p.high);
        up = normalize(high - low);
        return std::array<double, 2>{(low - between(up0, up) * bottom).y - travel, strut ? p.high : length(high - low) - link};
    };
    const auto solve = [&](Pose& p, double travel, V3& up) {
        constexpr double kNudge = 1e-5;
        for (int n = 0; n < 12; ++n) {
            const auto e = errors(p, travel, up);
            if (std::fabs(e[0]) + std::fabs(e[1]) < 1e-9) return;
            V3 other;
            const auto el = errors({p.low + kNudge, p.high}, travel, other), eh = errors({p.low, p.high + kNudge}, travel, other);
            const double j00 = (el[0] - e[0]) / kNudge, j01 = (eh[0] - e[0]) / kNudge, j10 = (el[1] - e[1]) / kNudge, j11 = (eh[1] - e[1]) / kNudge;
            const double det = j00 * j11 - j01 * j10;
            if (std::fabs(det) < 1e-9) return;
            p.low -= std::clamp((e[0] * j11 - e[1] * j01) / det, -0.1, 0.1);
            p.high -= std::clamp((j00 * e[1] - j10 * e[0]) / det, -0.1, 0.1);
        }
    };
    const int middle = std::clamp(int(std::lround(-k.from / k.step)), 0, Kinematics::kPoints - 1);
    std::array<V3, Kinematics::kPoints> center{}, up_at{};
    for (const int way : {1, -1}) {
        Pose p;
        V3 last = up0;
        for (int i = middle; i >= 0 && i < Kinematics::kPoints; i += way) {
            V3 up = up0;
            if (a.has_arms) {
                solve(p, k.from + i * k.step, up);
                // (past where the linkage can go: held as at the last place it could)
                if (V3 at; std::fabs(errors(p, k.from + i * k.step, at)[0]) > 1e-4 || dot(up, last) < 0.99) up = last;
                last = up;
            }
            up_at[size_t(i)] = up;
            const M3 turn = between(up0, up);
            center[size_t(i)] = a.has_arms ? turned(bottom, bf, br, p.low) - turn * bottom : V3{0, k.from + i * k.step, 0};
            const V3 axle = turn * axle0;
            k.axle[size_t(i)] = {-axle.x, axle.y, axle.z}, k.steering[size_t(i)] = {-up.x, up.y, up.z};
        }
    }
    // The tie rod: the carrier turned about the steering axis until the rod is as long as it is, from the middle outward.
    const V3 on_wheel = v(a.tie_wheel), on_car = v(a.tie_car);
    const double rod = length(on_wheel - on_car) + a.toe_out;
    const double lever = length(cross(on_wheel - bottom, up0));
    k.tie = a.has_arms && a.has_tie && lever > 0.02 && length(on_wheel - on_car) > 0.05;
    k.rack = std::fabs(rack);
    for (int i = 0; i < Kinematics::kPoints && k.tie; ++i) {
        const V3 up = up_at[size_t(i)];
        const M3 pose = between(up0, up);
        const V3 low = center[size_t(i)] + pose * bottom, arm = pose * (on_wheel - bottom), axle = pose * axle0;
        for (const int way : {1, -1}) {
            double turn = 0;
            for (int j = Kinematics::kRacks / 2; j >= 0 && j < Kinematics::kRacks; j += way) {
                // (+ to the car's left: out from a left wheel's side, so to -x here)
                const V3 end = on_car - V3{k.rack * (2.0 * j / (Kinematics::kRacks - 1) - 1), 0, 0};
                const auto off = [&](double by) { return length(low + Quat::axis_angle(up, by).matrix() * arm - end) - rod; };
                for (int n = 0; n < 12; ++n) {
                    const double e = off(turn), slope = (off(turn + 1e-5) - e) / 1e-5;
                    if (std::fabs(e) < 1e-9 || std::fabs(slope) < 0.1 * lever) break; // (the rod in line with its arm: no farther)
                    turn = std::clamp(turn - std::clamp(e / slope, -0.1, 0.1), -1.2, 1.2);
                }
                const V3 to = Quat::axis_angle(up, turn).matrix() * axle;
                k.heading[size_t(i)][size_t(j)] = std::atan2(-to.z, -to.x);
            }
        }
    }
    for (int i = 0; i < Kinematics::kPoints && a.has_arms; ++i) {
        const size_t lo = size_t(std::max(0, i - 1)), hi = size_t(std::min(Kinematics::kPoints - 1, i + 1));
        const double over = double(hi - lo) * k.step;
        const V3 below{0, -double(a.tyre.radius), 0};
        const V3 moved = center[hi] - center[lo], turned_by = between(up_at[lo], up_at[hi]) * below - below;
        // (none where the linkage is held at its end)
        if (std::fabs(moved.y) < 0.5 * over) continue;
        k.out[size_t(i)] = std::clamp(-(moved.x + turned_by.x) / over, -0.6, 0.6);
        k.ahead[size_t(i)] = std::clamp((moved.z + turned_by.z) / over, -0.6, 0.6);
        k.ahead_driven[size_t(i)] = std::clamp(moved.z / over, -0.6, 0.6);
    }
    return k;
}

std::optional<std::map<std::string, std::string>> car_data_files(const std::string& folder) {
    if (const auto pack = gt3r::read_host_file(folder + "/data.acd")) {
        try {
            return ac::read_acd(*pack, ac::acd_key(base_name(folder)));
        } catch (const std::exception&) {
        }
    }
    const std::string dir = folder + "/data";
    if (!gt3r::host_is_directory(dir)) return std::nullopt;
    std::map<std::string, std::string> out;
    for (const gt3r::HostDirEntry& e : gt3r::host_dir_entries(dir)) {
        if (e.dir) continue;
        if (const auto bytes = gt3r::read_host_file(dir + "/" + e.name))
            out[e.name] = std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    }
    return out;
}

CarSpec read_car_spec(const std::map<std::string, std::string>& data, const std::string& name) {
    CarSpec c;
    c.name = name;
    Files files;
    for (const auto& [n, text] : data) files.by_name[lower(n)] = text;
    auto ini_of = [&](const char* file) {
        const std::string* text = files.find(file);
        if (!text) c.notes.push_back(std::string(file) + " missing");
        return ac::AcIni::parse(text ? *text : std::string());
    };

    {
        const ac::AcIni ini = ini_of("car.ini");
        const Reader r{ini, "car.ini", c.notes};
        r.get("BASIC", "TOTALMASS", c.mass);
        if (const auto v = ini.vec3("BASIC", "INERTIA")) c.inertia_box = *v;
        if (const auto v = ini.vec3("BASIC", "GRAPHICS_OFFSET")) c.graphics_offset = *v;
        r.opt("BASIC", "GRAPHICS_PITCH_ROTATION", c.graphics_pitch);
        r.get("CONTROLS", "STEER_LOCK", c.steer_lock);
        r.get("CONTROLS", "STEER_RATIO", c.steer_ratio);
        // Negative in 32 of the install's 178 cars (the GTA's -16): the game turns the wheels by its size
        // (docs/formats/assetto_corsa.md).
        float rod = 0;
        r.opt("CONTROLS", "LINEAR_STEER_ROD_RATIO", rod);
        c.steer_rack = std::fabs(c.steer_ratio) > 0.1f ? rod * c.steer_lock / c.steer_ratio : 0;
        c.steer_ratio = std::abs(c.steer_ratio);
        r.opt("FUEL", "FUEL", c.fuel);
    }
    {
        const ac::AcIni ini = ini_of("suspensions.ini");
        const Reader r{ini, "suspensions.ini", c.notes};
        r.get("BASIC", "WHEELBASE", c.wheelbase);
        r.get("BASIC", "CG_LOCATION", c.cg_front);
        read_axle(r, "FRONT", c.front);
        read_axle(r, "REAR", c.rear);
        r.opt("ARB", "FRONT", c.front.arb);
        r.opt("ARB", "REAR", c.rear.arb);
    }
    {
        const ac::AcIni ini = ini_of("tyres.ini");
        const Reader r{ini, "tyres.ini", c.notes};
        const int compound = int(ini.number("COMPOUND_DEFAULT", "INDEX", 0));
        const std::string suffix = compound > 0 ? "_" + std::to_string(compound) : "";
        const bool has = ini.has("FRONT" + suffix) && ini.has("REAR" + suffix);
        read_tyre(r, has ? "FRONT" + suffix : "FRONT", c.front.tyre);
        read_tyre(r, has ? "REAR" + suffix : "REAR", c.rear.tyre);
        for (const auto& [axle, name] : {std::pair{&c.front, "THERMAL_FRONT"}, std::pair{&c.rear, "THERMAL_REAR"}})
            if (const auto curve = ini.get(has ? name + suffix : name, "PERFORMANCE_CURVE"); curve && files.find(*curve))
                axle->tyre.performance = lut_file(files, curve, c.notes);
    }
    {
        const ac::AcIni ini = ini_of("engine.ini");
        const Reader r{ini, "engine.ini", c.notes};
        c.torque = lut_file(files, ini.get("HEADER", "POWER_CURVE"), c.notes);
        if (c.torque.empty()) c.notes.push_back("no torque table");
        if (files.find("throttle.lut")) c.throttle = lut_file(files, std::string("throttle.lut"), c.notes);
        r.get("ENGINE_DATA", "INERTIA", c.engine_inertia);
        r.get("ENGINE_DATA", "MINIMUM", c.idle_rpm);
        r.get("ENGINE_DATA", "LIMITER", c.limiter_rpm);
        r.opt("COAST_REF", "RPM", c.coast_rpm);
        r.opt("COAST_REF", "TORQUE", c.coast_torque);
        r.opt("COAST_REF", "NON_LINEARITY", c.coast_non_linearity);
        for (const std::string& s : ini.sections_starting("TURBO_")) {
            TurboSpec t;
            r.get(s, "MAX_BOOST", t.max_boost);
            r.opt(s, "WASTEGATE", t.wastegate);
            r.get(s, "REFERENCE_RPM", t.reference_rpm);
            r.opt(s, "LAG_UP", t.lag_up);
            r.opt(s, "LAG_DN", t.lag_down);
            r.opt(s, "GAMMA", t.gamma);
            c.turbos.push_back(t);
        }
    }
    {
        const ac::AcIni ini = ini_of("drivetrain.ini");
        const Reader r{ini, "drivetrain.ini", c.notes};
        const std::string type = ini.get("TRACTION", "TYPE").value_or("RWD");
        c.drive = type == "FWD" ? CarSpec::Drive::Fwd : type == "AWD2" ? CarSpec::Drive::Awd2 : type.rfind("AWD", 0) == 0 ? CarSpec::Drive::Awd : CarSpec::Drive::Rwd;
        // In percent: the install's run from 1 (a Gallardo's) to 98 (an A1's), 50 even.
        float front = c.awd_front_share * 100;
        r.opt("AWD", "FRONT_SHARE", front);
        c.awd_front_share = std::clamp(front / 100, 0.0f, 1.0f);
        const int count = int(ini.number("GEARS", "COUNT", 0));
        for (int g = 1; g <= count; ++g)
            if (const auto v = ini.number("GEARS", "GEAR_" + std::to_string(g))) c.gears.push_back(*v);
        if (c.gears.empty()) c.notes.push_back("drivetrain.ini: no gears");
        r.get("GEARS", "GEAR_R", c.reverse);
        r.get("GEARS", "FINAL", c.final_drive);
        auto diff = [&](const std::string& section, const std::string& prefix, DiffSpec& d) {
            r.opt(section, (prefix + "POWER").c_str(), d.power);
            r.opt(section, (prefix + "COAST").c_str(), d.coast);
            r.opt(section, (prefix + "PRELOAD").c_str(), d.preload);
        };
        if (c.drive == CarSpec::Drive::Awd || c.drive == CarSpec::Drive::Awd2) {
            const std::string s = c.drive == CarSpec::Drive::Awd ? "AWD" : "AWD2";
            diff(s, "FRONT_DIFF_", c.diff_front);
            diff(s, "REAR_DIFF_", c.diff_rear);
            if (c.drive == CarSpec::Drive::Awd) diff("AWD", "CENTRE_DIFF_", c.diff_centre);
            r.opt("AWD2", "CENTRE_RAMP_TORQUE", c.centre_ramp_torque);
            r.opt("AWD2", "CENTRE_MAX_TORQUE", c.centre_max_torque);
        } else {
            diff("DIFFERENTIAL", "", c.drive == CarSpec::Drive::Fwd ? c.diff_front : c.diff_rear);
        }
        r.opt("CLUTCH", "MAX_TORQUE", c.clutch_max_torque);
        r.opt("GEARBOX", "INERTIA", c.gearbox_inertia);
        auto seconds = [&](const std::string& section, const char* key, float& to) {
            if (const auto v = ini.number(section, key)) to = std::clamp(*v / 1000, 0.0f, 5.0f);
        };
        seconds("GEARBOX", "CHANGE_UP_TIME", c.shift.up_time);
        seconds("GEARBOX", "CHANGE_DN_TIME", c.shift.down_time);
        seconds("GEARBOX", "AUTO_CUTOFF_TIME", c.shift.cut_time);
        auto points = [&](const std::string& section, std::array<float, 3>& at) {
            if (!ini.number(section, "POINT_2")) return false;
            for (int i = 0; i < 3; ++i) {
                seconds(section, ("POINT_" + std::to_string(i)).c_str(), at[size_t(i)]);
                if (i > 0) at[size_t(i)] = std::max(at[size_t(i)], at[size_t(i - 1)]);
            }
            return true;
        };
        auto profile = [&](const char* key, ShiftSpec::Profile& p) {
            const std::string name = ini.get("AUTOCLUTCH", key).value_or("NONE");
            p.on = name != "NONE" && points(name, p.at);
        };
        profile("UPSHIFT_PROFILE", c.shift.clutch_up);
        profile("DOWNSHIFT_PROFILE", c.shift.clutch_down);
        c.shift.clutch_always = ini.number("AUTOCLUTCH", "FORCED_ON", 0) != 0;
        c.shift.blip_always = ini.number("AUTOBLIP", "ELECTRONIC", 0) != 0;
        if (points("AUTOBLIP", c.shift.blip)) r.opt("AUTOBLIP", "LEVEL", c.shift.blip_level);
        r.opt("AUTOCLUTCH", "MIN_RPM", c.autoclutch_min_rpm);
        r.opt("AUTOCLUTCH", "MAX_RPM", c.autoclutch_max_rpm);
        r.opt("AUTO_SHIFTER", "UP", c.shift_up_rpm);
        r.opt("AUTO_SHIFTER", "DOWN", c.shift_down_rpm);
    }
    {
        const ac::AcIni ini = ini_of("brakes.ini");
        const Reader r{ini, "brakes.ini", c.notes};
        r.get("DATA", "MAX_TORQUE", c.brake_max_torque);
        r.get("DATA", "FRONT_SHARE", c.brake_front_share);
        r.opt("DATA", "HANDBRAKE_TORQUE", c.handbrake_torque);
    }
    if (files.find("electronics.ini")) {
        const ac::AcIni ini = ini_of("electronics.ini");
        const Reader r{ini, "electronics.ini", c.notes};
        auto aid = [&](const char* section, AidSpec& a) {
            if (!ini.has(section)) return;
            float present = 0, active = 0;
            r.opt(section, "PRESENT", present);
            r.opt(section, "ACTIVE", active);
            a.listed = true, a.present = present != 0, a.active = active != 0;
            r.opt(section, "SLIP_RATIO_LIMIT", a.slip_ratio_limit);
            r.opt(section, "RATE_HZ", a.rate_hz);
            r.opt(section, "MIN_SPEED_KMH", a.min_speed_kmh);
            const std::optional<std::string> curve = ini.get(section, "CURVE");
            if (curve && !curve->empty())
                for (const auto& [level, limit] : lut_file(files, curve, c.notes)) a.levels.push_back(limit);
        };
        aid("ABS", c.abs);
        aid("TRACTION_CONTROL", c.traction_control);
        if (ini.has("EDL")) {
            c.edl.on = ini.number("EDL", "PRESENT", 0) != 0 && ini.number("EDL", "ACTIVE", 0) != 0;
            auto side = [&](const std::string& way, EdlSpec::Side& s) {
                r.opt("EDL", ("DEAD_ZONE_" + way).c_str(), s.dead_zone);
                r.opt("EDL", ("MAX_SPIN_" + way).c_str(), s.max_spin);
                r.opt("EDL", ("BRAKE_TORQUE_" + way).c_str(), s.torque);
            };
            side("POWER", c.edl.power), side("COAST", c.edl.coast);
        }
    }
    {
        const ac::AcIni ini = ini_of("aero.ini");
        const Reader r{ini, "aero.ini", c.notes};
        for (const std::string& s : ini.sections_starting("WING_")) {
            WingSpec w;
            w.name = ini.get(s, "NAME").value_or(s);
            r.get(s, "CHORD", w.chord);
            r.get(s, "SPAN", w.span);
            r.opt(s, "ANGLE", w.angle);
            r.opt(s, "CL_GAIN", w.cl_gain);
            r.opt(s, "CD_GAIN", w.cd_gain);
            if (const auto p = ini.vec3(s, "POSITION")) w.position = *p;
            w.cl = lut_file(files, ini.get(s, "LUT_AOA_CL"), c.notes);
            w.cd = lut_file(files, ini.get(s, "LUT_AOA_CD"), c.notes);
            c.wings.push_back(std::move(w));
        }
    }
    // The fuel: its mass at the tank, so the center of gravity (the origin of every place in the files) moves toward it.
    if (const float fuel = std::max(0.0f, c.fuel) * kFuelDensity; fuel > 0) {
        const auto tank = ini_of("car.ini").vec3("FUELTANK", "POSITION").value_or(std::array<float, 3>{});
        const float total = c.mass + fuel;
        const std::array<float, 3> d{tank[0] * fuel / total, tank[1] * fuel / total, tank[2] * fuel / total};
        c.mass = total;
        c.cg_front += d[2] / std::max(0.1f, c.wheelbase);
        c.front.basey -= d[1], c.rear.basey -= d[1];
        for (size_t a = 0; a < 3; ++a) {
            c.graphics_offset[a] -= d[a];
            for (WingSpec& wing : c.wings) wing.position[a] -= d[a];
        }
    }
    // The steering by its own rods where the files give them: the ratio then what they come to.
    if (c.steer_rack != 0) {
        const Kinematics k = suspension_kinematics(c.front, c.steer_rack);
        const double to_left = (k.heading_at(0, c.steer_rack, true) + k.heading_at(0, c.steer_rack, false)) / 2;
        if (k.tie && std::fabs(to_left) > 0.02) {
            if (to_left < 0) c.steer_rack = -c.steer_rack;
            c.steer_ratio = float(c.steer_lock / (std::fabs(to_left) * 180 / kPi));
        } else c.steer_rack = 0;
    }
    // (the model's origin is on the ground)
    const float w = c.inertia_box[0] / 2, l = c.inertia_box[2] / 2, y = c.graphics_offset[1];
    for (int i = 0; i < 8; ++i) c.hull.push_back({i & 1 ? w : -w, i & 2 ? y + std::max(c.inertia_box[1], 0.5f) : y + 0.15f, c.graphics_offset[2] + (i & 4 ? l : -l)});
    return c;
}

bool set_car_hull(CarSpec& spec, ByteSpan collider) {
    std::vector<std::array<float, 3>> all;
    try {
        const ac::Kn5 k = ac::Kn5::parse(collider, false);
        for (size_t i = 0; i < k.nodes.size(); ++i) {
            if (k.nodes[i].vertices.empty()) continue;
            const std::array<float, 16> m = k.world(int(i));
            for (const ac::Kn5::Vertex& v : k.nodes[i].vertices) {
                std::array<float, 3> p{};
                for (size_t a = 0; a < 3; ++a) p[a] = v.pos[0] * m[a] + v.pos[1] * m[4 + a] + v.pos[2] * m[8 + a] + m[12 + a] + spec.graphics_offset[a];
                all.push_back(p);
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    // The outermost in directions all round: a few dozen, however fine the file's mesh.
    std::vector<std::array<float, 3>> hull;
    for (int up = -2; up <= 2; ++up)
        for (int round = 0; round < 16; ++round) {
            const float tilt = float(up) * 0.7853982f, turn = float(round) * 0.3926991f;
            const float d[3] = {std::cos(tilt) * std::cos(turn), std::sin(tilt), std::cos(tilt) * std::sin(turn)};
            auto out = [&](const std::array<float, 3>& p) { return p[0] * d[0] + p[1] * d[1] + p[2] * d[2]; };
            const auto p = std::max_element(all.begin(), all.end(), [&](const auto& a, const auto& b) { return out(a) < out(b); });
            if (p != all.end() && std::find(hull.begin(), hull.end(), *p) == hull.end()) hull.push_back(*p);
        }
    if (hull.size() < 4) return false;
    std::swap(spec.hull, hull);
    const CarReach r = car_reach(spec);
    if (r.side > 0.3 && r.front + r.back > 1 && r.front + r.back < 20 && r.side < 5) return true;
    std::swap(spec.hull, hull); // (flat, or of some other size than a car's)
    return false;
}

void read_car_hull(CarSpec& spec, const std::string& folder) {
    if (const auto file = gt3r::read_host_file(folder + "/collider.kn5")) set_car_hull(spec, *file);
}

CarReach car_reach(const CarSpec& spec) {
    CarReach r;
    for (const auto& p : spec.hull) r.front = std::max(r.front, double(p[2])), r.back = std::max(r.back, -double(p[2])), r.side = std::max(r.side, std::fabs(double(p[0])));
    return r;
}

} // namespace openac::sim
