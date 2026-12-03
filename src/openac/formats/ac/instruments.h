#pragma once
// An Assetto Corsa car's digital instruments (data/digital_instruments.ini) as gauges:
// bars of lamps, each lamp a node of the model shown from a value of the car's state on, and readouts written in a
// font (docs/formats/assetto_corsa.md "Instruments").

#include "openac/base/types.h"
#include "openac/formats/ac/ac_text.h"
#include "scene/model.h"

#include <array>
#include <map>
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

// A needle (data/analog_instruments.ini): the node `node` (an ARROW_ null) turned about its own z axis (which points
// ahead) by `zero` + `step` x (value - `min_value`) degrees, the value held at `min_value` and above; by the table
// (value -> degrees) instead when there is one. `max_node`: a second needle that stays at the highest value reached.
struct Needle {
    std::string name;  // its section
    std::string input; // rpm, speed_kmh, boost_bar, fuel_l, water_c; none (a section kept for later): stays at its zero
    std::string node, max_node;
    float zero = 0, step = 0, min_value = 0;
    std::vector<std::pair<float, float>> table;
    float angle(float value) const; // degrees
};

// The needles the file describes, with a note for each part not read. `files`: the car's data files, for a table given
// by file name.
std::vector<Needle> read_analog_instruments(const AcIni& ini, const std::map<std::string, std::string>& files,
                                            std::vector<std::string>& notes);

// The instruments the file describes, with a note for each part not read.
inline constexpr char kReadoutGlyphs[] = "0123456789-NR"; // a readout's characters
inline constexpr int kReadoutGlyphCount = 13;

std::vector<Instrument> read_digital_instruments(const AcIni& ini, std::vector<std::string>& notes);

// A readout's glyphs, one mesh each, in this order: for each count of characters n from 1 to `in.digits`, for each
// place of n, the glyphs of kReadoutGlyphs, laid out as n characters are (readout_mesh finds one). Each glyph
// a quad facing the viewer: in the frame given (`origin` the text's anchor; `right`, `up` unit vectors, the viewer on
// the side of right x up). `font`: a TrueType font's bytes; its pictures the color given over a clear ground.
// The mesh of `readout_model` showing glyph `glyph` (an index into kReadoutGlyphs) at place `place` of a text `places`
// characters long.
inline size_t readout_mesh(int places, int place, int glyph) {
    return size_t((places * (places - 1) / 2 + place) * kReadoutGlyphCount + glyph);
}
gt3r::scene::Model readout_model(const Instrument& in, ByteSpan font, const std::array<float, 3>& origin, const std::array<float, 3>& right,
                           const std::array<float, 3>& up);

} // namespace openac::ac
