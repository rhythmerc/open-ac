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
        // The Enhanced weather as the drive has it (Drive::has_made_weather): a Weather tab to change it, a race's too;
        // none under the game's weathers (Vanilla), and no tab.
        struct Weather {
            float rain = 0;       // light::RainState::intensity: 0 none to launcher::Session::kMostRain, a downpour
            float clouds = 0.35f; // the sky's cover without rain, 0..1 (overcast while it rains)
            float fog_km = 8;     // how far one sees, light::kClearestFog to kThickestFog
            float storm = 0;      // the thunderstorm's strength, 0..1 (while it rains)
            float wind = 14.4f;   // near the ground, km/h
        };
        std::optional<Weather> weather;
    };
    struct Actions {
        std::function<void()> resume, to_start, recenter, debug;
        std::function<void()> restart; // a new session
        std::function<void()> exit;
        std::function<void(const launcher::PlayerSettings&)> change; // a setting changed: all of them, to apply at once
        // The Weather tab's sliders slid, each as Options::Weather has it.
        std::function<void(float)> rain, clouds, fog_km, storm, wind;
    };
    enum class Screen { Session, Settings, Results };

    // Null (logged) when RmlUi cannot show it.
    static std::unique_ptr<PauseView> create(SDL_Renderer* renderer, const Options& options, Actions actions);
    ~PauseView();

    // The drive paused now: its timing as it stands (null: a drive without timing lines) and the settings in use.
    void open(const hud::LapTimer* timer, const launcher::PlayerSettings& settings);
    // `tab` with the settings: "view", "picture", "wheel" or "weather" ("": as it was).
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
