#pragma once
// <hud-map>: the host's element that draws the layout's map (hud::TrackMap) in a module, from its context's `hud`
// model: the AI line seen from above (the world's -Z up), fitted to the element's box, as a thin line in a dark
// groove; the lap so far over it; the start line as a tick across it; the car as a dot. Styled with RCSS: `color`
// (the lap so far and the tick), `map-line-color`, `map-groove-color`, `map-car-color`, `map-car-rim-color`, and
// `opacity`. Widths are in dp, so they follow the module's scale. Reads `track.map`, `track.position`, `lap.out_lap`
// and `lap.distance`: a module with one reads `track` and `lap`. docs/HUD.md.

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>

#include <array>
#include <memory>

namespace openac::hud {
struct TrackMap;
}

namespace openac::ui {

class HudMapElement final : public Rml::Element {
public:
    explicit HudMapElement(const Rml::String& tag);
    // The element and its properties, into RmlUi: once each time it starts (ui::start).
    static void register_element();

protected:
    void OnRender() override;

private:
    void render_area(const hud::TrackMap& map); // an area's map (TrackMap::area), made each frame
    Rml::Geometry line_;           // the groove, the line and the start's tick: made again when what they hang on changes
    const hud::TrackMap* line_for_ = nullptr;
    std::array<float, 8> line_key_{}; // the box, dp, opacity and colors it was made for
};

} // namespace openac::ui
