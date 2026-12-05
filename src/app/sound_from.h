#pragma once
// The car's sounds over a recorded drive (docs/SOUND.md, "Checking against the game"): the car's state each frame from
// a telemetry file (tools/ac-replay-sound.py --telemetry: the game's own values, by their names in its Python
// interface), turned into sound::CarSoundState and played through open-ac's sound into a WAV file, heard from the
// driver's seat, so the two can be compared on the same drive.

#include <string>

namespace openac::app {

struct SoundFromOptions {
    std::string telemetry; // the CSV file
    std::string car;       // the car's folder
    std::string out;       // the WAV file
    std::string trace;     // each event's gain each frame (sound::CarSound::trace); empty: none
    double start = 0;      // the wall clock (s) the output starts at; 0: the telemetry's first row
    double seconds = 0;    // how long; 0: to the telemetry's last row
    // The game's levels for the run ("engine=0,tyres=0": sound::CarSound::set_level), over cfg/audio.ini's.
    std::string levels;
    std::string held; // event parameters held ("air_pressure=1.0": sound::CarSound::held)
};

int sound_from(const SoundFromOptions& options);

} // namespace openac::app
