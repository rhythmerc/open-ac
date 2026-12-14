#pragma once
// A car's headlamp beams (an enhancement: light::Look::headlamps; docs/LIGHTING.md "Headlamps"). AC draws a car's
// lamps lit (data/lights.ini) but they light nothing; here each car with its lights on also shines two spots ahead
// from its headlamps, in the lights' grid (render/lights.h) with the track's lamps.
#include "openac/formats/ac/car_lights.h"
#include "openac/light/look.h"
#include "openac/render/lights.h"

#include "scene/model.h"

#include <vector>

namespace openac::light {

// Where a car's headlamps shine from, in its model's frame (+z ahead, +x its left): one each side, at the front of
// the lamps of lights.ini ([LIGHT_n], whitish: no tail or indicator lamps) in its front quarter (`lamps_of`: per mesh
// of `model`, its lamps in `lamps`). One side found alone is mirrored; none found: a stand-in at the front of the
// model's box, 0.6 m up, 0.3 m in from each side.
std::vector<gt3r::render::Vec3> headlamp_places(const gt3r::scene::Model& model, const std::vector<std::vector<int>>& lamps_of,
                                                const std::vector<ac::CarLamp>& lamps);

// The beams of headlamps at `places` (headlamp_places) of a car placed at `at`, added to `out`: each lamp's low beam,
// and with `high` its high beam's spot after them. `merged`: one beam from between them, as bright as both (a car far
// off, where the two are not told apart).
void add_headlamp_beams(const std::vector<gt3r::render::Vec3>& places, const gt3r::render::Mat4& at, bool merged,
                        std::vector<render::Light>& out, bool high = false);

// The player's lamps as the driver switches them (a drive's Y): `lit`, its lights on (else off, its lamps dark); `beams`,
// the look's headlamps (Look::headlamps).
struct DriverLamps {
    bool lit = false;
    Look::Headlamps beams = Look::Headlamps::Off;
    bool operator==(const DriverLamps&) const = default;
};
// What the driver sees of them: off (not lit, or lit without beams: AC's own picture), on (low beams), high.
Look::Headlamps shown(const DriverLamps& l);
// The next step (off, on, high, off again): off to on lit with low beams, on to high, high to off with the lights off
// and the low beams kept for the next time they are lit (and for the other cars).
DriverLamps next(const DriverLamps& l);

} // namespace openac::light
