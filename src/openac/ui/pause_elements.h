#pragma once
// What the pause screen draws itself (assets/pause):
// - <gauge-ticks min max at>: the marks behind a slider, lit up to its value. Styled with `color` (lit) and
//   `tick-rest-color`.
// - <lap-graph>: one lap against another along the lap (hud::lap_gap), time lost above a level line and time gained
//   below it, with a line at each split. Styled with `color` (the line), `graph-lost-color`, `graph-gained-color`,
//   `graph-level-color` and `graph-split-color`.

#include "openac/hud/lap_timer.h"

#include <RmlUi/Core/Element.h>

#include <vector>

namespace openac::ui {

class GaugeTicksElement final : public Rml::Element {
public:
    explicit GaugeTicksElement(const Rml::String& tag) : Rml::Element(tag) {}

protected:
    void OnRender() override;
};

class LapGraphElement final : public Rml::Element {
public:
    explicit LapGraphElement(const Rml::String& tag) : Rml::Element(tag) {}
    void set(std::vector<hud::LapGap> gap, std::vector<double> splits); // splits: 0..1 round the lap

protected:
    void OnRender() override;

private:
    std::vector<hud::LapGap> gap_;
    std::vector<double> splits_;
};

void register_pause_elements();

} // namespace openac::ui
