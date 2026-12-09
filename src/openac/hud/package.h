#pragma once
// HUD packages (docs/HUD.md "Packages"): a folder with package.json at its root, its modules (RmlUi documents), styles,
// fonts, images and default layouts for each target. This reads the manifest and layouts, places a module on a
// target, and checks a package against the rules a package must meet. Nothing here draws: ui::HudHost loads what
// passes.

#include "openac/base/json.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openac::hud {

enum class Target { Desktop, Headset };
const char* target_name(Target t); // "desktop", "headset"
std::optional<Target> target_named(std::string_view name);

// A target's reference size, in its pixels: what layouts and module sizes are given in. The desktop's is scaled to
// the window's height (a wider window has more width, not larger modules); the headset's is its HUD layer's own.
struct Reference {
    int width = 0, height = 0;
};
Reference reference(Target t);

// The rules' limits.
constexpr size_t kMaxPackageBytes = 8u << 20;
constexpr int kMaxImageSide = 1024;
constexpr int kMaxFonts = 4;
constexpr int kMaxElements = 300;      // a module's
constexpr double kMinHeadsetText = 15; // layer pixels, after the module's scale (ui::HudHost checks it once laid out)
constexpr double kMaxFlashHz = 3;

struct Setting {
    std::string id, name;
    std::string type = "number"; // bool, number, enum, color
    json::Value value;           // the default
    double min = 0, max = 0;     // number: min < max, else any
    std::vector<std::string> options; // enum
};

struct Module {
    std::string id, name, document; // document: its RML, from the package's root
    int width = 0, height = 0;      // its design size, in reference pixels
    std::vector<Target> targets;
    std::vector<std::string> reads; // the HUD API's namespaces it binds
    std::vector<Setting> settings;
    bool for_target(Target t) const;
    const Setting* setting(std::string_view id) const;
};

struct Package {
    std::string id, version, name, license;
    std::vector<std::string> authors;
    int api_major = 0, api_minor = 0;
    std::string theme; // its own styles, loaded after the game's theme (optional)
    std::vector<Module> modules;
    std::vector<std::pair<Target, std::string>> layouts; // each target's default layout
    std::vector<std::string> fonts;
    const Module* module(std::string_view id) const;
    std::string layout(Target t) const; // "" when it has none
};

enum class Anchor { TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight };
std::optional<Anchor> anchor_named(std::string_view name); // "top-left", "top", ..., "center", ..., "bottom-right"

// A module instance on a target: which module, where (an anchor, an offset in reference pixels, x right and y down,
// and a scale) and its settings (the module's own, by id; those left out keep their defaults).
struct Placement {
    std::string package, module;
    Anchor anchor = Anchor::TopLeft;
    double x = 0, y = 0, scale = 1;
    json::Value settings;
    std::vector<std::string> sessions; // the kinds of session it is shown in (session.kind); empty: all
};

struct Layout {
    Target target = Target::Desktop;
    std::vector<Placement> modules;
};

// A module's box on a target of `width` x `height` pixels: its top-left corner and its scale (target pixels a
// reference pixel, times the placement's). The module's anchor point (its top-left, top middle, ...) lands on the
// target's, moved by the offset.
struct Box {
    double x = 0, y = 0, scale = 1;
};
Box place(const Placement& p, int module_width, int module_height, Target target, int width, int height);

// The manifest (package.json); none when it is not one, with the reasons in `problems`.
std::optional<Package> parse_manifest(std::string_view text, std::vector<std::string>& problems);
// A layout file; modules named "<module>" are `own_package`'s, else "<package>/<module>" (the only way when
// `own_package` is empty: a player's layout).
std::optional<Layout> parse_layout(std::string_view text, const std::string& own_package, std::vector<std::string>& problems);

// Whether `id` can name a package (and its folder): 1 to 64 lower-case letters, digits, '.', '-' and '_', starting
// with a letter or a digit, with no "..".
bool package_id_ok(std::string_view id);

// A placement against its module: the module is for `target`, and the settings are ones it declares, of their types.
// Each problem is "<where>: ...".
void check_placement(const Placement& placement, const Module& module, Target target, const std::string& where,
                     std::vector<std::string>& problems);

// A file of the package by its path from the package's root; none when it cannot be read.
using Reader = std::function<std::optional<std::string>(const std::string& path)>;

// The rules a package must meet that can be checked from its files (docs/HUD.md): its id, its HUD API version,
// paths inside the package, no scripts or event handlers, RmlUi's basic rendering only, lengths in dp, bindings only to the
// namespaces and fields of its HUD API version and the module's reads and settings, the limits on size, images, fonts
// and elements, no flashing faster than kMaxFlashHz, and its layouts. Empty when it meets them. `builtin`: one of the
// game's own (the only ones that may use the reserved id prefix "openac.").
std::vector<std::string> validate(const Package& p, const Reader& read, bool builtin);

// A path from a package's root that stays inside it: relative, no "..", no drive or backslashes.
bool package_path_ok(std::string_view path);

} // namespace openac::hud
