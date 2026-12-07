#pragma once
// The data model `hud` in an RmlUi context: the HUD API's values (hud::Snapshot) bound for a module's data bindings
// ({{ lap.time | laptime }}, data-if, data-class-*, data-style-*, data-for), and the HUD API's transforms. Made on a
// context before its documents are loaded; update() each displayed frame marks only the namespaces that changed, so
// RmlUi lays out again only what shows them.

#include "openac/hud/snapshot.h"

#include <RmlUi/Core/DataModelHandle.h>

#include <memory>
#include <set>
#include <string>

namespace Rml {
class Context;
}

namespace openac::ui {

class HudModel {
public:
    // Null (logged) when the context has a model of that name already. The model goes before its context.
    static std::unique_ptr<HudModel> create(Rml::Context* context);
    ~HudModel();
    HudModel(const HudModel&) = delete;
    HudModel& operator=(const HudModel&) = delete;

    // The frame's values. With `only` (namespace names), the others are left as they were: those no module reads.
    // The units are always taken.
    void update(const hud::Snapshot& s, const std::set<std::string>* only = nullptr);
    const hud::Snapshot& values() const { return s_; }

    // The namespaces of HUD API 1.0, as documents name them.
    static const std::set<std::string>& namespaces();

private:
    HudModel() = default;
    Rml::Context* context_ = nullptr;
    Rml::DataModelHandle handle_;
    hud::Snapshot s_;
};

} // namespace openac::ui
