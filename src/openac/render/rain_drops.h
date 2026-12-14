#pragma once
// Falling rain (docs/RAIN.md "Falling rain"): thin streaks in a box about the eyes, drawn in the eyes' pass after the
// sky and before the blended meshes (shaders/rain.vert, rain.frag). Each drop's place is hashed from its number and
// shifted by how far the rain has fallen, wrapped in the box in world space (so the drops stay where they are in the
// world as the eyes move); each streak is the way the drop moves relative to the eyes in a short time, a quad turned
// towards the middle of the eyes (the same shape for both) and at least about a pixel wide, fainter as thinner. Their
// light is added (the background shows through, lighter); the target's alpha marked as a moving item's (temporal
// antialiasing takes no history there). No drop falls inside the car's box nor under the track's topmost surface (a
// bridge, a roof). The drops are lit by the track's lamps (the lights on the ground below them, where the renderer has
// them) and, in their beams, by the player's headlamps.

#include "render/math3d.h"

#include <string>
#include <string_view>

namespace openac::render {

namespace gr = gt3r::render;

// Where the rain lands about the eyes (docs/RAIN.md "Splashes"): a near square (the splashes' full count, `kNear`
// metres each way) and rings about it out to the reach, each twice as far out as the last, its splashes a quarter as
// dense and twice the size (so they cover as much of the view), drawn as crowns alone. Distances are the larger of the
// two across the ground (x, z) from the eyes: a ring fades in over [kFade x its inner edge, its inner edge] as the one
// within fades out, and out towards its outer edge (the last one's: the reach). Each ring's slots lie in rectangles
// about the eyes (the near square; four about each ring, a pinwheel around the square within): a slot puts a splash
// at a place hashed from its number and its cycle, wrapped into its rectangle in world coordinates.
struct SplashLayout {
    static constexpr int kRings = 3, kSections = 1 + 4 * (kRings - 1);
    static constexpr float kNear = 9, kFade = 0.7f, kFarthest = kNear * 4;
    struct Ring {
        float inner = 0, outer = 0; // its edges, metres (inner 0: the near square)
        float fade_in = 0, fade_out = 0; // where it starts fading in (towards `inner`) and out (towards `outer`), metres
        float scale = 1;            // its splashes' size, times the near ones'
        float period = 0.6f;        // a slot's, seconds
        float rate = 0;             // its splashes a square metre a second
        bool ripples = true;        // its splashes on standing water ripple (else crowns alone)
    };
    // A rectangle (x0..x1, z0..z1 metres from the eyes) and its slots (first..first + count - 1 of the draw's).
    struct Section {
        float x0 = 0, z0 = 0, x1 = 0, z1 = 0;
        int first = 0, count = 0, ring = 0;
    };
    int rings = 0, sections = 0, total = 0;
    Ring ring[kRings];
    Section section[kSections];
};

// The splashes' look set by hand (the headset's debug panel; docs/RAIN.md "Splashes"), for tuning by eye: the defaults
// are the splashes as drawn without it.
struct SplashTuning {
    float beam = 1;              // the player's headlamps' light on them, times
    float beam_range = 1;        // the headlamps' reach for them, times (their light falls as (1 - distance / reach)^2)
    float crown_alpha = 1, ripple_alpha = 1; // the crowns' and the ripples' alpha, times
    float crown_unlit = 0.74f;   // a crown's alpha out of the headlamps' beams, times (crown_alpha full in them; set by eye)
    float ground_light = 1;      // the share of the track's lamps' light on the ground (the lights on the ground's maps) they take
    float haze_light = 1;        // the share of the haze's colour (their own light) they take
    float knee = 0.8f;           // a crown's light eased off past this: times 1 / (1 + its brightest channel / knee) (set by eye)
    float ring_size[SplashLayout::kRings - 1] = {2, 4}; // the rings' splashes' size, times the near ones'
    float ring_fainter = 1;      // a ring's crowns' alpha over its size to this power (1: as much light in all as a near one's)
    float fade = SplashLayout::kFade;     // a ring fades in over (fade x its inner edge .. its inner edge), the one within out
    float outer_fade = SplashLayout::kFade; // the last fades out over (outer_fade x the reach .. the reach)
    float crown_height = 0.022f, crown_width = 0.03f; // a near crown's at its fullest, metres (before its spread; the height set by eye)
    bool operator==(const SplashTuning&) const = default;
};
// As text, --splash-tuning's: "beam=1,beamrange=1,crowns=1,unlit=0.74,ripples=1,lamps=1,sky=1,knee=0.8,ring2=2,ring3=4,fainter=1,
// fade=0.7,outer=0.7,height=0.022,width=0.03". And read from it, into `t` (the names not given as they were): false at a name or number
// it does not know.
std::string splash_tuning_text(const SplashTuning& t);
bool read_splash_tuning(std::string_view text, SplashTuning& t);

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
    bool lamp_light = true; // lit by the track's lamps too (the lights on the ground below them, where they are drawn)
    // Where they land (shaders/splash.vert, .frag; docs/RAIN.md "Splashes"): the slots of `splash` (rings about the
    // eyes, splash_layout), each once its ring's period putting a splash somewhere new in its rectangle about the eyes,
    // on the ground of its ring's grid (kGround cells a side of `ground_cell[g]` metres, its corner at (ground_x[g],
    // ground_z[g])): each cell's height at its middle, its slopes along x and z, and its kind (0 none, 1 soft ground, 2
    // firm: the road, kerbs, the pit lane); `ground_version` counts the grids' changes. On firm ground in the near
    // square, `ripples` of them (standing water's share) ring out as ripples; the rest throw up a crown. Lit as the drops
    // are, by the same lamps.
    SplashLayout splash;
    float splash_time = 0;         // seconds, modulo a whole number of every ring's periods
    float crown_life = 0.12f, ripple_life = 0.5f;
    float ripples = 0;             // 0..1
    float splash_size = 1;         // their size, by the drops' (larger in heavier rain)
    float splash_alpha = 0.9f;
    SplashTuning splash_tuning;    // (set by hand: the headset's debug panel)
    static constexpr int kGround = 16, kGrounds = SplashLayout::kRings;
    float ground_x[kGrounds] = {}, ground_z[kGrounds] = {}, ground_cell[kGrounds] = {};
    float ground[kGrounds][kGround * kGround][4] = {};
    unsigned ground_version = 0;
};

