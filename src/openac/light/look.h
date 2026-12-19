#pragma once
// The enhancements over AC's own picture, each one switch (docs/LIGHTING.md): all off under the Vanilla preset, the
// picture then exactly AC's; on under Enhanced (a drive's default: DriveOptions::look); any other mix is Custom.
// Look{} is Vanilla.

#include <optional>
#include <string>
#include <string_view>

namespace openac::light {

struct Look {
    // Lit in linear light (render::Lighting::linear) instead of display space as AC draws.
    bool linear = false;
    // A track's Custom Shaders Patch config (extension/ext_config.ini): its materials' glow by the time of day.
    bool csp_configs = false;
    // Each car's headlamps light what is ahead of it (with its lights on): Off, none (AC's picture); On, low beams; High,
    // the player's on high beam (low beams and the high beams' spots; docs/LIGHTING.md "Headlamps"), the others' low.
    enum class Headlamps { Off, On, High };
    Headlamps headlamps = Headlamps::Off;
    // The weather: the sky's clouds the game's pictures as AC lays them out (Vanilla), or our own procedural ones
    // (Enhanced; docs/CLOUDS.md), which the rain falls from; or none (a clear sky, for comparisons).
    enum class Clouds { Game, Procedural, Off };
    Clouds clouds = Clouds::Game;
    // Rain (light/rain.h, docs/RAIN.md), past AC's range (it has none): the procedural clouds' rain (none from the
    // game's: raining()), which dims the light and wets the road; the surfaces darker and glossier as they get wet
    // (`wet`), with water standing where it collects on the road and its drained parts damp (`puddles`, with `wet`), the
    // rain landing on it past the splashes about the eyes, rippling its water and splashing in the lamps' light
    // (`ripples`, with `puddles`); falling drops about the eyes
    // (`rain_drops`); the haze thrown up behind cars on a wet road (`spray`); the drops landing on the ground about the
    // eyes, as crowns and on standing water as ripples (`splashes`); drops on the player's car's windscreen, cleared by
    // its wipers (`windscreen`), and on its other glass seen from the seat: the side, rear and quarter windows
    // (`side_glass`, with the windscreen's).
    bool rain = false, wet = false, puddles = false, ripples = false, rain_drops = false, spray = false, splashes = false, windscreen = false, side_glass = false;
    // The reflection looked up as from where the car is now, its faces drawn a few frames ago taken as moved with it
    // (render::ReflectionOptions::proxy): steady at speed with a face or two drawn a frame.
    bool steady_reflections = false;
    // The cars' paint, glass and chrome under the lamps (docs/LIGHTING.md "Lamps on cars"): each lamp a glint as the
    // material's mirror shows it, as sharp as its reflection and normalized (AC's highlights are made for one sun: at
    // a paint's gloss a lamp's is broad and dim), and the reflection map's lamps brighter than the display's white
    // (render::Lighting::car_glints).
    bool car_glints = false;
    // The cars' paint, chrome and glass as they mirror light (docs/LIGHTING.md "Car paint"), in linear light alone: a clear
    // coat over the paint, the sun's glint in it, the reflection looked up from each point of the car (CarPaint: their
    // levels; render::Lighting::paint).
    bool car_paint = false;
    // Sunlight thrown back into the cars' cabins by the sunlit road and the cabin itself (docs/LIGHTING.md "Cabins"), in
    // linear light alone (render::Lighting::cabin_bounce): AC has none.
    bool cabin_bounce = false;
    // The night sky and the moonlight going with the moon's height, the sky brighter about the moon (NightLook::by_moon).
    bool moonlit_sky = false;
    // The day's sun (docs/LIGHTING.md "The day's sun"; AC has none of them): its glare and disc in a sky that does not go flat
    // white about it (Lighting::Sky::sun_glare), the haze far things go into as bright and warm as the sun makes it towards
    // it (Lighting::sun_haze), the shade as blue as the sky that lights it (light::sky_shade, in linear light).
    bool sun_glare = false, sun_haze = false, sky_shade = false;
    // The day's sky simulated, the sun's light scattered by the air (light/atmosphere.h), in the weather's brightness.
    bool simulated_sky = false;
    // The procedural clouds' shadows where each falls (render::CloudShadows), not the whole scene darker as one passes the car.
    bool cloud_shade = false;
    // The cars wet in the rain (docs/RAIN.md "Wet cars"): as wet as the road, their paint, glass and chrome mirroring
    // more and more sharply, their tyres, rubber and plastics darker and glossier (render::Lighting::car_wetness).
    bool car_wet = false;

    // It rains: the switch on and the procedural clouds to fall from.
    bool raining() const { return rain && clouds == Clouds::Procedural; }

