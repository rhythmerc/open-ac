#pragma once
// Falling rain (docs/RAIN.md "Falling rain"): thin streaks in a box about the eyes, drawn in the eyes' pass after the
// sky and before the blended meshes (shaders/rain.vert, rain.frag). Each drop's place is hashed from its number and
// shifted by how far the rain has fallen, wrapped in the box in world space (so the drops stay where they are in the
// world as the eyes move); each streak is the way the drop moves relative to the eyes in a short time, a quad turned
// towards the middle of the eyes (the same shape for both) and at least about a pixel wide, fainter as thinner. Their
// light is added (the background shows through, lighter); the target's alpha marked as a moving item's (temporal
// antialiasing takes no history there). No drop falls inside the car's box nor under the track's topmost surface (a
// bridge, a roof). The drops in the player's headlamps' beams are lit by them.

#include "render/math3d.h"

namespace openac::render {

namespace gr = gt3r::render;

struct RainDrops {
    int count = 0;                 // drops drawn (0: none)
    gr::Vec3 box{30, 20, 30};      // the box about the eyes they fill, metres
    gr::Vec3 offset{};             // how far they have fallen and blown in all, modulo the box
    gr::Vec3 fall{0, -7, 0};       // their velocity, m/s
    gr::Vec3 viewer{};             // the eyes' (the car's): the streaks lie along the drops' velocity relative to it
    float exposure = 1.0f / 30;    // a streak: the way its drop moves relative to the eyes in this long, seconds
    float longest = 0.6f;          // a streak's longest, metres
    float width = 0.0025f;         // a drop's, metres
    float least_angle = 1.2e-3f;   // a streak's least width as seen (radians, about a pixel): thinner, fainter instead
    float alpha = 0.55f;           // a near drop's, at its middle
    gr::Vec3 color{};              // their own light (the rain's sky's), in the lighting's space
    // The car: no drop in its box (lo..hi, its model's) through `car_inverse` (world -> its model); lo > hi: none.
    gr::Mat4 car_inverse;
    gr::Vec3 car_lo{1, 1, 1}, car_hi{0, 0, 0};
    // Cover: the height of the track's topmost surface over each cell of a square grid kCover a side, `cell` metres
    // each, its corner at (cover_x, cover_z): no drop below it. cell 0: none.
    static constexpr int kCover = 24;
    float cover_x = 0, cover_z = 0, cell = 0;
    float heights[kCover * kCover] = {};
    // Lamps lighting the drops in their beams (the player's headlamps).
    struct Lamp {
        gr::Vec3 position, direction{0, 0, 1}, color{};
        float range = 0, cos_half = 1; // metres; the cosine of half its cone
    };
    static constexpr int kLamps = 2;
    Lamp lamps[kLamps];
    int lamp_count = 0;
    // Where they land (shaders/splash.vert, .frag; docs/RAIN.md "Splashes"): `splash_count` slots, each once a
    // `splash_period` putting a splash somewhere new in a square `splash_side` metres about the eyes, on the ground of a
    // grid about them (kGround cells a side of `ground_cell` metres, its corner at (ground_x, ground_z)): each cell's
    // height at its middle, its slopes along x and z, and its kind (0 none, 1 soft ground, 2 firm: the road, kerbs, the
    // pit lane). On firm ground, `ripples` of them (standing water's share) ring out as ripples; the rest throw up a
    // crown. Lit as the drops are, by the same lamps.
    int splash_count = 0;          // 0: none
    float splash_time = 0;         // seconds, modulo a whole number of periods
    float splash_period = 0.6f, splash_side = 18;
    float crown_life = 0.12f, ripple_life = 0.5f;
    float ripples = 0;             // 0..1
    float splash_size = 1;         // their size, by the drops' (larger in heavier rain)
    float splash_alpha = 0.9f;
    static constexpr int kGround = 16;
    float ground_x = 0, ground_z = 0, ground_cell = 0;
    float ground[kGround * kGround][4] = {};
};

// How many drops are drawn for rain of `intensity` (light/rain.h) seen at `speed` m/s: more as it rains harder, fewer
// as the eyes go faster (the streaks lengthen and fly at the eyes).
int rain_drop_count(float intensity, float speed);
// How fast they fall, m/s: from drizzle's small drops to a downpour's large ones.
float rain_fall_speed(float intensity);
// How many splash slots land rain of `intensity` about eyes going at `speed` m/s (fewer the faster: they pass unseen).
int rain_splash_count(float intensity, float speed);

} // namespace openac::render
