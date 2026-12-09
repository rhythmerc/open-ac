#pragma once
// The launcher's screens (assets/launcher/launcher.rml): the car, the track and the mode of the next session, the
// folder the game is in, and the drive starting. It shows and changes a launcher::Session; what starts the drive, the
// window and the folder dialog are the app's (src/app/launcher.h). docs/LAUNCHER.md.

#include "openac/launcher/library.h"
#include "openac/launcher/session.h"
#include "openac/ui/surface.h"

#include <functional>
#include <memory>
#include <string>

union SDL_Event;

namespace openac::ui {

class LauncherView {
public:
    struct Actions {
        std::function<void()> drive;         // Drive pressed
        std::function<void()> cancel;        // the drive that is starting given up
        std::function<void()> choose_folder; // the system's folder dialog wanted
        std::function<void(const std::string& content)> use_folder;
    };
    enum class Screen { Car, Track, Mode, Folder, Starting, Reading }; // Reading: the library, set_progress's meter

    // On `width` x `height` pixels with `dp` pixels to the design's one. `headset`: the Quest's panel. Null (logged)
    // when RmlUi cannot show it.
    static std::unique_ptr<LauncherView> create(SDL_Renderer* renderer, int width, int height, float dp, bool headset, Actions actions);
    ~LauncherView();

    // What there is to choose from, and the choice (settled to it). Shows the car's screen; without cars or tracks the
    // folder's.
    void set_library(launcher::Library library, const launcher::Session& session);
    const launcher::Session& session() const;
    void show(Screen screen);
    void leave_starting(); // to the screen Drive was pressed on
    Screen screen() const;
    // The folder's screen: the path in its field; `shown`, what the headset's screen calls it ("" for the path).
    void set_folder(const std::string& path, const std::string& shown = "");
    // The starting screen's line and how far along it is (0..1); the reading screen's meter.
    void set_progress(const std::string& line, float share);
    // A line over the session's bar (why a drive did not start); "" for none. Gone with the next choice.
    void set_notice(const std::string& text);

    void resize(int width, int height, float dp);
    // An event of the window, its coordinates times `scale` to the view's pixels.
    void event(const SDL_Event& e, float scale);
    // What changed taken in. True when the picture may have changed since the last render.
    bool update();
    void render();
    // Pictures or the track's line still being read.
    bool reading() const;

private:
    struct State;
    LauncherView();
    std::unique_ptr<State> s_;
};

} // namespace openac::ui
