#pragma once
// args.txt, the Quest app's arguments (android/README.md): the desktop app's, one a line, in the app's storage
// (/sdcard/Android/data/org.openac.app/files). The launcher, the pause screen and the debug panel leave the next drive and
// the headset's settings there; tools/quest.sh run writes the whole of it.

#include <string>
#include <vector>

namespace openac::app {

struct DriveOptions;
struct OtherCar;
struct HeadsetOptions;

// A file's lines that are not empty; none when it cannot be read.
std::vector<std::string> read_lines(const std::string& path);
std::string args_file(); // args.txt's path

// `lines` with the drive's arguments (track, layout, car, skin, weather, time, lighting, and with `place` where the car
// starts) those of `d` instead of any there.
std::vector<std::string> with_drive(const std::vector<std::string>& lines, const DriveOptions& d, bool place);
// The look's lines among `lines` (--preset, then each switch's own; the rain's) read into `d`, as the command line reads
// them; those not there left as they are.
void read_look(const std::vector<std::string>& lines, DriveOptions& d);
// And with the headset's settings those of `h`.
std::vector<std::string> with_headset(const std::vector<std::string>& lines, const HeadsetOptions& h);

// args.txt's lines, or the Quest's defaults when there is none; and written back. False (said) when it cannot be.
std::vector<std::string> saved_args();
bool save_args(const std::vector<std::string>& lines);

// A race's other car as --opponent has it: its folder, or the folder of the skin it wears (<car>/skins/<skin>).
std::string opponent_arg(const OtherCar& c);
OtherCar opponent_of(const std::string& arg);

} // namespace openac::app
