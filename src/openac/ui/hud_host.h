#pragma once
// The HUD on one target (the window, or the headset's HUD layer): its packages (hud/package.h), checked against the
// rules before they load, and the module instances a layout places, each drawn by RmlUi in a context of its own with
// its own `hud` data model (ui::HudModel; its own settings). The layout is the player's own when they have one
// (<player folder>/layouts/<target>.json), else a package's. Each frame: update() with the HUD API's values, then
// render() into the renderer's current target. docs/HUD.md.

#include "openac/hud/package.h"
#include "openac/hud/snapshot.h"

#include <SDL3/SDL.h>

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Rml {
class Element;
}

namespace openac::ui {

class Surface;

class HudHost {
public:
    HudHost(SDL_Renderer* renderer, hud::Target target);
    ~HudHost();
    // The player's HUD: their layout for `target` in `player_folder` (<user data>/hud), else `fallback`'s own (a
    // package id); problems printed. Null when nothing could be placed.
    static std::unique_ptr<HudHost> for_player(SDL_Renderer* renderer, hud::Target target, const std::string& player_folder,
                                               const std::string& fallback);
    HudHost(const HudHost&) = delete;
    HudHost& operator=(const HudHost&) = delete;

    // A package from its folder (with package.json; a path RmlUi's file interface can read: under the assets, or a
    // folder of its own, which becomes readable). False, with the reasons in problems(), when it doesn't load or
    // breaks a rule. `builtin`: one of the game's own.
    bool add_package(const std::string& folder, bool builtin);
    const hud::Package* package(const std::string& id) const;

    // Where the player's packages (packages/<id>/) and layouts (layouts/<target>.json) are: <user data>/hud.
    void set_player_folder(const std::string& folder) { player_folder_ = folder; }
    // A package by its id, loaded if it isn't: the game's own (openac.*) from the assets, any other from the
    // player's packages. False when there is none, or it doesn't load.
    bool require(const std::string& id);

    // The module instances `layout` places (on this target), in place of any before, loading the packages it names.
    // A placement whose package or module doesn't load, or that is not for this target, is left out (in problems()).
    // False when nothing is placed.
    bool use_layout(const hud::Layout& layout);
    // A package's own layout for this target.
    bool use_default_layout(const std::string& package_id);
    // The player's layout for this target, else `fallback`'s own. False when nothing is placed.
    bool use_player_layout(const std::string& fallback);
    // Whether the player's layout is the one in use.
    bool players_layout() const { return players_layout_; }

    // This frame's values, into each instance's model (only the namespaces its module reads).
    void update(const hud::Snapshot& values);
    // Every instance drawn into the renderer's current target, `width` x `height` pixels.
    void render(int width, int height);

    // What went wrong loading packages and placing modules, each "<package>: <why>".
    const std::vector<std::string>& problems() const { return problems_; }
    int instances() const { return int(instances_.size()); }
    // An element of the first instance of `module` ("<package>/<module>") by id, laid out as last drawn; for checks.
    Rml::Element* element(const std::string& module, const std::string& id);

private:
    struct Loaded;
    struct Instance;
    bool place(Instance& i, int width, int height);
    void check_text(Instance& i);

    SDL_Renderer* renderer_;
    hud::Target target_;
    std::vector<std::unique_ptr<Loaded>> packages_;
    std::vector<std::unique_ptr<Instance>> instances_;
    std::vector<std::string> problems_;
    std::string theme_; // the game's theme's text
    std::string player_folder_;
    std::set<std::string> tried_; // package ids require() has tried
    bool players_layout_ = false;
    int width_ = 0, height_ = 0;
    int next_name_ = 0;
};

} // namespace openac::ui
