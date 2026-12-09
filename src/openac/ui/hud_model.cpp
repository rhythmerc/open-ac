#include "openac/ui/hud_model.h"

#include <algorithm>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataVariable.h>
#include <RmlUi/Core/Log.h>

namespace openac::ui {

// A setting's value, as it is (a bool, number or string).
class HudModel::VariantDefinition final : public Rml::VariableDefinition {
public:
    VariantDefinition() : Rml::VariableDefinition(Rml::DataVariableType::Scalar) {}
    bool Get(void* ptr, Rml::Variant& variant) override {
        variant = *static_cast<Rml::Variant*>(ptr);
        return true;
    }
};

// `settings`: a struct whose members are the module's settings, by id.
class HudModel::SettingsDefinition final : public Rml::VariableDefinition {
public:
    explicit SettingsDefinition(VariantDefinition* item) : Rml::VariableDefinition(Rml::DataVariableType::Struct), item_(item) {}
    Rml::DataVariable Child(void* ptr, const Rml::DataAddressEntry& address) override {
        auto& values = *static_cast<std::map<std::string, Rml::Variant>*>(ptr);
        const auto it = values.find(address.name);
        if (it == values.end()) {
            Rml::Log::Message(Rml::Log::LT_WARNING, "the module has no setting '%s'", address.name.c_str());
            return {};
        }
        return Rml::DataVariable(item_, &it->second);
    }

private:
    VariantDefinition* item_;
};

HudModel::HudModel()
    : variant_definition_(std::make_unique<VariantDefinition>()),
      settings_definition_(std::make_unique<SettingsDefinition>(variant_definition_.get())) {}

namespace {

std::map<const Rml::Context*, HudModel*>& models() {
    static std::map<const Rml::Context*, HudModel*> m;
    return m;
}

double number(const Rml::VariantList& a, size_t i, double fallback = 0) {
    return i < a.size() ? a[i].Get<double>(fallback) : fallback;
}

} // namespace

const std::set<std::string>& HudModel::namespaces() {
    static const std::set<std::string> names{"session", "lap", "timing", "delta", "car", "inputs", "track", "units", "frame"};
    return names;
}

std::unique_ptr<HudModel> HudModel::create(Rml::Context* context) {
    Rml::DataModelConstructor c = context ? context->CreateDataModel("hud") : Rml::DataModelConstructor{};
    if (!c) {
        Rml::Log::Message(Rml::Log::LT_ERROR, "the HUD's data model cannot be made");
        return nullptr;
    }
    std::unique_ptr<HudModel> m(new HudModel);
    m->context_ = context;
    hud::Snapshot& s = m->s_;
    using namespace openac::hud;
    if (auto h = c.RegisterStruct<SessionValues>()) {
        h.RegisterMember("kind", &SessionValues::kind), h.RegisterMember("track", &SessionValues::track);
        h.RegisterMember("layout", &SessionValues::layout), h.RegisterMember("car", &SessionValues::car);
        h.RegisterMember("time_left", &SessionValues::time_left);
    }
    if (auto h = c.RegisterStruct<LapValues>()) {
        h.RegisterMember("number", &LapValues::number), h.RegisterMember("time", &LapValues::time);
        h.RegisterMember("valid", &LapValues::valid), h.RegisterMember("invalid_reason", &LapValues::invalid_reason);
        h.RegisterMember("out_lap", &LapValues::out_lap), h.RegisterMember("distance", &LapValues::distance);
    }
    if (auto h = c.RegisterStruct<SectorValues>()) {
        h.RegisterMember("time", &SectorValues::time), h.RegisterMember("delta", &SectorValues::delta);
        h.RegisterMember("state", &SectorValues::state);
    }
    c.RegisterArray<std::vector<SectorValues>>();
    if (auto h = c.RegisterStruct<TimingValues>()) {
        h.RegisterMember("best", &TimingValues::best), h.RegisterMember("last", &TimingValues::last);
        h.RegisterMember("last_valid", &TimingValues::last_valid), h.RegisterMember("sectors", &TimingValues::sectors);
        h.RegisterMember("new_best", &TimingValues::new_best), h.RegisterMember("best_gain", &TimingValues::best_gain);
    }
    if (auto h = c.RegisterStruct<DeltaValues>()) {
        h.RegisterMember("known", &DeltaValues::known), h.RegisterMember("seconds", &DeltaValues::seconds);
        h.RegisterMember("trend", &DeltaValues::trend);
    }
    if (auto h = c.RegisterStruct<CarValues>()) {
        h.RegisterMember("speed", &CarValues::speed), h.RegisterMember("gear", &CarValues::gear);
        h.RegisterMember("rpm", &CarValues::rpm), h.RegisterMember("shift_rpm", &CarValues::shift_rpm);
        h.RegisterMember("limit_rpm", &CarValues::limit_rpm), h.RegisterMember("shift_lights", &CarValues::shift_lights);
        h.RegisterMember("limiter", &CarValues::limiter);
    }
    if (auto h = c.RegisterStruct<InputValues>()) {
        h.RegisterMember("throttle", &InputValues::throttle), h.RegisterMember("brake", &InputValues::brake);
        h.RegisterMember("clutch", &InputValues::clutch), h.RegisterMember("steer", &InputValues::steer);
        h.RegisterMember("lock", &InputValues::lock), h.RegisterMember("spin", &InputValues::spin);
    }
    if (auto h = c.RegisterStruct<TrackValues>()) {
        h.RegisterMember("position", &TrackValues::position), h.RegisterMember("sectors", &TrackValues::sectors);
        h.RegisterMember("mapped", &TrackValues::mapped);
    }
    if (auto h = c.RegisterStruct<UnitValues>()) {
        h.RegisterMember("speed", &UnitValues::speed), h.RegisterMember("decimal", &UnitValues::decimal);
    }
    if (auto h = c.RegisterStruct<FrameValues>()) {
        h.RegisterMember("known", &FrameValues::known), h.RegisterMember("rate", &FrameValues::rate);
        h.RegisterMember("update", &FrameValues::update), h.RegisterMember("record", &FrameValues::record);
        h.RegisterMember("panel", &FrameValues::panel);
    }
    if (auto h = c.RegisterStruct<StandingValues>()) {
        h.RegisterMember("position", &StandingValues::position), h.RegisterMember("car", &StandingValues::car);
        h.RegisterMember("interval", &StandingValues::interval), h.RegisterMember("laps_down", &StandingValues::laps_down);
        h.RegisterMember("lap", &StandingValues::lap);
        h.RegisterMember("me", &StandingValues::me), h.RegisterMember("near", &StandingValues::near);
        h.RegisterMember("gap_before", &StandingValues::gap_before), h.RegisterMember("finished", &StandingValues::finished);
    }
    c.RegisterArray<std::vector<StandingValues>>();
    if (auto h = c.RegisterStruct<RaceValues>()) {
        h.RegisterMember("active", &RaceValues::active), h.RegisterMember("phase", &RaceValues::phase);
        h.RegisterMember("lights", &RaceValues::lights), h.RegisterMember("position", &RaceValues::position);
        h.RegisterMember("cars", &RaceValues::cars), h.RegisterMember("lap", &RaceValues::lap), h.RegisterMember("laps", &RaceValues::laps);
        h.RegisterMember("final_lap", &RaceValues::final_lap), h.RegisterMember("change", &RaceValues::change);
        h.RegisterMember("finished", &RaceValues::finished), h.RegisterMember("finish_shown", &RaceValues::finish_shown);
        h.RegisterMember("winner_gap", &RaceValues::winner_gap), h.RegisterMember("winner_laps", &RaceValues::winner_laps);
        h.RegisterMember("alongside", &RaceValues::alongside), h.RegisterMember("standings", &RaceValues::standings);
    }
    c.Bind("session", &s.session), c.Bind("lap", &s.lap), c.Bind("timing", &s.timing), c.Bind("delta", &s.delta);
    c.Bind("car", &s.car), c.Bind("inputs", &s.inputs), c.Bind("track", &s.track), c.Bind("units", &s.units);
    c.Bind("frame", &s.frame), c.Bind("race", &s.race);
    c.BindCustomDataVariable("settings", Rml::DataVariable(m->settings_definition_.get(), &m->settings_));

    // The transforms: the value, then the arguments in brackets. Text in the player's units, which they read here.
    HudModel* self = m.get();
    c.RegisterTransformFunc("laptime", [self](const Rml::VariantList& a) -> Rml::Variant {
        return Rml::Variant(hud::laptime_text(number(a, 0), self->s_.units.decimal));
    });
    c.RegisterTransformFunc("signed", [self](const Rml::VariantList& a) -> Rml::Variant {
        return Rml::Variant(hud::signed_text(number(a, 0), int(number(a, 1, 3)), self->s_.units.decimal));
    });
    c.RegisterTransformFunc("speed", [self](const Rml::VariantList& a) -> Rml::Variant {
        return Rml::Variant(hud::speed_text(number(a, 0), self->s_.units.speed));
    });
    c.RegisterTransformFunc("gear", [](const Rml::VariantList& a) -> Rml::Variant {
        return Rml::Variant(hud::gear_text(int(number(a, 0))));
    });
    c.RegisterTransformFunc("delta_fraction", [](const Rml::VariantList& a) -> Rml::Variant {
        return Rml::Variant(hud::delta_fraction(number(a, 0), number(a, 1, 1)));
    });
    c.RegisterTransformFunc("percent", [](const Rml::VariantList& a) -> Rml::Variant {
        return Rml::Variant(hud::percent_text(number(a, 0)));
    });
    c.RegisterTransformFunc("integer", [self](const Rml::VariantList& a) -> Rml::Variant {
        return Rml::Variant(hud::integer_text(number(a, 0), self->s_.units.decimal));
    });
    m->handle_ = c.GetModelHandle();
    models()[context] = m.get();
    return m;
}

HudModel* HudModel::of(const Rml::Context* context) {
    const auto it = models().find(context);
    return it == models().end() ? nullptr : it->second;
}

HudModel::~HudModel() {
    if (context_) context_->RemoveDataModel("hud"), models().erase(context_);
}

void HudModel::set_settings(const std::vector<hud::Setting>& declared, const json::Value& values) {
    // The same keys as before keep their map entries (bindings point at them); new ones are added.
    for (const hud::Setting& d : declared) {
        const json::Value& given = values[d.id];
        const bool option = d.type != "enum" || std::find(d.options.begin(), d.options.end(), given.as_string()) != d.options.end();
        const json::Value& v = given.type() == d.value.type() && option ? given : d.value;
        Rml::Variant value;
        if (v.is_bool()) value = v.as_bool();
        else if (v.is_number()) value = d.max > d.min ? std::clamp(v.as_number(), d.min, d.max) : v.as_number();
        else value = Rml::String(v.as_string());
        settings_[d.id] = value;
    }
    if (handle_) handle_.DirtyVariable("settings");
}

void HudModel::update(const hud::Snapshot& s, const std::set<std::string>* only) {
    const auto take = [&](const char* name, auto& mine, const auto& theirs) {
        if (only && !only->count(name)) return;
        if (mine == theirs) return;
        mine = theirs;
        handle_.DirtyVariable(name);
    };
    // The units first, whatever the modules read: the transforms' text follows them.
    if (!(s_.units == s.units)) {
        s_.units = s.units;
        handle_.DirtyAllVariables();
    }
    take("session", s_.session, s.session), take("lap", s_.lap, s.lap), take("timing", s_.timing, s.timing);
    take("delta", s_.delta, s.delta), take("car", s_.car, s.car), take("inputs", s_.inputs, s.inputs);
    take("track", s_.track, s.track), take("frame", s_.frame, s.frame);
    take("race", s_.race, s.race);
}

} // namespace openac::ui
