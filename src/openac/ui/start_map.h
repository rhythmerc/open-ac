#pragma once
// <start-map>: the launcher's drawing of a layout (hud::TrackMap, as the HUD's map has it: the world's -Z up) fitted to
// the element's box, the start line as a tick across it and a dot where the car starts. Styled with RCSS: `color` (the
// line and the tick), `start-dot-color`, `start-rim-color`.

#include <RmlUi/Core/Element.h>

#include <array>
#include <memory>
#include <optional>

namespace openac::hud {
struct TrackMap;
}

namespace openac::ui {

class StartMapElement final : public Rml::Element {
public:
    explicit StartMapElement(const Rml::String& tag) : Rml::Element(tag) {}
    static void register_element();
    // The layout (null: nothing is drawn) and the car's place on it (x and z, m).
    void set(std::shared_ptr<const hud::TrackMap> map, std::optional<std::array<float, 2>> car);

protected:
    void OnRender() override;

private:
    std::shared_ptr<const hud::TrackMap> map_;
    std::optional<std::array<float, 2>> car_;
};

} // namespace openac::ui
