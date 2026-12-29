#pragma once
// args.txt, the Quest app's arguments (android/README.md): the desktop app's, one a line, in the app's storage
// (/sdcard/Android/data/org.openac.app/files). The launcher, the pause screen and the debug panel leave the next drive and
// the headset's settings there; tools/quest.sh run writes the whole of it.

#include "openac/light/clouds.h"
#include "openac/light/look.h"
#include "openac/light/made_weather.h"
#include "openac/light/rain.h"
#include "openac/launcher/settings.h"

#include <optional>
#include <string>
#include <vector>

namespace openac::app {

struct DriveOptions;
void remember_session_weather(const DriveOptions& d);
void reset_pause_weather(DriveOptions& d);
void remember_debug_selection(const DriveOptions& d);
struct OtherCar;
struct HeadsetOptions;

// A file's lines that are not empty; none when it cannot be read.
std::vector<std::string> read_lines(const std::string& path);
std::string args_file(); // args.txt's path

// args.txt's lines as an older version left them, its look saved a switch a line: the lighting's switches since then as
// its lighting was, Vanilla (none of them) or Enhanced (all; the cabins' bounce too, off in v0.3.0).
std::vector<std::string> upgraded(std::vector<std::string> lines);

// `lines` with the drive's arguments (track, layout, car, skin, the weather, the time and the clock's pace, lighting,
// and with `place` where the car starts) those of `d` instead of any there.
std::vector<std::string> with_drive(const std::vector<std::string>& lines, const DriveOptions& d, bool place);
// The look's lines among `lines` (--preset, then each switch's own; the rain's; the weather's: --weather-look,
// --cloud-cover, --fog-km, --wind, --storm; the clock's pace) read into `d`, as the command line reads them; those not there left as
// they are.
void read_look(const std::vector<std::string>& lines, DriveOptions& d);
// The weather's look as --weather-look gives it, over `look` and whatever order the arguments came in: Enhanced, the
// weather made (`made`) at --cloud-cover (`clouds`' coverage; overcast while a forced rain falls, and the procedural
// clouds' cover so too) under the procedural clouds; Vanilla, the weather by name under the game's cloud pictures.
void use_weather_look(light::WeatherLook w, light::Look& look, light::CloudOptions& clouds, const light::RainOptions& rain,
                      std::optional<light::MadeWeather>& made);
std::vector<std::string> with_debug_drive(const std::vector<std::string>& lines, const DriveOptions& d);
// And with the headset's settings those of `h`.
std::vector<std::string> with_headset(const std::vector<std::string>& lines, const HeadsetOptions& h);

// The pause screen's settings as args.txt's lines have them (the headset's: what the arguments make of them, as
// player_settings does), and the lines with those settings `to` instead: only their own lines changed, the rest (the
// debug panel's finer settings) as they were. The launcher's Settings on the Quest.
launcher::PlayerSettings player_settings_in(const std::vector<std::string>& lines);
std::vector<std::string> with_player_settings(const std::vector<std::string>& lines, const launcher::PlayerSettings& to);

// args.txt's lines, or the Quest's defaults when there is none; and written back. False (said) when it cannot be.
std::vector<std::string> saved_args();
std::vector<std::string> reset_quest_args(const std::vector<std::string>& lines, const std::string& section,
                                          const launcher::PlayerSettings& current);

bool save_args(const std::vector<std::string>& lines);

// A race's other car as --opponent has it: its folder, or the folder of the skin it wears (<car>/skins/<skin>).
std::string opponent_arg(const OtherCar& c);
OtherCar opponent_of(const std::string& arg);

} // namespace openac::app
