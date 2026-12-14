#pragma once
// Rain as drops (docs/RAIN.md "Sound" and "Rain landing on the road far off"): its rate, the sizes its drops come in and how
// fast they land, which its sound and its splashes are made from.

namespace openac::light {

// The rain's rate, mm/h, for CSP's intensity (RainState::intensity; 0.1 a drizzle, 0.3 light rain, 0.5 heavy):
// 40 intensity^2 (0.4, 3.6 and 10 mm/h; the meteorological classes: light below 2.5, heavy above 7.6). Ours.
float rain_rate(float intensity);

// A drop's speed as it lands, m/s, by its diameter in mm (Atlas et al.'s fit to Gunn and Kinzer's measurements).
double fall_speed(double d);
// Marshall and Palmer: N(D) = 8000 exp(-lambda D) drops per m^3 per mm of diameter, lambda = 4.1 R^-0.21 per mm, for
// rain of `rate` mm/h.
double mp_lambda(double rate);
constexpr double kLargestDrop = 6; // mm: larger drops break up
// Drops landing a second on a square metre with a diameter of `least` mm and more, in rain of `rate` mm/h: the integral
// of N(D) v(D).
double drops_landing(double rate, double least);

// Rain landing on a wet road as the eyes' shader draws it past the splashes about the eyes (its rain_landing; docs/RAIN.md
// "Rain landing on the road far off"): each drop of 1.5 mm and more throws up a splash (a crown or a jet and drops),
// lit by the lamps from every side, and rings out over the water.
struct RainLanding {
    float at_once = 0;   // drops a square metre holds at once, ringing out (0: none)
    float life = 0.4f;   // seconds each rings out
    float splash = 0.25f; // the share of its life it splashes
    float light = 0;     // the lamps' light a splash throws back: as much as this many m^2 of white facing them
    float tilt = 0.2f;   // its ripple's tilt of the water's surface at most (of the normal, sideways)
    float radius = 0.07f; // its ripple's crest's radius at most, metres
    float cell = 0.1f;   // metres: the finest cells they are placed in, one at a time each
};
RainLanding rain_landing(float intensity);

} // namespace openac::light
