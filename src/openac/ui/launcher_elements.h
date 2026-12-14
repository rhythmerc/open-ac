#pragma once
// What the launcher's Mode screen draws itself (assets/launcher):
// - <ruler at ticks major day-from day-to>: an amount's gauge, a hairline with ticks and a needle (docs/DESIGN.md
//   "Controls"): `ticks` marks evenly across it (21), every `major`th taller (5), lit up to `at` (a share 0..1) along
//   with the line, and the needle at `at`. With `day-from` and `day-to` (shares) it is the day's strip instead: the line
//   solid between them (the sun up) and dotted outside, the marks lit between them, nothing filled. Its ends are 7 dp in
//   from the element's, where a slider's bar of 14 dp has its middle at either end. Styled with `color` (the line's
//   lit part), `ruler-track-color`, `ruler-tick-color`, `ruler-lit-color` and `ruler-needle-color`.
// - <line-icon name>: a small drawing in strokes, 24 units a side fitted to the element: "hotlap" (a stopwatch), "race"
//   (a flag), "freeroam" (a road), "rain", "storm", "clouds", "fog", "sun", "moon", "clock", "car" (traffic). In `color`; the
//   stroke's width `icon-stroke` units (1.75).

#include <RmlUi/Core/Element.h>

#include <string>

namespace openac::ui {

class RulerElement final : public Rml::Element {
public:
    explicit RulerElement(const Rml::String& tag) : Rml::Element(tag) {}

protected:
    void OnRender() override;
    void OnAttributeChange(const Rml::ElementAttributes& changed) override;
};

class LineIconElement final : public Rml::Element {
public:
    explicit LineIconElement(const Rml::String& tag) : Rml::Element(tag) {}

protected:
    void OnRender() override;
    void OnAttributeChange(const Rml::ElementAttributes& changed) override;
};

void register_launcher_elements();

// Whether `name` is one of <line-icon>'s drawings.
bool has_line_icon(const std::string& name);

} // namespace openac::ui