// How many drops are drawn for rain of `intensity` (light/rain.h) seen at `speed` m/s: more as it rains harder, fewer
// as the eyes go faster (the streaks lengthen and fly at the eyes).
int rain_drop_count(float intensity, float speed);
// How fast they fall, m/s: from drizzle's small drops to a downpour's large ones.
float rain_fall_speed(float intensity);
// How many splash slots land rain of `intensity` in the near square about eyes going at `speed` m/s (fewer the faster:
// they pass unseen).
int rain_splash_count(float intensity, float speed);
// The splashes' rings for rain of `intensity` about eyes going at `speed` m/s, out to `reach` metres (kNear to
// kFarthest; kNear: the near square alone): the near square's slots each once `near_period` (rain_splash_count of
// them), the rings' each once `far_period` (a crown's life or a little more: they hold no ripples), each ring's rate
// fewer the faster as the near square's but by its distance (the far ground ahead stays in view for longer). `tuning`:
// the rings' sizes and fades (SplashTuning::ring_size, fade, outer_fade).
SplashLayout splash_layout(float intensity, float speed, float reach, const SplashTuning& tuning = {}, float near_period = 0.6f,
                           float far_period = 0.15f);
// How much a ring's splashes show at `r` metres from the eyes (the larger of the two across the ground): 1 within it,
// eased in and out over its fades (splash.vert's); a ring's weight and the one's within it sum to 1.
float splash_ring_weight(const SplashLayout::Ring& ring, float r);

} // namespace openac::render
