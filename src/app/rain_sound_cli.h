#pragma once
// The rain's sound (sound/rain_sound.h) heard alone, into WAV files, to listen to without a drive (docs/RAIN.md
// "Sound"):
//
//   open-ac --rain-sound-clips <folder>      a clip a scene: drizzle, light and heavy rain from outside and from inside a
//                                      parked car, a drive through it, rain coming on, and the wipers
//                                      (sound/wiper_sound.h) in a drizzle, light and heavy rain, on dry glass, and alone;
//                                      and the head turning in heavy rain (2 s ahead, to 90 degrees left over 2 s, held
//                                      2 s, back ahead over 2 s, to 90 right over 2 s, held 2 s), inside and outside, the
//                                      glass alone, the roof alone, and inside not placed by the head (as
//                                      --rain-sound-spatial off)
//
// Heard from the left seat of a car of typical size (sound::typical_cabin), its eyes at (0.37, 1.1, -0.2) in its frame.
//
// Not a drive: no window, no car, nothing else heard.

namespace openac::app {

int rain_sound_cli(int argc, char** argv);

// Thunder (sound/thunder.h) into WAV files, to listen to:
//
//   open-ac --thunder-clips <folder>   one strike each from 300 m (a crack) out to 15 km (a low rumble), to the ground
//                                      and within the clouds; and a minute of a storm at full and half strength (light/storm.h, seed 1)
//                                      heard from a car parked facing +z, each thunder its delay after its flash
int thunder_clips_cli(int argc, char** argv);

} // namespace openac::app
