#pragma once
// An Assetto Corsa car's digital instruments (data/digital_instruments.ini) as gauges:
// bars of lamps, each lamp a node of the model shown from a value of the car's state on, and readouts written in the
// game's fonts (docs/formats/assetto_corsa.md "Instruments").

#include "openac/base/types.h"
#include "openac/formats/ac/ac_text.h"
#include "openac/formats/ac/picture.h"
#include "scene/model.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace openac::ac {

struct Instrument {
    std::string name;  // the gauge's name in the car file
    std::string input; // rpm, speed_kmh, speed_mph, fuel_l, water_c or gear; none: a fixed text
    // A bar: its lamps (the model's node names) and the value each is shown from, in order (hidden below it).
    std::vector<std::pair<std::string, float>> lamps;
    // An [LED_n]'s lamp, lit, has the material's emissive `emissive` and diffuse `diffuse` (< 0: its own); it blinks
    // `blink_hz` times a second from `blink_from` on.
    bool led = false;
    std::array<float, 3> emissive{};
    float diffuse = -1, blink_from = 0, blink_hz = 0;
    // A readout: the texts it can show (`layouts`, kDigit for a digit's place, any other character itself), written in
    // the font `font` on the node `parent`, the font's line `size` high (m) and standing on `position` in the node's
    // frame, in `color`, aligned left (-1), centred (0) or right (1). A number is written with `decimals` places after
    // its point, between `prefix` and `postfix`.
    std::vector<std::string> layouts;
    std::string parent, font;
    std::array<float, 3> position{};
    float size = 0.01f;
    std::array<u8, 3> color{255, 255, 255};
    int align = 0;
    int decimals = 0;
    std::string prefix, postfix;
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
// by file name. A section whose OBJECT_NAME is empty names the SDK guide's node for it: ARROW_RPM, ARROW_SPEED,
// ARROW_TURBO, ARROW_FUEL, ARROW_WATER_TEMP.
std::vector<Needle> read_analog_instruments(const AcIni& ini, const std::map<std::string, std::string>& files,
                                            std::vector<std::string>& notes);

// The instruments the file describes, with a note for each part not read.
inline constexpr char kDigit = '\x01'; // a digit's place in a readout's layout
std::vector<Instrument> read_digital_instruments(const AcIni& ini, std::vector<std::string>& notes);

// A font of the game's (content/fonts/<name>.txt and its picture): the characters from ' ' to '~' side by side in one
// row of `strip`, each from `u[c - ' ']` across the picture (0..1) to the next one's start; drawn where the picture is
// bright (white on black). The font's line is the picture's height.
struct ReadoutFont {
    Picture strip;
    std::vector<float> u;
    float width(char c) const; // a character's share of the picture's width (0: not in the font)
};
ReadoutFont read_readout_font(const std::string& text, Picture strip);
// A TrueType font drawn into the same form (for a readout whose font the game does not have).
ReadoutFont readout_font_from_ttf(ByteSpan ttf);

// A readout's glyphs, one mesh each: for each layout, for each of its places, the digits 0 to 9 at a digit's place,
// else its character; `first[layout][place]` the place's first mesh (-1: a character the font lacks). Each glyph a
// quad facing the viewer in the frame given (`origin` where the text stands; `right`, `up` unit vectors, the viewer
// on the side of right x up), as wide as its share of the font's picture, the line `in.size` high; the layout's text
// starts, centres or ends at the origin as `in.align` says.
struct Readout {
    gt3r::scene::Model model;
    std::vector<std::vector<int>> first;
};
Readout readout_model(const Instrument& in, const ReadoutFont& font, const std::array<float, 3>& origin,
                      const std::array<float, 3>& right, const std::array<float, 3>& up);
// What the readout writes for `value`: a gear as R, N, 1, ...; a number with its decimals between its prefix and
// postfix, the whole part cut to its last places when longer than the readout; a fixed text itself.
std::string readout_text(const Instrument& in, double value);
// `shown` (one per mesh of the readout) set to draw `text`; false, nothing drawn, when no layout fits it.
bool readout_show(const Instrument& in, const std::vector<std::vector<int>>& first, const std::string& text,
                  std::vector<char>& shown); // (`first`: the readout's Readout::first)

} // namespace openac::ac
