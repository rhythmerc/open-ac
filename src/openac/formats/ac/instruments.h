#pragma once
// An Assetto Corsa car's digital instruments (data/digital_instruments.ini) as gauges:
// bars of lamps, each lamp a node of the model shown from a value of the car's state on, and readouts written in a
// font (docs/formats/assetto_corsa.md "Instruments").

#include "openac/base/types.h"
#include "openac/formats/ac/ac_text.h"
#include "scene/model.h"

#include <array>
#include <string>
#include <vector>

namespace openac::ac {

struct Instrument {
    std::string name;  // the gauge's name in the car file
    std::string input; // rpm, speed_kmh, speed_mph, fuel_l, water_c or gear
    // A bar: its lamps (the model's node names) and the value each is shown from, in order.
    std::vector<std::pair<std::string, float>> lamps;
    // A readout: written on the node `parent`, at `position` in its frame, `digits` places at most, characters `size`
    // high (m), in `color`, aligned left (-1), centred (0) or right (1).
    int digits = 0;
    std::string parent;
    std::array<float, 3> position{};
    float size = 0.01f;
    std::array<u8, 3> color{255, 255, 255};
    int align = 0;
};

// The instruments the file describes, with a note for each part not read.
inline constexpr char kReadoutGlyphs[] = "0123456789-NR"; // a readout's characters
inline constexpr int kReadoutGlyphCount = 13;

std::vector<Instrument> read_digital_instruments(const AcIni& ini, std::vector<std::string>& notes);

// A readout's glyphs, in the order a readout takes its parts: for each count of characters n from
// 1 to `in.digits`, for each place of n, the glyphs of kReadoutGlyphs, laid out as n characters are. Each glyph
// a quad facing the viewer: in the frame given (`origin` the text's anchor; `right`, `up` unit vectors, the viewer on
// the side of right x up). `font`: a TrueType font's bytes; its pictures the color given over a clear ground.
gt3r::scene::Model readout_model(const Instrument& in, ByteSpan font, const std::array<float, 3>& origin, const std::array<float, 3>& right,
                           const std::array<float, 3>& up);

} // namespace openac::ac
