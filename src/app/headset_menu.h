#pragma once
// The headset's settings panel (Dear ImGui, drawn with SDL's 2D renderer into the headset's panel canvas): the drive's
// car and skin, track and layout, weather, time of day and lighting, taken up by its Restart button; and the settings
// that apply at once (the debug HUD of numbers, the motion wheel's turn, the display's refresh). It lists what is in
// the content folder beside the drive's track (content/cars, content/tracks, content/weather), each by the name its
// own files give (a car's ui/ui_car.json, a track's or layout's ui_track.json, a weather's [LAUNCHER] NAME), else its
// folder's.
//
// The right controller points at it; its trigger (or A while pointing) clicks, its stick scrolls. The left stick
// and A move between and press its controls too.

#include "drive.h"

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace openac::app {

class HeadsetMenu {
public:
    // The pointer on the panel this frame: (u, v) from its top left, 0..1.
    struct Pointer {
        bool on = false, pressed = false;
        float u = 0, v = 0;
    };
    // The settings that apply at once, read and written by draw().
    struct Live {
        bool numbers = true;    // the debug HUD: speed, gear, rpm and the frame's times, over the dashboard
        int wheel_degrees = 360; // the motion wheel's turn from full left to full right
        int refresh_hz = 0;     // the display's refresh (0: fixed)
        std::vector<float> refresh_rates;
    };
    enum class Action { None, Close, Restart, ResetCar, Recenter };

    // `current`: the drive running now (its track's folder says where the content folder is).
    HeadsetMenu(SDL_Renderer* renderer, const DriveOptions& current);
    ~HeadsetMenu();
    HeadsetMenu(const HeadsetMenu&) = delete;
    HeadsetMenu& operator=(const HeadsetMenu&) = delete;

    // One frame of the panel into the renderer's target (w x h), `dt` seconds after the last. `status`: a line beside
    // its buttons; `busy`: a drive is being read (Restart waits).
    Action draw(int w, int h, double dt, const Pointer& pointer, Live& live, const std::string& status, bool busy);
    // The choices made on it (the current drive's until changed).
    const DriveOptions& chosen() const { return chosen_; }
    // The drive now running (after a restart): what the panel says is driven (no layout given: the track's first).
    void set_current(const DriveOptions& d);

private:
    struct Entry {
        std::string folder, layout, name;
    };
    void list_skins();
    std::string name_of_car(const std::string& folder) const;
    std::string name_of_track(const std::string& folder, const std::string& layout) const;
    std::string name_of_weather(const std::string& name) const;

    SDL_Renderer* renderer_;
    std::string content_;
    DriveOptions current_, chosen_;
    std::vector<Entry> cars_, skins_, tracks_, weathers_;
    std::string skins_of_; // the car skins_ lists
    bool scroll_to_ = true;  // bring the chosen rows into view at the next frame
};

} // namespace openac::app
