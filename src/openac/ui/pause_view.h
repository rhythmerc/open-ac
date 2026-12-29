#pragma once
// The pause screen over a drive that stands still (assets/pause/pause.rml): what to do next beside the session so far or
// the player's settings; and the session's results once it is ended, or a race's once the player has finished (over the
// drive, which goes on). The drive, its clock and what the settings change are
// the app's (src/app/scene_view.cpp, src/app/headset.cpp). docs/PAUSE.md.

#include "openac/hud/lap_timer.h"
#include "openac/launcher/settings.h"
#include "openac/race/race.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct SDL_Renderer;
union SDL_Event;

namespace openac::ui {

class PauseView {
public:
    struct Options {
        bool headset = false;     // the headset's panel: its sizes and its settings
        bool debug_panel = false; // a button for the debug panel
        std::string car, track;   // their names
        bool race = false;        // a race, not a hot lap
        // Free roam (none in a race or a hot lap): beside the buttons, while the settings are not shown, the weather and
        // the time of day, and with traffic its density, as tabs in the launcher's rows (assets/ui/weather.rcss), each the
        // drive's at once.
        struct Weather {
            // The Enhanced weather (Drive::has_made_weather), its rows; else the game's weather by name, `named`, its sky
            // `sky` ("fog", "sun" or "clouds", as the launcher's rows have them), which a drive does not change.
            bool made = true;
            std::string named, sky;
            float rain = 0;       // light::RainState::intensity: 0 none to launcher::Session::kMostRain, a downpour
            float clouds = 0.35f; // the sky's cover without rain, 0..1 (overcast while it rains)
            float fog_km = 8;     // how far one sees, light::kClearestFog to kThickestFog
            float storm = 0;      // the thunderstorm's strength, 0..1 (while it rains)
            float wind = 14.4f;   // near the ground, km/h
            float hours = 10;     // the time of day
            int time_speed = 0;   // the clock's pace, one of launcher::Session::kTimeSpeeds (0: still)
        };
        std::optional<Weather> weather;
        struct TrafficCar {
            std::string name, note, picture; // its name, "Street · 122 bhp", its first skin's preview (may not exist)
        };
        struct Traffic {
            std::string density = "normal"; // off, light, normal, heavy
            std::vector<TrafficCar> cars;   // the cars it is drawn as
            std::string lanes;              // their credit (lanes_credit)
        };
        std::optional<Traffic> traffic; // free roam on lanes: a Traffic tab
        // Online (docs/MULTIPLAYER.md; docs/PAUSE.md "Online"): a Players tab first beside the weather's and the traffic's,
        // the lobby's code under it; End drive for everyone (the host's) or Back to lobby (a guest's) for Exit, which
        // `exit` does. A guest's Weather and Traffic are the host's: read only (`locked`).
        struct OnlinePlayer {
            std::string name, car;           // its car's name
            bool you = false, host = false;
            bool stand_in = false;           // we lack its car: ours drawn for it
            int ping_ms = -1;                // the round trip we know to it (-1: not)
        };
        struct Online {
            bool host = false, locked = false;
            std::string code;                // the lobby's ("" none)
            std::vector<OnlinePlayer> players; // the host first
        };
        std::optional<Online> online;
    };
    struct Actions {
        std::function<void()> resume, to_start, recenter, debug;
        std::function<void()> restart; // a new session
        std::function<void()> exit;
        std::function<launcher::PlayerSettings(const std::string&, const launcher::PlayerSettings&)> reset_settings;
        std::function<void(const launcher::PlayerSettings&)> change; // a setting changed: all of them, to apply at once
        // Free roam's Weather tab, each as Options::Weather has it: its sliders slid, the clock set (hours), its pace.
        std::function<void(float)> rain, clouds, fog_km, storm, wind, hours;
        std::function<void(int)> time_speed;
        // Vanilla | Enhanced picked ("vanilla", "enhanced"), for the next drive (the drive keeps its own). None: the
        // choice is shown as the drive has it, not to be changed here.
        std::function<void(const std::string&)> look;
        std::function<void()> reset_weather; // restore weather and save it as one operation
        std::function<void(const std::string&)> density; // the Traffic tab's
    };
    // Controls: the headset's controllers and what each does (its own Automatic or Manual).
    enum class Screen { Session, Settings, Controls, Results };

    // Null (logged) when RmlUi cannot show it.
    static std::unique_ptr<PauseView> create(SDL_Renderer* renderer, const Options& options, Actions actions);
    ~PauseView();

    // The drive paused now: its timing as it stands (null: a drive without timing lines) and the settings in use; the
    // Wheel tab's haptics show Stick's first when the stick was steering (`stick`), else Motion's.
    void open(const hud::LapTimer* timer, const launcher::PlayerSettings& settings, bool stick = false);
    // Free roam's weather as the drive has it now (its clock moved on since), before open().
    void weather(const Options::Weather& now);
    // Online: the players as they are now (who's in, their round trips), before open() and while it shows.
    void online(const Options::Online& now);
    // `tab` with the settings: "view", "picture", "wheel" or "wheel-stick" (the Wheel tab's haptics Stick's); with the session in free roam: "weather" or "traffic", online
    // "players" too ("": as it was).
    void show(Screen screen, const std::string& tab = "");
    // A race's results as they stand, for its results screen; again as they change (redrawn only when they do).
    void race(const openac::race::Result& result);
    Screen screen() const;

    // An event of the window (its mouse, its coordinates times `scale` to the pixels drawn) or of a pad. Esc and a pad's B
    // go back a step: out of the settings, then out of the pause.
    void event(const SDL_Event& e, float scale = 1);
    void back();
    // The headset's pointer: on the panel at (u, v) from its top left, 0..1.
    void pointer(bool on, float u, float v, bool pressed);

    // Drawn into the renderer's current target, `width` x `height` pixels (its own picture of it drawn again only when
    // something changed). The pads' sticks are read here: the left one moves between the controls, the right one scrolls.
    void render(int width, int height);

private:
    struct State;
    PauseView();
    std::unique_ptr<State> s_;
};

} // namespace openac::ui
