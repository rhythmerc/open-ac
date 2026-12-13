#pragma once
// The rain's sound (sound/rain_sound.h) heard alone, into WAV files, to listen to without a drive (docs/RAIN.md
// "Sound"):
//
//   open-ac --rain-sound-clips <folder>      a clip a scene: drizzle, light and heavy rain from outside and from inside a
//                                      parked car, a drive through it, rain coming on, and the wipers
//                                      (sound/wiper_sound.h) in a drizzle, light and heavy rain, on dry glass, and alone
//
// Not a drive: no window, no car, nothing else heard.

namespace openac::app {

int rain_sound_cli(int argc, char** argv);

} // namespace openac::app
