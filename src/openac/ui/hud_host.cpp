#include "openac/ui/hud_host.h"

#include "openac/ui/hud_model.h"
#include "openac/ui/rml.h"
#include "openac/ui/surface.h"

#include "base/file.h"

#include <algorithm>
#include <RmlUi/Core.h>

#include <cmath>
#include <cstdio>
#include <functional>

namespace openac::ui {

namespace {

std::optional<std::string> read_text(const std::string& path) {
    const auto bytes = read_file(path); // (the built-in packages may be the program's own)
    if (!bytes) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

std::string join(const std::string& folder, const std::string& path) {
    if (folder.empty()) return path;
    return folder.back() == '/' ? folder + path : folder + "/" + path;
}

std::string px(double v) {
    char s[32];
    std::snprintf(s, sizeof s, "%.2fpx", v);
    return s;
}

} // namespace

struct HudHost::Loaded {
    hud::Package package;
    std::string folder;
};

struct HudHost::Instance {
    const Loaded* loaded = nullptr;
    const hud::Module* module = nullptr;
    hud::Placement placement;
    std::set<std::string> reads;
    std::unique_ptr<Surface> surface;
    Rml::ElementDocument* doc = nullptr;
    hud::Box box;
    bool checked = false;
    bool shown = true; // in this kind of session (Placement::sessions)
};

HudHost::HudHost(SDL_Renderer* renderer, hud::Target target) : renderer_(renderer), target_(target) {
    start();
    if (auto theme = read_text(asset("hud/theme/openac-theme.rcss"))) theme_ = std::move(*theme);
    else problems_.push_back("the HUD's theme (hud/theme/openac-theme.rcss) cannot be read");
}

HudHost::~HudHost() = default;

std::unique_ptr<HudHost> HudHost::for_player(SDL_Renderer* renderer, hud::Target target, const std::string& player_folder,
                                             const std::string& fallback) {
    auto host = std::make_unique<HudHost>(renderer, target);
    host->set_player_folder(player_folder);
    const bool ok = host->use_player_layout(fallback);
    for (const std::string& why : host->problems()) std::fprintf(stderr, "HUD: %s\n", why.c_str());
    if (!ok) return nullptr;
    std::printf("HUD: %d modules on the %s, %s\n", host->instances(), hud::target_name(target),
                host->players_layout() ? "the player's layout" : ("the package " + fallback + "'s layout").c_str());
    return host;
}

bool HudHost::require(const std::string& id) {
    if (package(id)) return true;
    if (!tried_.insert(id).second) return false;
    if (!hud::package_id_ok(id)) {
        problems_.push_back("'" + id + "' is no package id");
        return false;
    }
    const bool builtin = id.rfind("openac.", 0) == 0;
    if (!builtin && player_folder_.empty()) {
        problems_.push_back(id + ": not one of the game's packages, and there is no player's folder");
        return false;
    }
    const std::string folder = builtin ? asset("hud/packages/" + id) : join(player_folder_, "packages/" + id);
    if (!add_package(folder, builtin)) return false;
    if (!package(id)) {
        problems_.push_back(folder + ": its package.json is not '" + id + "'");
        return false;
    }
    return true;
}

bool HudHost::add_package(const std::string& folder, bool builtin) {
    const auto manifest = read_text(join(folder, "package.json"));
    if (!manifest) {
        problems_.push_back(folder + ": no package.json");
        return false;
    }
    std::vector<std::string> problems;
    const std::optional<hud::Package> p = hud::parse_manifest(*manifest, problems);
    const std::string name = p ? p->id : folder;
    if (p) {
        problems = hud::validate(*p, [&](const std::string& path) { return read_text(join(folder, path)); }, builtin);
        if (package(p->id)) problems.push_back("a package of that id is loaded already");
    }
    if (!p || !problems.empty()) {
        for (const std::string& why : problems) problems_.push_back(name + ": " + why);
        return false;
    }
    files().add_root(folder);
    for (const std::string& font : p->fonts)
        if (!Rml::LoadFontFace(join(folder, font))) problems_.push_back(name + ": the font '" + font + "' cannot be loaded");
    auto loaded = std::make_unique<Loaded>();
    loaded->package = *p;
    loaded->folder = folder;
    packages_.push_back(std::move(loaded));
    return true;
}

const hud::Package* HudHost::package(const std::string& id) const {
    for (const auto& l : packages_)
        if (l->package.id == id) return &l->package;
    return nullptr;
}

bool HudHost::use_player_layout(const std::string& fallback) {
    players_layout_ = false;
    if (!player_folder_.empty()) {
        const std::string path = join(player_folder_, std::string("layouts/") + hud::target_name(target_) + ".json");
        if (const auto text = read_text(path)) {
            std::vector<std::string> problems;
            const std::optional<hud::Layout> layout = hud::parse_layout(*text, "", problems);
            if (layout && layout->target != target_)
                problems.push_back(std::string("layout: it says it is for the ") + hud::target_name(layout->target));
            for (const std::string& why : problems) problems_.push_back(path + ": " + why);
            if (layout && problems.empty() && use_layout(*layout)) return players_layout_ = true;
            problems_.push_back(path + ": nothing placed; the package " + fallback + "'s layout instead");
        }
    }
    return require(fallback) && use_default_layout(fallback);
}

bool HudHost::use_default_layout(const std::string& package_id) {
    const Loaded* loaded = nullptr;
    for (const auto& l : packages_)
        if (l->package.id == package_id) loaded = l.get();
    if (!loaded) {
        problems_.push_back(package_id + ": not loaded");
        return false;
    }
    const std::string path = loaded->package.layout(target_);
    const auto text = path.empty() ? std::nullopt : read_text(join(loaded->folder, path));
    std::vector<std::string> problems;
    const std::optional<hud::Layout> layout = text ? hud::parse_layout(*text, package_id, problems) : std::nullopt;
    if (!layout) {
        problems_.push_back(package_id + ": no " + hud::target_name(target_) + " layout");
        return false;
    }
    return use_layout(*layout);
}

bool HudHost::use_layout(const hud::Layout& layout) {
    instances_.clear();
    const hud::Reference ref = hud::reference(target_);
    const int w = width_ > 0 ? width_ : ref.width, h = height_ > 0 ? height_ : ref.height;
    for (const hud::Placement& placement : layout.modules) {
        const std::string name = placement.package + "/" + placement.module;
        require(placement.package);
        const Loaded* loaded = nullptr;
        for (const auto& l : packages_)
            if (l->package.id == placement.package) loaded = l.get();
        const hud::Module* module = loaded ? loaded->package.module(placement.module) : nullptr;
        if (!module) {
            problems_.push_back(name + ": not loaded");
            continue;
        }
        if (!module->for_target(target_)) {
            problems_.push_back(name + ": not for the " + hud::target_name(target_));
            continue;
        }
        std::vector<std::string> wrong; // settings it doesn't declare, or of the wrong type: their defaults instead
        hud::check_placement(placement, *module, target_, "layout", wrong);
        problems_.insert(problems_.end(), wrong.begin(), wrong.end());
        auto i = std::make_unique<Instance>();
        i->loaded = loaded, i->module = module, i->placement = placement;
        i->reads.insert(module->reads.begin(), module->reads.end());
        static int next_name = 0; // the names unique among all hosts: the headset's HUD and its debug HUD are two
        i->surface = Surface::create(renderer_, "hud-" + std::string(hud::target_name(target_)) + "-" + std::to_string(next_name++), w, h);
        HudModel* model = i->surface ? i->surface->hud() : nullptr;
        if (!model) {
            problems_.push_back(name + ": no RmlUi context");
            continue;
        }
        if (target_ == hud::Target::Headset) i->surface->set_theme("headset", true);
        model->set_settings(module->settings, placement.settings);
        // The document with the game's theme first, then the package's (from the document's folder up to the
        // package's root), then its own styles.
        const std::string source = join(loaded->folder, module->document);
        auto rml = read_text(source);
        if (!rml) {
            problems_.push_back(name + ": its document cannot be read");
            continue;
        }
        std::string styles = "<style>" + theme_ + "</style>";
        if (!loaded->package.theme.empty()) {
            std::string up;
            for (const char c : module->document)
                if (c == '/') up += "../";
            styles += "<link type=\"text/rcss\" href=\"" + up + loaded->package.theme + "\"/>";
        }
        const size_t head = rml->find("<head>");
        if (head == std::string::npos) {
            problems_.push_back(name + ": its document has no <head>");
            continue;
        }
        rml->insert(head + 6, styles);
        i->doc = i->surface->context()->LoadDocumentFromMemory(*rml, source);
        if (!i->doc) {
            problems_.push_back(name + ": its document cannot be loaded");
            continue;
        }
        i->doc->Show();
        place(*i, w, h);
        instances_.push_back(std::move(i));
    }
    return !instances_.empty();
}

bool HudHost::place(Instance& i, int width, int height) {
    i.box = hud::place(i.placement, i.module->width, i.module->height, target_, width, height);
    // The module's lengths are in dp: one dp is its scale in the target's pixels, so its text is made at the size it
    // is drawn. Its corner on whole pixels.
    i.surface->context()->SetDensityIndependentPixelRatio(float(i.box.scale));
    char size[32];
    i.doc->SetProperty("left", px(std::round(i.box.x)));
    i.doc->SetProperty("top", px(std::round(i.box.y)));
    std::snprintf(size, sizeof size, "%ddp", i.module->width);
    i.doc->SetProperty("width", size);
    std::snprintf(size, sizeof size, "%ddp", i.module->height);
    i.doc->SetProperty("height", size);
    return true;
}

// The rule a headset's text must meet, now that the module is laid out: no text smaller than kMinHeadsetText layer
// pixels at its scale. A module that breaks it is taken off the layer.
void HudHost::check_text(Instance& i) {
    i.checked = true;
    if (target_ != hud::Target::Headset) return;
    double least = 1e9;
    std::string what;
    // Text the module's styles hide on this target (display: none from a style sheet) is left out; text hidden by a
    // binding (data-if, an inline style) is checked, since it shows when the values change.
    const auto styled_away = [](Rml::Element* e) {
        for (; e; e = e->GetParentNode())
            if (e->GetComputedValues().display() == Rml::Style::Display::None && !e->GetLocalStyleProperties().count(Rml::PropertyId::Display))
                return true;
        return false;
    };
    const std::function<void(Rml::Element*)> walk = [&](Rml::Element* e) {
        if (e->GetTagName() == "#text" && !styled_away(e->GetParentNode())) {
            const std::string text = static_cast<Rml::ElementText*>(e)->GetText();
            if (text.find_first_not_of(" \t\r\n") != std::string::npos && e->GetParentNode()) {
                const double size = e->GetParentNode()->GetComputedValues().font_size(); // (target pixels: dp at the scale)
                if (size < least) least = size, what = text;
            }
        }
        for (int c = 0; c < e->GetNumChildren(true); ++c) walk(e->GetChild(c));
    };
    walk(i.doc);
    if (least < hud::kMinHeadsetText - 1e-3) {
        char why[160];
        std::snprintf(why, sizeof why, ": '%s' is %.1f pixels tall on the headset, under %.0f", what.c_str(), least, hud::kMinHeadsetText);
        problems_.push_back(i.loaded->package.id + "/" + i.module->id + why);
        std::fprintf(stderr, "HUD: %s\n", problems_.back().c_str());
        i.doc->Hide();
    }
}

void HudHost::update(const hud::Snapshot& values) {
    for (const auto& i : instances_) {
        const auto& kinds = i->placement.sessions;
        i->shown = kinds.empty() || std::find(kinds.begin(), kinds.end(), values.session.kind) != kinds.end();
        if (HudModel* m = i->surface->hud(); m && i->shown) m->update(values, &i->reads);
    }
}

void HudHost::render(int width, int height) {
    if (width != width_ || height != height_) {
        width_ = width, height_ = height;
        for (const auto& i : instances_) i->surface->resize(width, height), place(*i, width, height);
    }
    for (const auto& i : instances_) {
        if (!i->shown) continue;
        if (!i->checked) i->surface->context()->Update(), check_text(*i);
        i->surface->render();
    }
}

Rml::Element* HudHost::element(const std::string& module, const std::string& id) {
    for (const auto& i : instances_)
        if (i->loaded->package.id + "/" + i->module->id == module) {
            i->surface->context()->Update();
            return i->doc->GetElementById(id);
        }
    return nullptr;
}

} // namespace openac::ui
