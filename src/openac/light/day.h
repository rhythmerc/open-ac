#pragma once
// The day's light around the clock (docs/LIGHTING.md): from 8:00 to 18:00 the weather's own, as Assetto Corsa draws it;
// past them the sun carried on along the track's path, the weather's low-sun colours going into the night's and out
// of it again, a moon opposite the sun and stars.

#include "openac/formats/ac/track.h"
#include "openac/formats/ac/weather.h"
#include "openac/formats/csp/track_params.h"
#include "openac/render/forward.h"

#include <optional>

namespace openac::light {

namespace gr = gt3r::render;

// The sun's angle (race.ini SUN_ANGLE's degrees) at a time of day (hours since midnight, taken around the day): AC's 16
// degrees an hour from 8:00 (-80) to 18:00 (80), and the rest of the circle, 200 degrees, evenly over the 14 hours
// from 18:00 to 8:00 (the sun sets at 90, about 18:42, and rises at 270, about 7:18).
float sun_angle_at(float hours);
// The time of day (8 to 18) for a sun angle within AC's -80..80.
float hours_at(float sun_angle);
// A time taken around the day, into 0 <= hours < 24.
float day_hours(float hours);

// Where in the world the sun is placed from: the Enhanced weather's sun, as Custom Shaders Patch places it (measured:
// docs/LIGHTING.md "The sun's place"): the track's latitude and longitude, its time zone's offset on 20 March, and how
// its model is turned from north.
struct SunPlace {
    double latitude = 0, longitude = 0; // degrees, north and east
    float utc_minutes = 0;              // the time zone's offset from UTC
    float heading = 0;                  // degrees: the compass's reading towards -Z (north there at 0), growing clockwise
};

// The sun's and the moon's way across the sky, and the stars' turn: the game's path (its sun angle from the time of
// day, ac::SunPath), or with a place, the sun as the sky has it there on 20 March (seasons held at the equinox, as CSP
// has them unless a date is set), at the clock's time.
struct SkyPath {
    ac::SunPath game;
    std::optional<SunPlace> place;
    SkyPath() = default;
    SkyPath(const ac::SunPath& p) : game(p) {} // (the game's)
    // Towards the sun at `hours` (world, unit, +Y up), around the whole day.
    gr::Vec3 sun(float hours) const;
    // Towards the moon: opposite the sun (a full moon).
    // Opposite the sun (a full moon), or so many degrees from there towards the celestial pole seen from the place (the
    // game's path, which turns about a level axis, has none: towards straight up).
    gr::Vec3 moon(float hours, float north = 0) const;
    // The axis the sky turns about through the day, and how far it has turned at `hours` (radians): turned so about it,
    // right-handed, the sun at one time goes to where it is at another.
    gr::Vec3 axis() const;
    float turn(float hours) const;
};

// The sun's place for a track as CSP has it: where its configs put it (csp::track_place; without it, CSP's own: 0 and 0
// at UTC), turned by their HEADING_ANGLE if they give one, else by `lighting_heading` (the layout's data/lighting.ini
// SUN_HEADING_ANGLE, measured at SRP).
SunPlace sun_place(const std::optional<csp::TrackPlace>& at, float lighting_heading);

// How the night looks (display space): its colours under a clear sky and an overcast one (between them by how strong
// the weather's low sun is: 3_clear's 40 and more is clear, the overcast's 0 is overcast; fog counts as cloud), each
// times its tint; how far below the horizon the sun is when it is full night; the moon's light on a clear night.
struct NightLook {
    float ambient_clear = 0.16f, ambient_overcast = 0.10f;
    float horizon_clear = 0.05f, horizon_overcast = 0.06f;
    float overhead_clear = 0.012f, overhead_overcast = 0.035f;
    gr::Vec3 tint_clear{0.7f, 0.9f, 1.4f}, tint_overcast{0.9f, 0.95f, 1.1f};
    float full_night = 12;              // degrees below the horizon
    gr::Vec3 moon{0.45f, 0.53f, 0.72f}; // its light under a clear sky
    float stars = 1;                    // their brightness on a clear night (sky.frag stars_at)
    // The night sky and the moon's light going with the moon's height (moonlit_sky, moonlight): the colours above are
    // then the sky's with the moon overhead.
    bool by_moon = false;
    // With by_moon the moon stands this far (degrees) from opposite the sun towards the pole seen from here: as far as its
    // orbit takes it from the sun's path, so it is up a little before the sun sets and until after it rises.
    float moon_north = 5.1f;
    float moon_level = 0.3f; // and its light times this, in linear light (by eye in the headset: white walls glowed at 1)
};

// What lights the scene at `hours` (display space, as ac::weather_light gives it; the caller turns it to linear light
// after, as for any weather). From 8:00 to 18:00 (the sun above the horizon) exactly the weather's at the sun's
// height; with the sun below it, its low-sun colours going towards the night's, the sun's light gone 2 degrees down
// and the moon's (opposite it) taking its place in `sun`.
render::Lighting day_light(const ac::Weather& weather, const SkyPath& path, float hours, const NightLook& night = {});

// The sun's height at `hours`, degrees.
float sun_elevation(const SkyPath& path, float hours);
// When the sun rises and sets on `path` (hours, the elevation crossing 0; on the game's paths about 7:18 and 18:42
// whatever their pitch and heading).
struct Daylight {
    float rise = 0, set = 24;
};
Daylight daylight(const SkyPath& path = {});
// The share of night at a sun height (degrees): 0 with the sun up, 1 from `full_night` below.
float night_share(float elevation, float full_night = 12);
// The night sky with the moon at a height (its sine), of what it is with the moon overhead, in linear light: its own share
// (starlight, airglow, towns), and the moonlight the air scatters, which goes with the height as a clear sky's does with
// the sun's; about a third of that through an overcast (`clear` 0).
struct MoonlitSky {
    float own = 0.15f, moon = 0;
    float level() const { return own + moon; }
    float share() const { return moon / level(); } // the moon's, of all of it
};
MoonlitSky moonlit_sky(float moon_height, float clear);
// The moon's light through the air on its way, in linear light, of what it is 15 degrees up (where it was chosen by eye): by
// the air's thickness along it (0.172 magnitudes for each one overhead, as Krisciunas and Schaefer have it).
float moonlight(float moon_height);
// The moon's colour through the air at a height (its sine), display space, its red 1: white from about 30 degrees up, pale
// yellow at 10, orange at 2 and redder at the horizon, as the air takes more of the blue (0.09 magnitudes more of the green
// and 0.3 of the blue, a hazy evening's, than of the red for each air's thickness overhead, 38 of them at the horizon: Kasten and Young, 1989).
gr::Vec3 moon_tint(float moon_height);
// How bright the moonlit air is `angle` radians from the moon, of its mean over the whole sky (Krisciunas and Schaefer, "A
// model of the brightness of moonlight", 1991: the air's scattering, as much back as on, and the haze's, forwards): 5 at the
// moon, 1.8 at 30 degrees, 0.7 at 90, 1.2 opposite. sky.frag has the same.
float moon_glow(float angle);
// The sun's light in the air, display space: its hue by how strong the weather's sun is (about 1 on a clear day, 0 under an
// overcast or by night), from the sky's own colours.
gr::Vec3 sun_glow(const render::Lighting::Sky& sky);
// The ambient light's tint by day, in linear light, as bright as without: a share of the way to the mean of the sky's colour
// (blue under a clear one, rosy as the sun sets, none under a grey one).
gr::Vec3 sky_shade(const render::Lighting::Sky& sky);
// The faintest star seen overhead, magnitudes, in a night sky `level` times as bright as with a full moon overhead (about
// 18 magnitudes a square arcsecond): Crumey's ("Human contrast threshold and astronomical visibility", 2014, his linear
// one for the naked eye, the field factor at 1.4, a keen eye): 5.1, and 5.9 with no moonlight.
float star_limit(float level);
// The night sky `level` times as bright (in linear light; 1 as it is) as far as it is night (Sky::night): the sky, the
// clouds and the haze far things go into, as display-space colours, so before a drive decodes them. Not the stars, the moon's
// disc, nor what lights the scene (the moon and the ambient light).
void scale_night_sky(render::Lighting& light, float level);

} // namespace openac::light
