#include "openac/sim/car_spec.h"

#include "openac/formats/ac/acd.h"
#include "openac/formats/ac/ac_text.h"

#include "base/file.h"

#include <algorithm>
#include <cmath>
#include <cctype>

namespace openac::sim {

namespace {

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
    r.opt(section, "ROD_LENGTH", a.rod_length);
    r.opt(section, "HUB_MASS", a.hub_mass);
    read_spring(r, section, a);
    // The heave spring: its own keys, its bump stop's rate the corners' without one.
    const std::string heave = "HEAVE_" + section;
    a.has_heave = r.ini.has(heave);
    if (a.has_heave) {
        a.heave.bump_stop_rate = a.bump_stop_rate;
        read_spring(r, heave, a.heave);
    }
    r.opt(section, "STATIC_CAMBER", a.static_camber);
    r.opt(section, "TOE_OUT", a.toe_out);
    const auto top = r.ini.vec3(section, a.type == "STRUT" ? "STRUT_CAR" : "WBTYRE_TOP");
    const auto bottom = r.ini.vec3(section, "WBTYRE_BOTTOM");
    a.has_axis = (a.type == "DWB" || a.type == "STRUT") && top && bottom && (*top)[1] > (*bottom)[1];
    if (a.has_axis) a.axis_top = *top, a.axis_bottom = *bottom;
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
    }
    {
        const ac::AcIni ini = ini_of("engine.ini");
        const Reader r{ini, "engine.ini", c.notes};
        c.torque = lut_file(files, ini.get("HEADER", "POWER_CURVE"), c.notes);
        if (c.torque.empty()) c.notes.push_back("no torque table");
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
        c.drive = type == "FWD" ? CarSpec::Drive::Fwd : type.rfind("AWD", 0) == 0 ? CarSpec::Drive::Awd : CarSpec::Drive::Rwd;
        r.opt("AWD", "FRONT_SHARE", c.awd_front_share);
        if (c.awd_front_share > 1) c.awd_front_share /= 100; // (a share in percent)
        const int count = int(ini.number("GEARS", "COUNT", 0));
        for (int g = 1; g <= count; ++g)
            if (const auto v = ini.number("GEARS", "GEAR_" + std::to_string(g))) c.gears.push_back(*v);
        if (c.gears.empty()) c.notes.push_back("drivetrain.ini: no gears");
        r.get("GEARS", "GEAR_R", c.reverse);
        r.get("GEARS", "FINAL", c.final_drive);
        r.opt("DIFFERENTIAL", "POWER", c.diff_power);
        r.opt("DIFFERENTIAL", "COAST", c.diff_coast);
        r.opt("DIFFERENTIAL", "PRELOAD", c.diff_preload);
        r.opt("CLUTCH", "MAX_TORQUE", c.clutch_max_torque);
        r.opt("GEARBOX", "INERTIA", c.gearbox_inertia);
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
    return c;
}

} // namespace openac::sim