    static Look vanilla() { return {}; }
    static Look enhanced() {
        Look l;
        l.linear = true, l.csp_configs = true, l.headlamps = Headlamps::On, l.clouds = Clouds::Procedural;
        l.rain = l.wet = l.puddles = l.rain_drops = l.spray = l.splashes = l.windscreen = l.side_glass = true;
        // (Not `ripples`: 0.9 ms of the eyes' pass on the Quest, wet road in rain; on by hand until it is cheaper.)
        l.steady_reflections = true;
        l.car_glints = l.car_paint = l.car_wet = l.cabin_bounce = l.moonlit_sky = l.sun_glare = l.sun_haze = l.sky_shade = l.simulated_sky = l.cloud_shade = true;
        return l;
    }
    // The player's Lighting (Vanilla | Enhanced: launcher::PlayerSettings::enhanced_lighting): the lighting's switches
    // alone as the preset has them (linear light, CSP's configs, headlamps, steady reflections, lamps on cars, cabins' bounce), the
    // weather's (clouds) and the rain's left as they are: they are the weather's to choose. High beams stay high.
    void set_lighting(bool on) {
        const Look p = on ? enhanced() : vanilla();
        linear = p.linear, csp_configs = p.csp_configs, steady_reflections = p.steady_reflections, car_glints = p.car_glints;
        cabin_bounce = p.cabin_bounce, car_paint = p.car_paint;
        moonlit_sky = p.moonlit_sky, sun_glare = p.sun_glare, sun_haze = p.sun_haze, sky_shade = p.sky_shade;
        simulated_sky = p.simulated_sky, cloud_shade = p.cloud_shade;
        if (!on || headlamps == Headlamps::Off) headlamps = p.headlamps;
    }
    // Any of those switches on (a mixture from the debug panel too): Enhanced; all off, Vanilla.
    bool lighting_on() const { return linear || csp_configs || steady_reflections || car_glints || car_paint || cabin_bounce || moonlit_sky || sun_glare || sun_haze || sky_shade || simulated_sky || cloud_shade || headlamps != Headlamps::Off; }
    // "vanilla", "enhanced"; none for another name.
    static std::optional<Look> preset(std::string_view name) {
        if (name == "vanilla") return vanilla();
        if (name == "enhanced") return enhanced();
        return std::nullopt;
    }
    // --clouds's names: "game", "procedural", "off"; none for another.
    static std::optional<Clouds> clouds_named(std::string_view name) {
        if (name == "game") return Clouds::Game;
        if (name == "procedural") return Clouds::Procedural;
        if (name == "off") return Clouds::Off;
        return std::nullopt;
    }
    static const char* name_of(Clouds c) { return c == Clouds::Procedural ? "procedural" : c == Clouds::Off ? "off" : "game"; }
    // --headlamps's names: "off", "on", "high"; none for another.
    static std::optional<Headlamps> headlamps_named(std::string_view name) {
        if (name == "off") return Headlamps::Off;
        if (name == "on") return Headlamps::On;
        if (name == "high") return Headlamps::High;
        return std::nullopt;
    }
    static const char* name_of(Headlamps h) { return h == Headlamps::High ? "high" : h == Headlamps::On ? "on" : "off"; }
    bool operator==(const Look&) const = default;
    // "vanilla", "enhanced" or "custom". The high beams are the driver's to switch (a drive's Y) and leave the preset
    // as it is: Enhanced with them is still Enhanced.
    const char* name() const {
        Look l = *this;
        if (l.headlamps == Headlamps::High) l.headlamps = Headlamps::On;
        return l == vanilla() ? "vanilla" : l == enhanced() ? "enhanced" : "custom";
    }
};

// What the track's windows mirror (docs/LIGHTING.md "Windows"): the car's reflection looked up as everything's is, as from where
// the car is now; maps of their own, drawn from where they are; the sky alone,
// as Assetto Corsa shows it in Highlands' houses; the car's reflection by direction alone, as it looks up its other materials'.
enum class Windows { Car, Maps, Sky, Still };
inline constexpr const char* kWindowsNames[] = {"car", "maps", "sky", "still"};

// The cars' paint (Look::car_paint), true to life as made; for tuning by eye towards the showroom (the debug panel's Cars tab,
// --car-paint-by name=number,...; docs/LIGHTING.md "Car paint").
struct CarPaint {
    float coat = 0.04f;    // the share of light a lacquer's clear coat mirrors met square on (an index of 1.5: 0.04)
    float around = 0.6f;   // what is around, as they mirror it, times how bright it is shown (the sky is shown brighter than the
                           // shade it lights: at 1 it turns a red car pink)
    float sharp = 1;       // how sharp it mirrors (1: as sharp as the reflection map is)
    float metal = 1;       // chrome's and bare metal's mirror, times its material's
    float glass = 1;       // glass's, times a pane's two surfaces
    float sun = 1;         // the sun's glint in all of them
    float sheen = 0.3f;    // the lamps' broad highlight on lacquer, of AC's (its glints stand for the rest)
    float shoulder = 0.8f; // the brightness past which a car's highlights bend to white (1: cut off at white)
    float steady = 1;      // how far a glint widens where the surface turns within a pixel (0: not; steadier, softer)
    bool own_place = true; // the reflection looked up from each point of the car, not from the player's car's middle
    bool operator==(const CarPaint&) const = default;
};

// "coat=0.04,sharp=1,..." (own_place 0 or 1) into `p`, the names left out as they were; false for one it does not know or
// a number that is none (`p` then untouched). And the text of `p`.
bool read_car_paint(std::string_view text, CarPaint& p);
std::string car_paint_text(const CarPaint& p);

// How strong some lights are, for tuning by eye in a drive (the debug panel's Ambient, Moonlight and Night sky,
// --linear-ambient, --moonlight and --night-sky; docs/LIGHTING.md "Levels by hand"): the share of the weather's ambient light that linear light takes by day
// (the night's own is decoded instead), the moon's light times this (on the scene and the clouds; not its disc), and
// the night sky's own brightness times this (light::scale_night_sky); the stars' (--stars); the moon's glare (--moon-glow).
struct LightLevels {
    Windows windows = Windows::Sky; // (--window-reflections; with steady reflections; `sky` until the maps' cost on the Quest is known)
    float ambient = 0.15f, moon = 1, night_sky = 1, stars = 1, moon_glow = 1;
    CarPaint paint; // (the cars')
    bool operator==(const LightLevels&) const = default;
};

} // namespace openac::light
