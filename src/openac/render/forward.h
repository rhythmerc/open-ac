#pragma once
// The forward renderer, first pass: models' opaque, alpha-tested and blended primitives, textured (and layered with their
// materials' detail pictures, render/surface.h), lit by one sun (diffuse and specular) and an ambient light with each
// material's own weights (scene::Material: ambient, diffuse, specular, shininess, emission), into one view or into a
// headset's two eyes in one pass (multiview: SDL_BeginGPURenderPassWithViews, a target of two layers). Meshes outside
// every view are skipped. Opaque meshes are drawn first, nearest first and with a shader that never discards (so the GPU
// rejects hidden pixels before shading them), then alpha-tested ones, nearest first, then blended ones, farthest first.
// Depth is reversed (the engine's render::frustum): clear it to 0.
//
// The sun casts shadows from shadow maps, layers of one depth texture sampled with four filtered comparisons:
// - the track's (items that do not move): up to three cascades, each a square around the eyes reaching its distance
//   (both eyes share them), placed on a grid of a quarter of that distance: a cascade is drawn again only when the eyes
//   cross into another cell of its grid (or the sun moves), at most one in a frame, not every frame;
// - the moving items' (the car): one more layer around them alone, drawn every frame;
// - the travelling items' (the other cars, Item::travels): one more around the eyes, drawn every frame one is in its reach.
// Meshes cast shadows by MeshSurface::casts_shadows; alpha-tested ones cut out by their picture's alpha, blended ones
// none. A mesh with draw distances (MeshSurface::lod_in, lod_out) is drawn only while its centre is that far from the
// eyes; it casts while the eyes may see it from anywhere in the map's square.
//
// The sky is drawn from the weather's colours with its clouds over it: the game's pictures (set_clouds), or our own
// procedural clouds (Lighting::Sky::procedural; render/cloud_cache.h, refreshed a slice a frame by update_clouds).
//
// Reflections (a material's fresnel) show the reflection map: a cube of the track and the sky as seen from the car's
// middle (draw_reflection), stored as drawn; until it is drawn, the sky alone. A material sees it as blurred as its gloss
// (its specular exponent n, times its txMaps green) makes it: about 90 / n degrees (docs/formats/assetto_corsa.md).
//
// A car's mirrors (MeshSurface::mirror) show what is behind (draw_mirror), unlit, drawn cheaply: one picture they share,
// or each its own reflection (perspective), for each eye (stereo) or one for both.
//
// Colours are lit in display space, as AC draws without its post-processing: the pictures' values as stored, the lit
// colour written as it is (Target::srgb: raised to the power 2.2 first, which the target's encoding takes back); or,
// with Lighting::linear, in linear light.

#include "openac/render/shadow_turns.h"
#include "openac/render/lights.h"
#include "openac/render/surface.h"

#include "render/gpu_context.h"
#include "render/gpu_model.h"
#include "openac/render/draw_reach.h"
#include "render/math3d.h"
#include "openac/render/rain_drops.h"
#include "openac/render/windscreen.h"

#include <atomic>
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <array>
#include <memory>
#include <vector>

namespace openac::render {

namespace gr = gt3r::render;

struct CloudSky;
class CloudShadows; // render/clouds.h
struct GroundLightUniforms; // (forward.cpp: rain.vert's and splash.vert's)
class CloudCache; // render/cloud_cache.h

// The views' far plane, metres: beyond anything a track draws (Eiger Nordwand's mountains stand past 5 km), in a window and
// a headset alike. Depth is reversed, in floats: a farther plane costs no precision.
inline constexpr float kFarPlane = 100000.0f;

// The views a pass draws: one, or a headset's two eyes in a multiview pass.
struct Views {
    gr::Mat4 view_proj[2]; // world -> clip
    gr::Vec3 eye[2];       // the eyes in the world
    int count = 1;
    // Draw distances are AC's at a vertical FOV of 80 degrees: a mesh's distance is weighed by the view's vertical FOV
    // over 80 (docs/STREAMING.md, "What a draw distance is measured from").
    float lod_scale = 1;
    // Our own draw distances in their place, for a track's meshes (render/draw_reach.h).
    bool lod_nearest = false;
    ReachRule reach() const { return {lod_scale, lod_nearest}; }
};

// Views::lod_scale for a vertical FOV in degrees.
inline float lod_scale_for(float fov_degrees) { return fov_degrees > 0 ? fov_degrees / 80.0f : 1.0f; }

// A headset's: its eyes see some 96 degrees, at which AC's rule takes a track's road away from under the car (the
// Nordschleife's asphalt is drawn to 750 m from the middle of pieces 1.5 km across). So no shorter than AC draws from its
// own cockpit's camera, which tracks are made for. A streamed track's by the eyes' own FOV: its scale chooses its cells'
// detail and what is read too.
inline constexpr float kCockpitFov = 56.0f;
inline float headset_lod_scale(float fov_degrees, bool streamed) {
    const float own = lod_scale_for(fov_degrees), cockpit = lod_scale_for(kCockpitFov);
    return streamed || own < cockpit ? own : cockpit;
}

// Space warp's steady edges (shaders/motion_edges.frag): the most the motions of two things carried with the eyes' car
// differ, texels a frame of a w x h picture, where they are within `reach` texels of each other and of any reversed depth
// up to `nearest`: none with the head still in the car, more the faster it moves (near things then pass far ones).
// `held`: this frame's normalized device coordinates -> the last frame's clip space, for a point carried with the car.
float carried_spread(const gr::Mat4& held, int w, int h, float reach, float nearest);

// A material's emission set each frame (a track's CSP material adjustment, MeshSurface::adjust): from `off` to `on` by
// `share`, a side the material's own when its flag says so.
struct GlowAdjust {
    gr::Vec3 on{}, off{};
    bool own_on = false, own_off = true;
    float share = 0;
};

// A lightning bolt as drawn (shaders/bolt.vert; light/bolt.h its shape): its segments' ends as ways from the eyes
// (world, unit) with their light (0..1), the main channel's first; each part's light now; the glow about the channel
// (radians) and about where it leaves the clouds. Drawn as ribbons at infinity, only while lit.
struct BoltLook {
    static constexpr int kMostSegments = 184;
    struct End {
        gr::Vec3 way;
        float light = 1;
    };
    std::vector<std::array<End, 2>> segments;
    int main = 0;
    float main_light = 0, branch_light = 0;
    float glow = 0.006f;
    gr::Vec3 top{0, 1, 0};
    float top_glow = 0.12f, top_light = 0;
};

// Linear light: 1 lights a white surface to its full brightness.
struct Lighting {
    // The emissions set this frame for meshes with MeshSurface::adjust (null: each mesh its material's own); kept by
    // the caller while drawn.
    const std::vector<GlowAdjust>* glow_adjust = nullptr;
    // Lights besides the sun, in the world (render/lights.h; null: none): ForwardRenderer::upload_lights takes them to
    // the GPU once a frame.
    const std::vector<Light>* lights = nullptr;
    gr::Vec3 sun{0.35f, 0.85f, 0.4f}; // towards the sun (normalized on use)
    float sun_strength = 1.0f;
    gr::Vec3 sun_color{1, 1, 1};       // times sun_strength
    float highlight = 1;               // the sun's specular, times this (linear: added in display space)
    gr::Vec3 ambient{0.45f, 0.5f, 0.55f};
    // Where a car's own body hides the sky (render/sky_visibility.h: under its roof), the ambient light counts this
    // share of itself, all of it where the sky is open: 1 as AC has it (its cars' pictures hold their own shade), and
    // `cabin_bounce` is added there: the sun's light thrown back by what it lights about the car (light/cabin.h).
    float cabin_ambient = 1;
    gr::Vec3 cabin_bounce{0, 0, 0};
    // The sky's colours in display space, as the weather gives them (shaders/sky.glsl): at the horizon, straight up,
    // the sun's (its glow) and the ambient light's (what the fog takes the sky towards); the share of the sky the fog
    // hides. The clouds (ForwardRenderer::set_clouds) are lit by the weather's: how much of the sky they hide
    // (COVER), the share of their colour that is their own (CUTOFF) and that colour (COLOR). Drawn so in either kind
    // of lighting.
    struct Sky {
        gr::Vec3 horizon{0.27f, 0.32f, 0.4f}, overhead{0.07f, 0.15f, 0.3f};
        gr::Vec3 sun{1, 1, 1}, ambient{0.45f, 0.5f, 0.55f};
        float fog = 0;
        float cloud_cover = 0, cloud_cutoff = 0, cloud_color = 0;
        // Past AC's day (light::day_light): the way to the sun for its glow and disc while the light is the moon's
        // (zero: Lighting::sun), the way to the moon and its disc's colour (zero: no moon), the stars' brightness (0:
        // none) and the sky's turn that carries them (about this axis, radians).
        gr::Vec3 glow{}, moon{}, moon_color{};
        float stars = 0;
        float star_limit = 5.1f; // the faintest seen overhead, magnitudes (light::star_limit)
        // The share of the night sky's light that is moonlight the air scatters, brighter about the moon and least a
        // quarter turn from it (light::moon_glow; 0: the same all round).
        float moonlit = 0;
        // The day's sky from a table (light::simulate_sky; null: the two colours above): light::Atmosphere's, its share of the
        // sky, its level (linear light), where the sun's height is in it and its haze's colour.
        const std::vector<float>* simulated = nullptr;
        float sim_share = 0, sim_level = 0, sim_sun = 0;
        gr::Vec3 sim_haze{1, 1, 1};
        float sun_glare = 0;  // the sun's disc and glare, and the sky about it short of white (0: as AC has it)
        float moon_glare = 0; // the moon's glare, and its light within the clouds before it (0: a faint glow alone)
        gr::Vec3 turn_axis{0, 0, 1};
        float turn = 0;
        // Procedural clouds instead of the game's pictures (render/clouds.h; null: the pictures, as set_clouds has
        // them), kept by the caller while drawn; and the light they are lit by (display space: the sun's, or the
        // moon's by night) from this way (zero: Lighting::sun).
        const CloudSky* procedural = nullptr;
        gr::Vec3 cloud_light{}, cloud_light_dir{};
        float cloud_level = 1; // their light from it and from the ground, times this (the sky's own has it already)
        // A thunderstorm's lightning (light/storm.h), added as the sky is drawn (never into the clouds' cube, which is
        // refreshed a band at a time): its flash lighting the clouds from within, brightest the way it struck
        // (`flash_dir`, world, unit), the clear sky a little (`flash` 0: none).
        gr::Vec3 flash_dir{0, 1, 0};
        float flash = 0;
        float night = 0; // the share of night (light::night_share): 0 by day, 1 in the night's depth
    } sky;
    // How far the haze (the fog) towards the sun goes to its light, bright and warm, rather than the fog's own colour (0: as AC
    // has it, the same all round).
    float sun_haze = 0;
    gr::Vec3 haze_colour{0, 0, 0}; // that light's colour, display space (zero: light::sun_glow's hue)
    // The eyes' picture times this (0: as it is; light/exposure.h, linear light alone), and how far the brightest of it is
    // bent short of white (0 .. 1, and 2 times which curve; shaders/expose.glsl). The mirrors' picture and the reflection map are kept as lit.
    float exposure = 0, exposure_curve = 0;
    float exposure_hue = 0; // how far ACES's curve keeps the light's hue (light::ExposureTuning::hue)
    float exposure_toe = 0; // how far its toe is let up, 0 .. 3 (light::ExposureTuning::toe_let_up)
    // The clouds' shadows over the ground (null: none drawn), kept by the caller while drawn.
    const CloudShadows* cloud_shadows = nullptr;
    // A lightning bolt (null: none), kept by the caller while drawn: drawn after the sky in the eyes' pass alone.
    const BoltLook* bolt = nullptr;
    gr::Vec3 fog{0.6f, 0.7f, 0.85f};
    // The fog's share z metres away: fog_blend tanh(4 z / fog_distance) (fog_blend 0: none).
    float fog_blend = 0, fog_distance = 1;
    // z is the depth along the view, as AC has it; or the distance from the eye (a headset: the fog stays as it is as
    // the head turns).
    bool fog_round = false;
    // Falling rain and where it lands (render/rain_drops.h; null or neither: none), kept by the caller while drawn.
    const RainDrops* rain = nullptr;
    // The rain on the player's car's windscreen (render/windscreen.h; null or off: none), kept by the caller while drawn.
    const Windscreen* windscreen = nullptr;
    // The rain's (light/rain.h): how wet the surfaces are and how much water stands on the road, 0..1 each; the
    // materials' numbers changed by them (render/wet.h). Both 0: dry.
    float wetness = 0, water = 0;
    // A wet road's water varies over it (ForwardRenderer::draw_puddles; render/wet.h PuddleShading): puddles where it
    // collects, damp where it drains. Else it is wet alike all over.
    bool puddles = false;
    bool steady_reflections = false; // light::Look::steady_reflections
    // The lamps' glints on the cars (light::Look::car_glints; docs/LIGHTING.md "Lamps on cars"): each lamp's highlight
    // as a car's mirror shows it (its share, as sharp as its reflection, normalized), and the reflection map's lamps
    // (a CSP config's glow) held at kCubeGlowMost rather than at the display's white.
    bool car_glints = false;
    // How wet the cars are (light::Look::car_wet; docs/RAIN.md "Wet cars"), 0..1: their paint, glass and chrome
    // mirror more and more sharply, their other parts darker and glossier with water's own mirror, as far as they see
    // the sky. 0: dry.
    float car_wetness = 0;
    // With the puddles, rain landing on the road past the splashes drawn about the eyes (the eyes' shader's
    // rain_landing; light/drops.h RainLanding): the drops a square metre holds at once (0: none), how long each rings
    // out (seconds), the share of that it splashes, the lamps' light a splash throws back (m^2 of white facing them),
    // its ripple's tilt at most and its crest's radius at most (metres), the finest cells (metres); the eyes' distance
    // inside which the splashes drawn about them stand for it (metres; 0: none); and the time, seconds.
    struct Landing {
        float at_once = 0, life = 0.4f, splash = 0.25f, light = 0, tilt = 0.2f, radius = 0.07f, cell = 0.1f, near = 0;
        double time = 0;
    } landing;
    // How far the road is under the eyes, metres (0: not known): the plane a wet road mirrors the lamps in
    // (render/wet_lamps.h).
    float road_below = 0;
    // Lit in linear light: the pictures decoded first (to the power 2.2), the result encoded for the target, the
    // colours above taken as linear. Else in display space (the pictures' values as stored, the result as it is).
    bool linear = false;
    // What the drive's settings leave possible at all, for the eyes' shaders (ShaderSwitches): wet (rain on the
    // surfaces or the cars: wetness, water, puddles, car_wetness) and the haze towards the sun (sun_haze). False: never
    // this drive, their code left out (a frame that has them all the same is drawn with it, made again).
    bool may_wet = true, may_haze = true;
    int may_curves = 0; // the exposure's curves (light::ExposureTuning::Curve) it can have, 1 << each; 32: ACES without its toe
    int next_curves = 0; // those it will have when day or night comes: its shaders kept ready beside (none made then: no hitch)
};

// The eyes' shader's switches (forward.frag's specialization constants), from the drive's settings
// (ForwardRenderer::switches_for): what a drive can never have is left out of the code the GPU runs; and a part turned
// off to time it is gone from the shader rather than passed over.
struct ShaderSwitches {
    int linear = 2;         // 0 display space, 1 linear light, 2 either (Lighting::linear read at each draw)
    bool shadows = true;    // false: no shadow maps (ShadowOptions size 0)
    bool reflection = true; // false: no reflection map (ReflectionOptions size 0)
    bool wet = true;        // false: never wet (Lighting::may_wet)
    bool haze = true;       // false: no haze towards the sun (Lighting::may_haze)
    int curves = 63;        // the exposure's curves in it (Lighting::may_curves; 0: none, and no exposure)
    bool operator==(const ShaderSwitches&) const = default;
};

struct ShadowOptions {
    int size = 2048;                        // each cascade's map, texels a side; 0: no shadows
    int cascades = 3;                       // 1 .. 3
    float distance[3] = {12, 60, 300};      // each cascade's reach, metres around the eyes (the last: where shadows end)
    float travelling = 100;                 // the travelling items' map's, faded out over its last fifth; 0: they cast none
    // None drawn (nor read) while the sun gives no light (Lighting::sun_strength or its colour 0: rain, AC's overcast
    // weathers, the dusk before the moon's light): the picture the same. False: drawn anyway (to compare).
    bool skip_dark = true;
    // Cast by the moon too, where its light is the scene's (Lighting::Sky::glow set); false: none by night, its light
    // falling everywhere.
    bool moon = true;
    // The cars' shadows from lighter meshes: the player's from its shadow mesh (render/shadow_mesh.h), the others' from
    // their plainest level (Item::Casts). False: from the player's own meshes, and the others' level before that.
    bool light = false;
};

struct ReflectionOptions {
    int size = 128; // the reflection map's side, texels; 0: reflections show the sky alone
    int faces = 1;  // of its six faces, how many are drawn again each frame (1 to 6; 6: all of it every frame)
    // Looked up as from where the car is now, not where each face was drawn: what it shows taken as on a sphere of this
    // radius about the car, metres (0: as drawn). A face drawn frames ago then does not drag behind at speed.
    float proxy = 15.0f;
};

struct MirrorOptions {
    int width = 512; // the mirrors' pictures' longer side, texels (the shared picture's height a quarter of it); 0:
                     // none (the mirrors show their own material)
};

struct TemporalOptions; // render/temporal.h

// How the mirrors are drawn this frame (a car's).
struct Mirror {
    // The shared picture: from this frame's origin looking along its -z, its y up, its x to the picture's right.
    gr::Mat4 from;
    float fov = 10;    // the shared picture's height, degrees (its width four times it, nearly)
    float far = 400;   // what is farther away (metres) is left out, either way
    // Each mirror its own reflection of the eyes' view through its plane (MeshSurface::mirror_*), the car itself in
    // it; else the shared picture at the mirrors' UVs, without the car.
    bool perspective = false;
    // A picture for each eye (a headset's two views): seen with depth. The shared one from each eye, looking back.
    bool stereo = false;
    int samples = 1; // 2: the pictures' edges smoothed (drawn with two samples a texel), where the device can
    // Temporal antialiasing of the pictures (render/temporal.h), each with its own history; null: none. For the call.
    const TemporalOptions* temporal = nullptr;
};

// A weather's clouds: pictures (their alpha their shade and how much they hide), each on a quad facing the eyes at
// infinity.
struct Clouds {
    struct Picture {
        uint32_t width = 0, height = 0;
        std::vector<uint32_t> rgba; // row-major, memory order R, G, B, A
    };
    struct Quad {
        gr::Vec3 centre;    // towards its middle (unit)
        gr::Vec3 right, up; // half its sides, on the plane one unit away (its picture's left edge at centre - right)
        int picture = 0;
    };
    std::vector<Picture> pictures;
    std::vector<Quad> quads; // each over those before it
    int size = 1024;         // the cloud map's side, texels
};

// Face f of a cube (+x, -x, +y, -y, +z, -z) seen from c, as a view to draw it with (forward.cpp).
gr::Mat4 cube_face(int f, const gr::Vec3& c, float near);

class ForwardRenderer {
public:
    struct Target {
        SDL_GPUTextureFormat color = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUTextureFormat depth = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
        SDL_GPUSampleCount samples = SDL_GPU_SAMPLECOUNT_1;
        bool srgb = false; // the color target encodes sRGB itself
        Uint32 views = 1;  // 2: multiview passes (the device's SDL_PROP_GPU_DEVICE_MAX_VIEWS_NUMBER >= 2)
        bool density_map = false; // the passes have a fragment density map (a headset's foveation: SDL_UseGPUXRFragmentDensityMap)
    };
    // `first_light`: the first frames' lighting, so that the eyes' shaders are made for its drive's switches at once
    // (null: as compiled, made again for them at the first frame).
    ForwardRenderer(gr::GpuContext& ctx, const Target& target, const ShadowOptions& shadows = {},
                    const ReflectionOptions& reflection = {}, const MirrorOptions& mirror = {}, const Lighting* first_light = nullptr);
    ~ForwardRenderer();
    ForwardRenderer(const ForwardRenderer&) = delete;
    ForwardRenderer& operator=(const ForwardRenderer&) = delete;
    bool valid() const {
        const EyePipelines& e = eye_pipelines_[TileLights];
        return e.opaque && e.cutout && e.blended && shadow_texture_ && shadow_sampler_;
    }
    bool shadows() const { return shadow_opaque_ != nullptr; }
    // The eyes' passes drawn with another number of samples (the targets given to them must have it). Their pipelines
    // for it are made by prepare_samples (or here, if not prepared) and those of the count before kept, so that changing
    // back and forth between two counts makes nothing (TAA Auto's change: no hitch). False where they cannot be made.
    bool use_samples(SDL_GPUSampleCount samples);
    bool prepare_samples(SDL_GPUSampleCount samples);
    SDL_GPUSampleCount samples() const { return target_.samples; }
    void set_skip_dark_shadows(bool on) { shadow_options_.skip_dark = on; }
    void set_light_shadows(bool on) { shadow_options_.light = on; }
    void set_moon_shadows(bool on) { shadow_options_.moon = on; }
    bool moon_shadows() const { return shadow_options_.moon; }

    // A model and where it stands.
    struct Item {
        const gr::GpuModel* model = nullptr;
        gr::Mat4 placement; // object -> world
        const std::vector<MeshSurface>* surfaces = nullptr; // one per mesh of the model; null: plain, all cast shadows
        bool moves = false; // its shadow drawn every frame into the moving items' map (else into the track's cascades)
        gr::Vec3 box_lo{1, 1, 1}, box_hi{0, 0, 0}; // its model's box (object space), when known (lo <= hi): the moving
                                                   // items' map is fitted to it (else to its meshes' spheres)
        bool hidden = false;                       // not drawn at all (a lamp that is off)
        bool mirrors_only = false;                 // drawn only into the mirrors' own reflections (a cabin's stand-in)
        const std::vector<char>* shown = nullptr;  // per mesh: drawn when nonzero; null: every mesh (a readout's glyphs)
        // Per mesh: its materials' emission replaced by rgb when w > 0 (a car's lamp lit); null: their own.
        const std::vector<std::array<float, 4>>* glow = nullptr;
        // A wheel's turning about its axle, the last of placement's transforms (placement = ... * spin): space warp's
        // motion vectors leave it out (they move it with what carries it, its turn as this frame's), since a fast
        // turn's vectors would point any way.
        bool spins = false;
        gr::Mat4 spin;
        // A thing of the world that goes its own way (another car), not with the eyes: drawn as the world is, with its own
        // motion and its shadow in the travelling items' map; not in the reflection map. (Not with `moves`.)
        bool travels = false;
        // Always: hidden too (one detail level casts for all); WhenLight, WhenWhole: so while ShadowOptions::light is on, or
        // off, and not at all else.
        enum class Casts { AsDrawn, Always, Never, WhenLight, WhenWhole };
        Casts casts = Casts::AsDrawn;
        bool casting(bool light) const {
            return casts == Casts::AsDrawn ? !hidden : casts == Casts::Always || casts == (light ? Casts::WhenLight : Casts::WhenWhole);
        }
        bool has(size_t mesh) const { return !shown || (mesh < shown->size() && (*shown)[mesh]); } // (hidden or not)
        bool drawn(size_t mesh) const { return !hidden && has(mesh); }
    };
    struct Stats {
        int meshes = 0, draws = 0, culled = 0;
        long long triangles = 0;                 // drawn into the eyes' passes
        // Those by the distance to the mesh's sphere (within 300 m, 1 km, 3 km, farther) and by its radius's angle from
        // the eyes (under 0.1, 0.4, 1.6 degrees, more: at a headset's 20 pixels a degree, under 2, 8, 32 pixels).
        long long by_distance[4] = {}, by_size[4] = {};
        int shadow_draws = 0, shadow_culled = 0; // over every cascade
        int shadow_cascades = 0;                 // the track's cascades drawn again
        long long shadow_triangles = 0;
        int reflection_draws = 0;                // into the reflection map's faces
        long long reflection_triangles = 0;
        int mirror_draws = 0;                    // into the mirrors' pictures
        long long mirror_triangles = 0;
    };
    // What each pass drew since the last take_tally(), by whose it is: the player's car (and what else moves with the eyes),
    // the other cars (Item::travels), the world. Two eyes drawn at once count once. For the headset's log.
    struct Tally {
        enum Pass { Eyes, Motion, Shadows, Mirrors, Reflection, kPasses };
        enum Whose { Own, Others, World, kWhose };
        long long triangles[kPasses][kWhose] = {};
        int draws[kPasses][kWhose] = {};
        void add(Pass pass, const Item& item, long long count) {
            const Whose w = item.travels ? Others : item.moves ? Own : World;
            triangles[pass][w] += count, ++draws[pass][w];
        }
    };
    Tally take_tally() {
        const Tally t = tally_;
        tally_ = {};
        return t;
    }
    // The sun's shadow maps for these views (a headset's two eyes at once), each layer in a pass of its own: once a
    // frame, before the passes draw() draws into. draw() samples the maps the last call drew; none before the first,
    // and none after a call while the sun gives no light (ShadowOptions::skip_dark).
    void draw_shadows(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views, const Lighting& light,
                      Stats* stats = nullptr);
    // `light.lights` around the views' eyes, for this frame's draws (and the splashes' ground, light.rain, when it has
    // changed): once a frame, outside any pass, before them (none drawn until it is called).
    void upload_lights(SDL_GPUCommandBuffer* cmd, const Lighting& light, const Views& views);
    // The last upload_lights's grid, for the timings' logs: what a pixel weighs is its tile's lights.
    struct LightStats {
        int listed = 0, in_grid = 0; // the lights given; those reaching the grid
        float near_mean = 0;         // lights per tile over the 5 x 5 tiles about the eyes (80 m across)
        int most = 0;                // the most in a tile (LightGrid::kPerTile at most)
        int full = 0;                // tiles holding as many as they may (some lights may be left out)
        double build_ms = 0;         // the grid's build on the CPU
    };
    const LightStats& light_stats() const { return light_stats_; }
    // The most lights a tile holds, those lighting the most of it (render::LightTiles): up to LightGrid::kPerTile; 0:
    // none drawn (to measure their cost).
    void set_lights_per_tile(int n) { lights_per_tile_ = n; }
    // An experiment (docs/LIGHTING.md "Lights by the draw"): the eyes' pixels take up to n lights (1..16) listed for
    // each draw as uniforms, the brightest near the eyes of those reaching its mesh, in place of their tile's or the
    // lights at low resolution; 0: as before.
    void set_lights_draw(int n) { lights_draw_ = std::clamp(n, 0, 16); }
    // The moving items' (the cars') pixels take up to n lights listed for each of their draws (as set_lights_draw's) where
    // the rest of the eyes take the lights at low resolution, whose single direction lights a cabin poorly; 0: as the
    // rest.
    void set_lights_car(int n) { lights_car_ = std::clamp(n, 0, 16); }
    // An experiment (docs/LIGHTING_COST.md; LightTiles::bound_spots): spots' records carry the sphere about their cone,
    // tested first.
    void set_lights_bound(bool on) { light_tiles_.bound_spots = on; }
    // An experiment (docs/LIGHTING_COST.md): with the lights at low resolution, the eyes' opaque and cut-out meshes that
    // no light of the grid reaches (their sphere against each light's of their tiles, and a spot's cone) drawn with the
    // form without lights' code (NO_LIGHTS), in a round of their own before the rest; off: every mesh takes the lights.
    void set_lights_cull_draws(bool on) { lights_cull_draws_ = on; }
    // The eyes' opaque and cut-out meshes of the cars (moving or travelling) drawn first, before the track's: from the
    // seat the car's own body covers much of the view, and the round of meshes no light reaches (above) would put far
    // track before it. On: about 1 ms less of the eyes on the Quest (docs/LIGHTING_COST.md "Cars first").
    void set_cars_first(bool on) { cars_first_ = on; }
    // The lights at low resolution's eyes in their lean forms (true): the meshes on the ground (MeshSurface::ground_lit)
    // with the lights on the ground's look-up, the rest without, none with the sixteen texels' search (forward.frag
    // LOW_GROUND, LOW_SEARCH). False: every mesh in the whole form, both in it (as before 2026-12-20), for comparisons.
    void set_low_forms(bool lean) { low_forms_ = lean; }
    // The eyes' shaders made for the drive's switches (true; switches_for), or as compiled, every part read from the
    // uniforms at each draw (false: for comparisons). Their pipelines made again (upload_lights) whenever the switches
    // a frame asks for change: a setting changed, or a frame needing a part left out.
    void set_specialized(bool on) { specialized_ = on; }
    ShaderSwitches switches_for(const Lighting& light) const;
    const ShaderSwitches& switches() const { return switches_; }
    // For making them ahead of a drive (app/shader_builder.h), into the device's pipeline cache: the eyes' shaders and
    // pipelines for these made and let go. And who watches it: each pipeline made counted, none made once stopped.
    bool build_switches(const ShaderSwitches& s);
    struct BuildWatch {
        std::atomic<int> made{0};
        std::atomic<bool> stop{false};
    };
    static void set_build_watch(BuildWatch* watch); // (one renderer at a time; null: none)
    static uint64_t shaders_id();                   // of the eyes' shaders in this build: another where any has changed
    // The draws so drawn without lights' code, and all the eyes' opaque and cut-out draws, in the last draw().
    int unlit_draws() const { return unlit_draws_; }
    int lit_draws() const { return lit_draws_; }
    // The most of its tile's lights (the first, those lighting the most of it) a mirror's picture takes at a pixel: 0
    // all of them. (A mirror is small and seen at the side: its pixels cost as the eyes' did before the lights were
    // taken at low resolution.)
    void set_mirror_lights(int n) { mirror_lights_ = n; }
    // The lamps a wet road mirrors (render/wet_lamps.h): their map's side, texels (16 to 1024), made by
    // upload_lights each frame the road is wet and lamps shine; 0: none.
    void set_wet_lamps(int side) { wet_lamps_side_ = side > 0 ? std::clamp(side, 16, 1024) : 0; }
    // Puddles (docs/RAIN.md "Puddles"; Lighting::puddles, while the road is wet): their map over a square of the world
    // about the eyes, kPuddleTexels a side of kPuddleTexel metres, placed on a grid of an eighth of its side and made
    // again when the eyes move onto another square of it or the world there changes (world_changed): the still items'
    // roads (MeshSurface::Wet::Road) drawn straight down, their height, then at each texel how deep water would collect
    // against the road around it (shaders/puddles.frag); and once, the pavement's small hollows over a tile repeated over
    // the world. The eyes' road pixels read each once. Once a frame, outside any pass, before draw().
    void draw_puddles(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views, const Lighting& light);
    static constexpr int kPuddleTexels = 512;
    static constexpr float kPuddleTexel = 0.5f;
    // The reflection map: the items that do not move (the track) and the sky, as seen from the middle of the moving
    // items' boxes (the car; else the eyes' middle), into a cube, ReflectionOptions::faces of its six faces a frame
    // (all six the first time), drawn as draw() draws them without reflections, then its smaller levels made; meshes covering under about two of its texels, blended
    // ones and the moving items are left out. Once a frame after draw_shadows(), before the passes draw() draws into.
    void draw_reflection(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& views, const Lighting& light,
                         Stats* stats = nullptr);
    // Its size and how often it is drawn, from now on (a new size: the map made again, the sky alone until it is drawn).
    void set_reflection(const ReflectionOptions& reflection);
    const ReflectionOptions& reflection() const { return reflection_options_; }
    // What the mirrors show (`mirror`: null with the mirrors off: they show their own material), drawn only for the
    // mirrors in `views` (the eyes' this frame), as cheaply as it can be: one sample a pixel, no shadows, reflections,
    // blended meshes or mirrors; meshes beyond `mirror.far` or covering under about two texels left out; a mesh with
    // draw distances taken as if three times as far (its farther, plainer stand-ins). Once a frame, before the passes
    // draw() draws into.
    // - Shared (not `perspective`): one picture, 4:1, which each mirror shows at its UVs (a car's mirrors.ini meshes
    //   are mapped onto one: the middle for the mirror inside, the sides for the outer ones), drawn from
    //   `mirror.from` (`stereo`: from each eye, the same way); the track and the sky, not the cars.
    // - `perspective`: each mirror (of a moving item, with its plane) its own picture, drawn from the eyes' (`stereo`:
    //   each eye's; else their middle) reflection through its plane and fitted to it, which the mirror shows where its
    //   points fall in it: the track, the sky and the moving items, but their meshes MeshSurface::in_mirrors leaves
    //   out (the cabin as seen from inside), and the items Item::mirrors_only marks (its plainer stand-in).
    void draw_mirror(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Mirror* mirror, const Views& views,
                     const Lighting& light, Stats* stats = nullptr);
    // Into an open pass on a target like the constructor's (`views.count` its view count): opaque and alpha-tested
    // meshes, then the sky where none was drawn, then blended meshes.
    void draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const std::vector<Item>& items, const Views& views,
              const Lighting& light, Stats* stats = nullptr);
    // For temporal antialiasing (render/temporal.h): draw()'s views are the jittered ones, the moving items drawn with
    // `still` in their place. It leaves in the target's alpha which pixels the moving items' meshes cover (0; the world 1:
    // clear it to 1; blended ones as far as they hide it), and the motion's depth (motion_texture()'s w) is negative where
    // the moving items are. `texture_bias`: added to the mip levels of the world's pictures (below 0: sharper).
    // `jitter_moving`: the moving items jittered too, all but the glass of mirrors showing a picture (alpha 7/16, and the
    // motion's depth times 1024: a mirror seen through a tinted window loses its alpha to the window).
    void mark_moving(const Views& still, float texture_bias, bool jitter_moving) {
        mark_moving_ = true, still_ = still, texture_bias_ = texture_bias, jitter_moving_ = jitter_moving;
    }
    void mark_moving_off() { mark_moving_ = false; }
    // A headset's space warp: each pixel's motion since the last call (normalized device coordinates, where it is in
    // `views` minus where it was in `last_views`, the last frame's; y times `y_sign`) and its depth, into an open
    // pass on a `color` target and a `depth` one (cleared to 0: reversed depth): multiview, of two views, when
    // `views.count` is 2 (a headset's eyes), else of the first view alone. Opaque and
    // alpha-tested meshes, and blended ones where they show something of their own: past their own alpha threshold (0.5 at least)
    // (a windshield's dark band), else where their picture hides more than it shows (0.6) or has detail within the texel (a head-up
    // display's figures); where they are even (glass) they leave what is behind them. `carry` takes the last call's
    // world into the one `last_views` see (identity when they are the last frame's own). A mesh not drawn the last call has
    // only the views' motion. `eyes_per_texel`: the eyes' pixels a side for each of the target's; alpha is tested at the eyes'
    // detail (a fence's wires, which the target's own would blur into its holes, drawn where the eyes see them).
    void draw_motion(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const std::vector<Item>& items, const Views& views,
                     const Views& last_views, const gr::Mat4& carry, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth,
                     float y_sign, float eyes_per_texel = 1.0f);
    // A cut (the eyes put somewhere else at once: a car put back on its place): what the next draw_motion takes as the
    // last call's is where `items` are now, so the motion it gives is that since the cut, not across it.
    void restart_motion(const std::vector<Item>& items);
    // Space warp's motion with steady edges: across an edge in depth, one side's motion reaches past it over the other
    // (MotionEdges::slower: the side moving slower), `reach` texels for each texel a frame the two move apart, at most
    // `margin` (1..16).
    // A pass, of `views` views (1 or 2), on a w x h target of the renderer's own, for draw_motion (its `color`
    // R16G16B16A16_FLOAT, `depth` this one; each texel's depth kept with its motion); end_motion_edges ends it and
    // draws into `motion` and `depth` (w x h, `views` layers; as draw_motion's). `near_plane`: the views'.
    SDL_GPURenderPass* begin_motion_edges(SDL_GPUCommandBuffer* cmd, int w, int h, int views, SDL_GPUTextureFormat depth);
    struct MotionEdges {
        int margin = 1;
        float reach = 0.4f, near_plane = 0.05f;
        // Above 0: no motion farther than so many texels a frame from the one of a point carried with the car, whose
        // place this frame `carried` takes to its last one (where `last_views` see it, as draw_motion's `carry` leaves
        // it); `views`, `last_views` and `y_sign` draw_motion's. (motion_texture() keeps the whole motion.)
        float limit = 0;
        Views views, last_views;
        gr::Mat4 carried;
        float y_sign = 1;
        bool depth_in_w = false; // `motion`'s w the depth (for checks; else 0)
        // Across an edge in depth, the side moving slower against what the car carries reaches over the other, nearer
        // or farther (a barrier beside the car passing under the scenery beyond it: the scenery keeps its place); false:
        // only a thing within 3 m of the eyes, over what is behind it.
        bool slower = true;
        // The runtime's targets' size when smaller than the motion drawn (begin_motion_edges' w x h: the lights at low
        // resolution at a greater detail, docs/LIGHTING.md): each of their texels takes the motion's under its middle,
        // `margin` and `limit` still counted in theirs. 0: the motion's.
        int out_w = 0, out_h = 0;
    };
    bool end_motion_edges(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, SDL_GPUTexture* motion, SDL_GPUTexture* depth,
                          const MotionEdges& edges);
    // Or ended here, drawn for motion_texture() alone.
    void end_motion(SDL_GPURenderPass* pass) { SDL_EndGPURenderPass(pass), motion_depth_in_w_ = false; }
    // What begin_motion_edges' last pass drew: a layer a view, R16G16B16A16_FLOAT, the motion and in w its depth.
    SDL_GPUTexture* motion_texture() const { return edge_motion_; }
    // The motion drawn once for both eyes (a multiview pass bins every triangle once for each view; binning is most of
    // the motion's time): what is not carried with the eyes drawn (as draw_motion draws) in one view between them,
    // `centre` (and `last_centre`, its last frame's, as draw_motion's `last_views`), wide enough for both eyes' sight of
    // what is farther than the nearest it is looked for (reproject_motion), into a w x h target of its own; then in
    // begin_motion_edges' pass of both eyes, draw_motion with MotionItems::Carried draws what is carried with the eyes (the
    // car the eyes sit in) in both views, and reproject_motion makes each eye's from it wherever nothing of that is.
    // `eyes_per_texel` as draw_motion's. Returns false when it was not drawn.
    // The world's cut-out meshes (alpha-tested: foliage's cards; not the cars') left out of the motion pass past `m`
    // metres from the eyes (to their sphere): their pixels take the motion and depth of what is behind them, the ground
    // they stand on. 0: all drawn. (An experiment: foliage is half a busy track's triangles, binned again there.)
    void set_motion_cutout_reach(float m) { motion_cutout_reach_ = m; }
    // The world's thin parts (MeshSurface::thin_tail) drawn after the rest, their motion over what is behind them and
    // its depth kept, for the lights at low resolution added up at that depth (docs/LIGHTING.md "Thin parts"); off
    // (the default), drawn with their meshes as anything else.
    void set_motion_thin_apart(bool on) { motion_thin_apart_ = on; }
    // The eyes' opaque and cut-out meshes of a model laid out joined (GpuModel::Layout::Joined), side by side and drawn
    // alike (a track pack's pieces of one material in a cell), drawn in one call; each still culled on its own first
    // (`--join-draws on|off`, on by default).
    void set_join_draws(bool on) { join_draws_ = on; }
    bool draw_motion_centre(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, const Views& centre, const Views& last_centre,
                            const gr::Mat4& carry, int w, int h, SDL_GPUTextureFormat depth, float y_sign, float eyes_per_texel);
    // Each eye's motion and depth from draw_motion_centre's (its last call), in begin_motion_edges' pass of both eyes:
    // along each texel's sight from `start` (the eyes' reversed depth of the nearest point looked for) out, the first
    // thing the centre's picture shows there (shaders/motion_from_centre.frag), seen from the eye now (`eyes`) and the
    // last frame (`last_eyes`, as draw_motion's `last_views`). `y_sign` as draw_motion's.
    // Drawn after what is carried with the eyes: only where the pass has nothing yet (what is carried hides the world,
    // whatever their depths: nothing of the world is between the eyes and the car they sit in). Its depth only in w.
    // can_reproject_motion: whether it will, asked in that pass before anything is drawn (else all is drawn in both views).
    bool can_reproject_motion();
    bool reproject_motion(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& eyes, const Views& last_eyes, float start,
                          float y_sign);
    // Which items draw_motion draws: all; the world's (still or going their own way); those carried with the eyes
    // (Item::moves and not Item::travels).
    enum class MotionItems { All, World, Carried };
    void set_motion_items(MotionItems m) { motion_items_ = m; }
    // The lights at low resolution (docs/LIGHTING.md "Lights at low resolution"): this frame's lights (upload_lights)
    // added up at each texel of the motion begin_motion_edges' last pass drew (its depth in motion_texture()'s w, seen
    // from `views`, the views it was drawn from), outside any pass; the next draw() of the eyes, drawn over the same
    // views into drawn_w x drawn_h pixels from the target's top left, lights each pixel's own normal by those about it,
    // until lights_low_off(). False (and off): not drawn.
    // Each frame's added up at a new point within each texel and blended into the last frames' (light_low_steady.frag),
    // this frame's share of it set_lights_low_share's (1: this frame's alone, at the texels' middles).
    bool draw_lights_low(SDL_GPUCommandBuffer* cmd, const Views& views, int drawn_w, int drawn_h);
    // The lights at low resolution at a size of their own rather than the motion's (a headset's "Lights' detail"): a
    // pass, of `views` views (1 or 2), on a w x h target of the renderer's own (as begin_motion_edges'), for a
    // draw_motion after the frame's own (its depth alone is used); end_lights_depth ends it, and the next
    // draw_lights_low adds the lights up at its texels instead of the motion's.
    SDL_GPURenderPass* begin_lights_depth(SDL_GPUCommandBuffer* cmd, int w, int h, int views, SDL_GPUTextureFormat depth);
    void end_lights_depth(SDL_GPURenderPass* pass) { SDL_EndGPURenderPass(pass), motion_depth_in_w_ = false, low_source_drawn_ = true; }
    void lights_low_off() { lights_low_on_ = false, low_history_ = false, low_keys_ = false; }
    void set_lights_low_share(float share) { low_share_ = std::clamp(share, 0.01f, 1.0f); }
    // Held steady at a grid x by y times as fine as the one they are added up at (light_low_fine.frag): each frame's
    // points blended into the fine texels near them, so that far down the road, where a texel spans metres, the
    // light takes finer steps than the texels it is added up at. 1 x 1: off. Not with a light left out
    // (set_lights_low_top), which then holds them at their own grid.
    void set_lights_low_fine(int x, int y) { low_fine_[0] = std::clamp(x, 1, 4), low_fine_[1] = std::clamp(y, 1, 4); }
    // The player's car's placement this frame, before draw_lights_low: its own lights (render::Light::kept) move with
    // it, and their share of each texel's light is held where the same point was about the car the last frame. Not
    // given a frame: held in the world as the rest.
    void set_lights_low_car(const gr::Mat4& at) { low_car_ = at, low_car_given_ = true; }
    // The lights on the ground (an experiment): maps of `levels` levels over the world's x and z about the eyes, each
    // size x size texels, level 0 half_side x 2 metres across, each next twice the last; a pixel of the eyes within a
    // slack of their ground's height takes its lights there, fixed in the world, rather than the lights at low
    // resolution. 0 levels: none. `test`: metres more a pixel may be off that height (1e6: every pixel within them).
    void set_ground_lights(int levels, int size, float half_side, float test) {
        ground_levels_ = ground_failed_ ? 0 : std::clamp(levels, 0, 6), ground_size_ = std::clamp(size, 64, 2048), ground_half_ = half_side, ground_test_ = test;
    }
    // Before the eyes' draw (after draw_lights_low): the maps placed about `views`' eyes, each level's height drawn
    // straight down from `items` when its middle moves (their still meshes; depth in `depth_format`), its lights
    // added up there each frame.
    bool prepare_ground(SDL_GPUCommandBuffer* cmd, const Views& views, const std::vector<Item>& items, SDL_GPUTextureFormat depth_format);
    // The drawn world's cover (the rain's shelter, docs/RAIN.md "Shelter"): its topmost surface straight down over
    // side x side cells `cell` metres wide from (x0, z0) (each cell's middle, as a ray down there), between the heights
    // `low` and `high`, from `items`' still, opaque meshes (not cut out: a tree's leaves), in a command buffer
    // of its own. False while one is still being drawn (or it fails). take_cover gives the heights (-1e30: none) once
    // the GPU has drawn them, and where they lie; else false.
    bool request_cover(const std::vector<Item>& items, float x0, float z0, float cell, int side, float low, float high);
    bool take_cover(std::vector<float>& heights, float& x0, float& z0, float& cell, int& side);
    // The world's light about the car, for the exposure's meter (light::metered): the reflection map at kMeterSide texels a
    // side, its six faces one after another, read back by a copy of its own. request_meter asks (false while one is on its
    // way, or there is no map); take_meter gives it once the GPU has it, a frame or two later, else false.
    static constexpr int kMeterSide = 16;
    bool request_meter();
    bool take_meter(std::vector<gr::Vec3>& texels, int& side);
    // The same met in what an eye sees, the car it sits in and all. request_eye_meter asks for the next frame's picture, then
    // (called again) for its reading back: true once that is on its way. meter_eye, between the eyes' pass and anything
    // after it, takes the picture down where it was asked for: `picture`'s layer 0, its part w x h, readable by a shader.
    // take_eye_meter gives it, kEyeMeterSide texels a side, rows from the top, as linear light as it was shown.
    static constexpr int kEyeMeterSide = 32;
    struct EyeMeter {
        gr::Mat4 world_from_clip;
        gr::Vec3 eye;
        float gain = 0, curve = 0; // the exposure it was drawn with
        float power = 1;           // (what its light was raised to as it was written)
        float toe = 0;             // Lighting::exposure_toe
    };
    bool request_eye_meter();
    void meter_eye(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* picture, int w, int h, const Views& views, const Lighting& light);
    bool take_eye_meter(std::vector<gr::Vec3>& texels, EyeMeter& from);
    // Whether the ground maps' rows run against the world's z (the eyes read them flipped): -1 so, 1 not.
    void set_ground_rows(float sign) { ground_rows_ = sign; }
    void set_ground_show(bool on) { ground_show_ = on; } // the pixels that take them tinted green (a check)
    // An experiment (docs/LIGHTING_COST.md): the lights on the ground added up only at the texels within the eyes'
    // views this frame (their four sides, two texels' margin); the rest left dark, which no pixel of the eyes reads.
    void set_ground_cull(bool on) { ground_cull_ = on; }
    // A texel's brightest light, where it gives at least this share of the texel's light, is left out of it and each
    // of the eyes' pixels adds it up itself (light_low.frag, forward.frag add_lights): its pool's and cone's edges and
    // glints sharp. 0: none, the eyes drawn by a shader without that light's code.
    void set_lights_low_top(float share) { low_top_ = std::clamp(share, 0.0f, 1.0f); }
    // The track's cascades drawn again at the next draw_shadows (its items changed).
    void invalidate_shadows() { shadow_frame_.turns.forget(); }
    // Meshes of grass and bushes (MeshSurface::grass) drawn, or left out of every pass (the track's cascades drawn
    // again as it changes).
    void set_grass(bool on) {
        if (on != grass_) {
            grass_ = on, invalidate_shadows();
            for (bool& d : ground_drawn_) d = false; // (the lights on the ground's heights)
        }
    }
    bool grass() const { return grass_; }
    // The track's items changed within this box (a streamed track's cells came or went): the cascades that may reach it
    // are drawn again.
    void world_changed(const gr::Vec3& lo, const gr::Vec3& hi);
    // The sky's clouds from now on (none: a clear sky), drawn once into the cloud map (a cube around the eyes: the
    // pictures' shade over each other, each times its alpha, and how much of the sky they hide) and lit as the sky is
    // drawn (Lighting::Sky). Outside any pass; it submits its own work.
    void set_clouds(const Clouds& clouds);
    // The procedural clouds' cache drawn a slice further (all of it at first) for `light.sky.procedural`, seen from the
    // views' eyes: once a frame, outside any pass, before the passes that draw the sky. Nothing without them.
    void update_clouds(SDL_GPUCommandBuffer* cmd, const Lighting& light, const Views& views);
    // Texels of it marched in the last update_clouds (0: none).
    int cloud_texels() const;

private:
    enum Kind { Opaque, Cutout, Blended };
    // What a pass draws into: the eyes' target, a face of the reflection map, the mirrors' picture.
    enum Into { Eyes, Cube, MirrorPicture };
    struct Queued {
        const Item* item;
        const gr::GpuModel::MeshInfo* mesh;
        gr::Mat4 world;
        float distance;
        int index; // the mesh's in its model (Item::surfaces)
        unsigned long long order = 0; // where distances tie: MeshSurface::order, else the item's place and then the mesh's
        bool lit = true; // some light of the grid reaches its sphere (set_lights_cull_draws; else not asked)
        // Joined (draw's queue): the meshes after it up to run_last, side by side and drawn alike (GpuModel::Layout::
        // Joined, same_look), drawn with it in one call of run_count indices; their sphere about all of them, in the world.
        int run_last = -1;
        unsigned run_count = 0;
        gr::Vec3 run_centre{};
        float run_radius = 0;
        gr::Vec3 centre() const { return run_count ? run_centre : world.transform_point(mesh->center); }
        float radius() const { return run_count ? run_radius : mesh->radius; }
        bool operator<(const Queued& o) const { return distance != o.distance ? distance < o.distance : order < o.order; }
    };
    // `q` drawn with `last` (the last queued of its kind) in one call: the next mesh of the same item, its indices
    // following on, drawn alike (draw's queue).
    bool joins(const Queued& last, const Queued& q) const;
    bool join_draws_ = true; // set_join_draws
    // Queued::order for a mesh of the item at `place` in the items.
    static unsigned long long order_of(const MeshSurface* s, size_t place, int index) {
        return s && s->order ? s->order : ((unsigned long long)(place + 1) << 32) | unsigned(index);
    }
    // Into the reflection map or the mirrors' picture: no reflections (nor mirrors) of its own.
    void draw_mesh(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Queued& q, Kind kind, const Views& views,
                   const Lighting& light, Stats* stats, Into into = Eyes);
    // A pipeline for meshes of a kind (`mirrored`: the views turn the triangles' winding) or the sky (null shaders'
    // kind ignored) for a target.
    struct PipelineTarget {
        SDL_GPUTextureFormat color, depth;
        SDL_GPUSampleCount samples;
        Uint32 views;
        bool density_map, mirrored;
        bool depth_clip = false; // what is nearer than the near plane cut away (else pressed onto it, as SDL does)
        bool coverage = true;    // alpha-tested meshes: their alpha the share of the samples they cover (several samples)
        bool keep_alpha = false; // the target's alpha left as it was (blended: taken towards 0 as far as it hides)
    };
    SDL_GPUGraphicsPipeline* mesh_pipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, Kind kind, const PipelineTarget& t);
    SDL_GPUGraphicsPipeline* sky_pipeline(const PipelineTarget& t);
    SDL_GPUGraphicsPipeline* bolt_pipeline(const PipelineTarget& t);
    SDL_GPUGraphicsPipeline* rain_pipeline(const PipelineTarget& t, bool splashes); // the falling drops', or the splashes' 
    // Fragment slot 1's (none: drawn without shadows), and slot 2's mirror matrices zeroed (pushed before a mirror).
    // `views`: the pass's, whose eyes the pixels look to.
    // `eyes`: the eyes' pass (the lights at low resolution taken where drawn). `most_lights`: the most of a tile's
    // lights a pixel takes (0: all).
    void push_shadow_uniforms(SDL_GPUCommandBuffer* cmd, const Views& views, bool none = false, bool eyes = false, int most_lights = 0);
    // The lights at low resolution's textures for the forward shader's samplers 9 to 11 (blanks where not taken).
    void bind_lights_low(SDL_GPURenderPass* pass, bool eyes);
    // Each pass's queue: opaque and alpha-tested meshes drawn with these pipelines, nearest first.
    void draw_queued(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, SDL_GPUGraphicsPipeline* const pipelines[2],
                     const Views& views, const Lighting& light, Into into, int* draws, long long* triangles);
    void create_reflection_resources(SDL_GPUShader* vs, SDL_GPUShader* fs, SDL_GPUShader* fs_cut);
    void create_reflection_map(); // its cube (with its levels) and depth, at reflection_options_.size
    void create_shadow_resources();
    // One layer's map: the items that move (or those that do not), in a square of half-size `half` across the sun at
    // (cx, cy) in its frame (right, up), from depth `top` along the sun's direction l down `range` metres.
    struct ShadowBox {
        gr::Vec3 right, up, l;
        float cx, cy, half, top, range;
    };
    Tally tally_;
    enum class Of { Track, Moving, Travelling };
    static Of kind_of(const Item& item) { return item.moves ? Of::Moving : item.travels ? Of::Travelling : Of::Track; }
    ReachRule shadow_reach_; // the views' (Views::reach) the shadows are cast for
    void draw_shadow_layer(SDL_GPUCommandBuffer* cmd, const std::vector<Item>& items, int layer, const ShadowBox& box,
                           const gr::Vec3& eye, Of of, Stats* stats);
    // A mesh left out of every pass whatever its distance (grass while set_grass is off).
    bool left_out(const MeshSurface* s) const { return s && s->grass && !grass_; }
    static const MeshSurface* surface_of(const Item& item, const gr::GpuModel::MeshInfo* mesh) {
        const size_t i = size_t(mesh - item.model->meshes().data());
        return item.surfaces && i < item.surfaces->size() ? &(*item.surfaces)[i] : nullptr;
    }

    gr::GpuContext& ctx_;
    Target target_;
    ShadowOptions shadow_options_;
    SDL_GPUTextureFormat shadow_format_ = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    SDL_GPUTexture* shadow_texture_ = nullptr; // a layer per cascade (1 x 1 when there are no shadows: bound, not read)
    SDL_GPUSampler* shadow_sampler_ = nullptr; // filtered comparison
    SDL_GPUGraphicsPipeline* shadow_opaque_ = nullptr;
    SDL_GPUGraphicsPipeline* shadow_cutout_ = nullptr;
    struct ShadowFrame {
        int cascades = 0;     // the track's cascades drawn (0: none yet)
        int moving = -1;      // the moving items' layer this frame (-1: none)
        int travelling = -1;  // the travelling items'
        gr::Mat4 view_proj[5];
        float texel[5] = {};
        ShadowTurns turns;    // what the track's cascades were drawn for, and which are due
        gr::Vec3 eye;         // where the eyes were at the last draw
    } shadow_frame_;
    // The eyes' pipelines, by how a pass's pixels take the lights (forward.frag): each adding up its tile's; from the
    // lights at low resolution alone (when the pass has them); none (a frame without lights); each draw's list; the
    // lights at low resolution with a light left out for each pixel to add up itself (set_lights_low_top).
    enum EyeLights { TileLights, LowLights, NoLights, DrawLights, LowTopLights, kEyeLights };
    struct EyePipelines {
        SDL_GPUGraphicsPipeline* opaque = nullptr;  // depth written, nothing discarded
        SDL_GPUGraphicsPipeline* cutout = nullptr;  // depth written; alpha test by the uniforms
        SDL_GPUGraphicsPipeline* blended = nullptr; // alpha blended, depth tested, not written
        // With mark_moving: the same cutout and blended (PipelineTarget::keep_alpha).
        SDL_GPUGraphicsPipeline* cutout_marked = nullptr;
        SDL_GPUGraphicsPipeline* blended_marked = nullptr;
        // A wet road's opaque meshes while rain lands on them (forward.frag RIPPLES; rippling()): a shader of their own,
        // so no other mesh pays for its code. None for DrawLights (they draw without it).
        SDL_GPUGraphicsPipeline* rippling = nullptr;
        // The cars' meshes (forward.frag CARS; car_form()): the same five in a shader of their own, the lamps' glints
        // and a wet car's colour, so the track's pixels pay nothing for that code.
        struct Five {
            SDL_GPUGraphicsPipeline *opaque = nullptr, *cutout = nullptr, *blended = nullptr, *cutout_marked = nullptr,
                                    *blended_marked = nullptr;
            bool made(bool marked) const { return opaque && cutout && blended && (!marked || (cutout_marked && blended_marked)); }
        } car;
        // LowLights' alone (set_low_forms): the meshes on the ground's (MeshSurface::ground_lit), with the lights on the
        // ground's look-up (forward.frag LOW_GROUND; the rest's without it); and the whole form, both that and the
        // sixteen texels' search, for every mesh (LOW_GROUND, LOW_SEARCH), for comparisons.
        Five ground, whole;
    } eye_pipelines_[kEyeLights];
    // Whether a mesh in the eyes is drawn in the cars' form: a car's (moving or travelling) while their lamps glint or
    // they are wet.
    static bool car_form(const Queued& q, const Lighting& light) {
        return (q.item->moves || q.item->travels) && (light.car_glints || light.car_wetness > 0);
    }
    bool car_form_bound_ = false; // the eyes' pass has its cars' pipelines bound
    // Whether an opaque mesh in the eyes is drawn with the rain landing on it (Lighting::Landing): a still item's road
    // (MeshSurface::Wet::Road) with the puddles' map ready.
    bool rippling(const Queued& q, const Lighting& light) const;
    bool rippling_bound_ = false; // the eyes' pass has its rippling pipeline bound (draw_mesh gives its uniforms)
    // Whether the eyes' pass for these views takes the lights at low resolution (push_shadow_uniforms's low_take.x).
    bool low_lights_for(const Views& views) const;
    bool mark_moving_ = false, jitter_moving_ = false;
    float texture_bias_ = 0;
    Views still_; // the moving items' views, with mark_moving_
    SDL_GPUGraphicsPipeline* sky_ = nullptr;     // at the far depth, depth tested, not written
    SDL_GPUGraphicsPipeline* rain_ = nullptr;    // falling rain: added, depth tested, not written
    SDL_GPUGraphicsPipeline* bolt_ = nullptr;    // a lightning bolt: the brighter kept, at the far depth, not written
    SDL_GPUGraphicsPipeline* splash_ = nullptr;  // and where it lands, alike
    // The splashes' ground grids (RainDrops::ground), uploaded by upload_lights as their version changes, and that version.
    SDL_GPUBuffer* splash_ground_ = nullptr;
    SDL_GPUTransferBuffer* splash_ground_upload_ = nullptr;
    unsigned splash_ground_version_ = 0;
    bool splash_ground_ready_ = false;
    void upload_splash_ground(SDL_GPUCommandBuffer* cmd, const Lighting& light);
    SDL_GPUGraphicsPipeline* windscreen_ = nullptr; // the drops on a windscreen: blended over its glass, not written
    SDL_GPUGraphicsPipeline* windscreen_pipeline(const PipelineTarget& t);
    // The eyes' pipelines for a number of samples: those in use are the members above; another count's are kept
    // (prepare_samples), and the shaders they are made from.
    struct EyeSet {
        SDL_GPUSampleCount samples = SDL_GPU_SAMPLECOUNT_1;
        EyePipelines eyes[kEyeLights];
        SDL_GPUGraphicsPipeline *sky = nullptr, *rain = nullptr, *splash = nullptr, *windscreen = nullptr, *bolt = nullptr;
        bool made = false;
    };
    EyeSet spare_;
    SDL_GPUShader* eye_vs_ = nullptr;
    // The eyes' fragment shaders, each form (forward.frag), made for a set of switches.
    struct EyeShaders {
        SDL_GPUShader* fs[kEyeLights][2] = {}; // opaque, cut-out
        SDL_GPUShader* ripples[kEyeLights] = {};
        SDL_GPUShader* car[kEyeLights][2] = {}; // opaque, cut-out
        SDL_GPUShader* ground[2] = {}, *whole[2] = {}; // LowLights' (EyePipelines::ground, whole)
    } eye_shaders_;
    bool make_eye_shaders(const ShaderSwitches& s, EyeShaders& out); // false: a form every pass needs not made
    void release_eye_shaders(EyeShaders& shaders);
    ShaderSwitches switches_;   // those of eye_shaders_
    bool specialized_ = true;   // set_specialized's
    bool specialize(const ShaderSwitches& s); // the eyes' shaders and pipelines made for these (false: kept as they were)
    // Those the drive comes to next (Lighting::next_curves), made beside the ones in use: specialize takes them at once.
    struct {
        EyeShaders shaders;
        EyeSet set;
        ShaderSwitches switches;
        bool tried = false; // (for these switches: not again each frame where they cannot be made)
    } ready_;
    void keep_ready(const Lighting& light);
    bool low_forms_ = true;    // set_low_forms's
    bool ground_bound_ = false; // the eyes' pass has its ground pipelines bound
    bool make_eye_set(EyeSet& set, SDL_GPUSampleCount samples);
    void release_eye_set(EyeSet& set);
    void swap_eye_set(EyeSet& set); // with the members in use
    // A windscreen mesh's drops (light.windscreen) over it, just drawn in the eyes' pass by `q` (its buffers bound).
    void draw_windscreen(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Queued& q, const Views& views, const Lighting& light);
    SDL_GPUTexture* sky_blank_ = nullptr;        // (bound in its place without one)
    SDL_GPUTexture* simulated_sky_ = nullptr;    // Lighting::Sky::simulated, as uploaded
    const std::vector<float>* simulated_from_ = nullptr;
    void upload_simulated_sky(SDL_GPUCommandBuffer* cmd, const Lighting& light);
    SDL_GPUTexture* cloud_light_ = nullptr;      // Lighting::cloud_shadows, as uploaded
    SDL_GPUTransferBuffer* cloud_light_upload_ = nullptr;
    SDL_GPUSampler* cloud_light_sampler_ = nullptr;
    unsigned cloud_light_version_ = 0;
    void upload_cloud_shadows(SDL_GPUCommandBuffer* cmd, const Lighting& light);
    SDL_GPUTexture* moon_texture_ = nullptr;     // the moon's near side (moon_picture.h)
    SDL_GPUTexture* cloud_map_ = nullptr;        // set_clouds's cube
    SDL_GPUGraphicsPipeline* cloud_pipeline_ = nullptr; // its pictures into it
    int cloud_size_ = 0;
    bool clouds_ = false; // the cloud map holds clouds
    std::unique_ptr<CloudCache> cloud_cache_; // the procedural clouds' (made at their first update_clouds)
    // The lights (upload_lights): their data and their grid's tiles, the upload, and the grid's uniform.
    SDL_GPUBuffer* light_buffers_[2] = {};
    Uint32 light_sizes_[2] = {};
    SDL_GPUTransferBuffer* light_upload_ = nullptr;
    Uint32 light_upload_size_ = 0;
    float lights_grid_[4] = {};
    LightStats light_stats_;
    LightTiles light_tiles_;
    int lights_per_tile_ = LightGrid::kPerTile;
    int lights_draw_ = 0;          // set_lights_draw's
    int lights_car_ = 0;           // set_lights_car's
    bool lights_cull_draws_ = false; // set_lights_cull_draws's
    bool cars_first_ = true;         // set_cars_first's
    int unlit_draws_ = 0, lit_draws_ = 0;
    // Whether a light of grid_ reaches the sphere at `center` of `radius` (set_lights_cull_draws).
    bool lit_by_grid(const gr::Vec3& center, float radius) const;
    bool form_by_draw_car_ = false; // drawing a moving item by its draw's list, up to lights_car_
    bool drawing_by_draw_ = false; // this eyes' pass's pipelines are DrawLights': each mesh pushes its list
    LightGrid grid_;               // the last upload_lights's, for the draws' lists
    gr::Vec3 grid_eyes_;           // and where the eyes were
    void push_draw_lights(SDL_GPUCommandBuffer* cmd, const gr::Vec3& centre, float radius, int most);
    int mirror_lights_ = 0;
    // The lamps a wet road mirrors (set_wet_lamps): their map (a layer), its pipeline, whether this frame's is made.
    int wet_lamps_side_ = 128;
    int wet_lamps_made_ = 0; // the map's side as made
    SDL_GPUTexture* wet_lamps_ = nullptr;
    SDL_GPUGraphicsPipeline* wet_lamps_pipeline_ = nullptr;
    SDL_GPUTextureFormat wet_lamps_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    bool wet_lamps_ready_ = false;
    void draw_wet_lamps(SDL_GPUCommandBuffer* cmd, const Lighting& light, const Views& views);
    // The puddles' map (draw_puddles): the roads' heights drawn straight down (a depth target), the map made from them
    // (a layer of half floats, bound in u_mirror's place for a wet road), their pipelines; where it is and whether it
    // is drawn, made for this frame, or refused (not tried again).
    SDL_GPUTexture* puddle_height_ = nullptr;
    SDL_GPUTexture* puddle_map_ = nullptr;
    SDL_GPUTextureFormat puddle_depth_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUGraphicsPipeline* puddle_height_pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline* puddle_map_pipeline_ = nullptr;
    SDL_GPUSampler* puddle_point_ = nullptr;
    SDL_GPUSampler* puddle_sampler_ = nullptr; // the eyes': filtered, mipmapped, repeated (the hollows' tile)
    float puddle_at_[2] = {}, puddle_ref_ = 0; // its middle (world x and z); the height its heights are from
    bool puddle_drawn_ = false, puddle_hollows_ = false, puddles_ready_ = false, puddles_failed_ = false;
    bool slot8_mirror_ = false; // a mirror's picture bound in u_mirror's place this pass (not the puddles' map)
    bool create_puddles();
    SDL_GPUBuffer* light_buffer(Uint32 bytes);
    static bool exposed(const Lighting& light, Into into) { return into == Eyes && light.linear && light.exposure > 0; }
    float output_power(const Lighting& light, Into into) const; // what the lit colour is raised to as it is written
    void draw_sky(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light,
                  SDL_GPUGraphicsPipeline* pipeline, Into into);
    // Falling rain over the eyes' pass (light.rain), with `views` (the moving items' where they are drawn still).
    void draw_rain(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light);
    void draw_bolt(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light);
    void draw_splashes(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Lighting& light);
    // The lights on the ground for the falling drops' and the splashes' vertices (taking `share` of their light), and
    // the map to bind: none (and a blank map) where they are not drawn for `views`.
    SDL_GPUTextureSamplerBinding ground_light_uniforms(const Views& views, float share, GroundLightUniforms& u) const;
    // The reflection map: a cube (and a 1 x 1 one bound while drawing it), its depth, its pipelines (opaque, cutout,
    // sky); the face drawn next, how many have been drawn, from where.
    ReflectionOptions reflection_options_;
    SDL_GPUTexture* reflection_texture_ = nullptr;
    SDL_GPUTexture* reflection_blank_ = nullptr;
    SDL_GPUTexture* reflection_depth_ = nullptr;
    SDL_GPUSampler* reflection_sampler_ = nullptr;
    SDL_GPUSampler* reflection_levels_ = nullptr; // the map's, between its levels
    SDL_GPUGraphicsPipeline* reflection_pipeline_[3] = {};
    SDL_GPUTextureFormat reflection_format_ = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    int reflection_next_ = 0, reflection_faces_ = 0;
    gr::Vec3 reflection_centre_;     // where the faces are drawn from now
    gr::Vec3 reflection_face_at_[6]; // where each face was drawn from
    int reflection_said_ = -1;      // the last state draw_reflection logged
    bool reflection_steady_ = false; // looked up as from where the car is now (Lighting::steady_reflections)
    bool reflection_ready() const { return reflection_faces_ >= 6; }
    // The mirrors' pictures: each a texture of one layer or two (an eye each) and its depth, the views it was drawn
    // with this frame and the eyes each layer is for, and the mirror it is (perspective; model null: the shared one).
    struct MirrorTarget {
        const gr::GpuModel* model = nullptr;
        int mesh = -1;
        SDL_GPUTexture* pictures[2] = {}; // the second with temporal antialiasing: the last frame's and this one's, in turn
        int shown = 0;                    // which of them the glass shows
        SDL_GPUTexture* raw = nullptr;    // with it: the frame as drawn, in its alpha the depth (a moving item's: -1)
        SDL_GPUTexture* color_ms = nullptr; // with several samples: drawn into, and resolved
        SDL_GPUTexture* depth = nullptr;
        int width = 0, height = 0, layers = 0, samples = 0;
        bool temporal = false;
        unsigned last_frame = 0; // mirror_frame_ when it was last drawn (0: no history)
        gr::Mat4 view_proj[2];
        gr::Vec3 eye[2];
        bool drawn = false; // this frame
    };
    MirrorOptions mirror_options_;
    std::vector<MirrorTarget> mirrors_;
    SDL_GPUTexture* wet_blank_ = nullptr;    // 1 x 1, one layer: the wet lamps' storage image where there are none
    SDL_GPUTexture* black_ = nullptr;        // 1 x 1, (0, 0, 0, 0): a material's empty slot (MeshSurface::kBlack)
    SDL_GPUTexture* mirror_blank_ = nullptr; // 1 x 1, one layer: bound where no picture is read
    SDL_GPUSampler* mirror_repeat_ = nullptr; // the shared picture's (the stock mirrors' v runs from -1 to 0)
    // Opaque, cutout, sky; by kMirrorSamples and kMirrorTemporal.
    static constexpr int kMirrorSamples = 1, kMirrorTemporal = 2;
    static constexpr SDL_GPUSampleCount kMirrorSampleCount = SDL_GPU_SAMPLECOUNT_2; // kMirrorSamples' count
    SDL_GPUGraphicsPipeline* mirror_pipeline_[4][3] = {};  // a layer a pass
    SDL_GPUGraphicsPipeline* mirror_multiview_[4][3] = {}; // both layers in one pass (a multiview target's device)
    // Temporal antialiasing of a picture: a layer a pass, both in one.
    SDL_GPUGraphicsPipeline* mirror_temporal_[2] = {};
    SDL_GPUTextureFormat mirror_history_format_ = SDL_GPU_TEXTUREFORMAT_R10G10B10A2_UNORM;
    SDL_GPUSampler* mirror_point_ = nullptr;
    unsigned mirror_frame_ = 0;            // draw_mirror's calls
    const Views* mirror_still_ = nullptr;  // while a picture is drawn jittered: its moving items' views
    float mirror_bias_ = 0;                // and its world's pictures' mip bias
    bool mirror_coverage_ = false;         // while one is drawn with several samples and PipelineTarget::coverage
    bool create_mirror_temporal();
    bool mirror_drawn_with(int variant, int layers) const; // the pipelines are there
    void resolve_mirror(SDL_GPUCommandBuffer* cmd, MirrorTarget& t, const Views& view, const TemporalOptions& options, float share);
    void create_mirror_resources(SDL_GPUShader* vs, SDL_GPUShader* vs_mv, SDL_GPUShader* fs, SDL_GPUShader* fs_cut);
    // The picture for a mirror (null model: the shared one), its texture of this size and layers; null when it cannot be.
    // Near enough the size it has, it keeps that (the fit changes by a texel as the head moves).
    MirrorTarget* mirror_picture(const gr::GpuModel* model, int mesh, int width, int height, int layers, const Mirror& mirror);
    static void release_mirror(SDL_GPUDevice* device, MirrorTarget& t);
    // Into it: the views (`count` layers), `with_moving`: the moving items too (perspective), `least` a texel's
    // angle (radians).
    void draw_mirror_picture(SDL_GPUCommandBuffer* cmd, MirrorTarget& picture, const std::vector<Item>& items, const Views& views,
                             const Mirror& mirror, bool with_moving, float far, float least, const Lighting& light, Stats* stats);
    const MirrorTarget* shown_mirror(const Queued& q) const; // what a mirror mesh shows this frame (null: none)
    std::vector<Queued> queue_[3]; // by Kind
    // draw_motion's: its pipelines (opaque, cutout) for the formats they were made for, and where each item was the last
    // call (a turning wheel without its turn), by its place in `items`
    // (2 and 3: the same for the world's thin meshes, MeshSurface::thin, drawn after the rest: the depth tested, not
    // written, and the target's w, the depth kept with the motion, left as it was)
    SDL_GPUGraphicsPipeline* motion_[4] = {};
    SDL_GPUTextureFormat motion_formats_[2] = {};
    int motion_views_ = 0;
    // begin_motion_edges': its targets (the motion with each texel's depth in w while it is open; the across pass's)
    // and end_motion_edges' pipelines (into the runtime's targets, into edge_near_) for their depth format and views
    SDL_GPUTexture* edge_motion_ = nullptr;
    SDL_GPUTexture* edge_near_ = nullptr;
    SDL_GPUTexture* edge_across_ = nullptr; // the across pass's: how far across its near thing is
    SDL_GPUTexture* edge_depth_ = nullptr;
    int edge_w_ = 0, edge_h_ = 0, edge_views_ = 0;
    SDL_GPUTextureFormat edge_depth_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUGraphicsPipeline* edge_pipeline_[2] = {};
    // draw_motion_centre's: its targets, pipelines (one view) and views; reproject_motion's pipeline (for the edges'
    // depth format) and draw_motion's choice of items.
    SDL_GPUTexture* centre_motion_ = nullptr;
    SDL_GPUTexture* centre_depth_ = nullptr;
    int centre_w_ = 0, centre_h_ = 0;
    SDL_GPUTextureFormat centre_depth_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUGraphicsPipeline* centre_motion_pipelines_[4] = {};
    SDL_GPUTextureFormat centre_motion_formats_[2] = {SDL_GPU_TEXTUREFORMAT_INVALID, SDL_GPU_TEXTUREFORMAT_INVALID};
    int centre_motion_views_ = 0;
    Views centre_views_[2];
    SDL_GPUGraphicsPipeline* reproject_pipeline_ = nullptr;
    SDL_GPUTextureFormat reproject_depth_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    MotionItems motion_items_ = MotionItems::All;
    SDL_GPUTextureFormat edge_pipeline_depth_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    int edge_pipeline_views_ = 0;
    SDL_GPUSampler* point_sampler_ = nullptr;
    bool motion_depth_in_w_ = false;
    // draw_lights_low's: its targets (the lights' colour, their directions: as edge_motion_), pipeline (for its views),
    // filtering sampler, and whether the next draw() takes them, drawn at this size.
    // Each twice: this frame's (low_now_) and the last frame's, which light_low_steady.frag blends this frame's into.
    SDL_GPUTexture* low_lit_[2] = {};
    SDL_GPUTexture* low_towards_[2] = {};
    SDL_GPUTexture* low_depth_[2] = {}; // the depth they were added up at (the motion's w, decoded)
    SDL_GPUTexture* low_fresh_lit_ = nullptr; // this frame's alone, before the blending
    SDL_GPUTexture* low_fresh_towards_ = nullptr;
    // With a light left out (set_lights_low_top), in their place: the depth and that light for the eyes; the key (the
    // depth, the light and its mark) as held, and as added up, before a light left out is put back; and all the lights,
    // the one left out too.
    SDL_GPUTexture* low_eye_[2] = {};
    SDL_GPUTexture* low_key_[2] = {};
    SDL_GPUTexture* low_fresh_key_[2] = {};
    SDL_GPUTexture* low_fresh_all_lit_ = nullptr;
    SDL_GPUTexture* low_fresh_all_towards_ = nullptr;
    int low_w_ = 0, low_h_ = 0, low_layers_ = 0;
    // Held at a finer grid (set_lights_low_fine): low_lit_, low_towards_ and low_depth_ at low_tex_w_ x low_tex_h_
    // (low_w_ x low_h_ times low_made_fine_), this frame's depth at the coarse grid in low_fresh_depth_.
    int low_fine_[2] = {1, 1}, low_made_fine_[2] = {1, 1};
    int low_tex_w_ = 0, low_tex_h_ = 0;
    SDL_GPUTexture* low_fresh_depth_ = nullptr;
    SDL_GPUGraphicsPipeline* low_fine_pipeline_ = nullptr;
    // The lights on the ground (set_ground_lights): a layer a level.
    int ground_levels_ = 0, ground_size_ = 512, ground_made_levels_ = 0, ground_made_size_ = 0;
    float ground_half_ = 32, ground_test_ = 0, ground_rows_ = 1, ground_eye_[2] = {};
    bool ground_cull_ = false; // set_ground_cull's
    float ground_at_[6][2] = {}, ground_corner_[6][2] = {}, ground_bottom_[6] = {}; // each level's middle, corner, base
    bool ground_drawn_[6] = {};
    SDL_GPUTexture* ground_lit_ = nullptr;
    SDL_GPUTexture* ground_towards_ = nullptr;
    SDL_GPUTexture* ground_height_ = nullptr;
    SDL_GPUTexture* ground_source_ = nullptr; // each level's motion drawn straight down (its depth in w)
    SDL_GPUTexture* ground_depth_ = nullptr;
    SDL_GPUTextureFormat ground_depth_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUGraphicsPipeline* ground_fill_pipeline_ = nullptr;
    // draw_motion's pipelines for the ground's one view, swapped in while it is drawn.
    SDL_GPUGraphicsPipeline* ground_motion_[4] = {};
    // The drawn world's cover (request_cover): its target (depth in w), depth, download, fence and pipelines.
    SDL_GPUTexture* cover_target_ = nullptr;
    SDL_GPUTexture* cover_depth_ = nullptr;
    SDL_GPUTransferBuffer* cover_download_ = nullptr;
    SDL_GPUFence* cover_fence_ = nullptr;
    int cover_side_ = 0, cover_made_side_ = 0;
    SDL_GPUTransferBuffer* meter_download_ = nullptr; // request_meter's
    SDL_GPUFence* meter_fence_ = nullptr;
    int meter_side_ = 0;
    bool make_meter_download();
    SDL_GPUTexture* eye_meter_ = nullptr; // the picture taken down, its levels to kEyeMeterSide
    static constexpr int kEyeMeterLevels = 4;
    bool eye_meter_wanted_ = false, eye_meter_taken_ = false, meter_of_eye_ = false; // (meter_of_eye_: meter_fence_ is the eye's)
    EyeMeter eye_meter_from_;
    float cover_x_ = 0, cover_z_ = 0, cover_cell_ = 0, cover_low_ = 0, cover_range_ = 0;
    SDL_GPUGraphicsPipeline* cover_motion_[4] = {};
    SDL_GPUTextureFormat cover_motion_formats_[2] = {SDL_GPU_TEXTUREFORMAT_INVALID, SDL_GPU_TEXTUREFORMAT_INVALID};
    int cover_motion_views_ = 0;
    SDL_GPUTextureFormat ground_motion_formats_[2] = {SDL_GPU_TEXTUREFORMAT_INVALID, SDL_GPU_TEXTUREFORMAT_INVALID};
    int ground_motion_views_ = 0;
    bool motion_ground_ = false; // draw_motion drawing the ground: still, opaque meshes alone
    float motion_cutout_reach_ = 0; // set_motion_cutout_reach
    bool ground_ready_ = false, ground_show_ = false;
    bool ground_failed_ = false; // its maps or pipeline refused: not tried again
    gr::Mat4 low_car_, low_last_car_; // set_lights_low_car's, this frame's and the last frame's
    bool low_car_given_ = false, low_last_car_given_ = false;
    // begin_lights_depth's targets (the motion with its depth in w; its depth buffer), and whether the next
    // draw_lights_low takes them
    SDL_GPUTexture* low_source_ = nullptr;
    SDL_GPUTexture* low_source_depth_ = nullptr;
    int low_source_w_ = 0, low_source_h_ = 0, low_source_views_ = 0;
    SDL_GPUTextureFormat low_source_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    bool low_source_drawn_ = false;
    int low_now_ = 0;
    bool low_history_ = false; // the last frame's drawn (at these views' size), and its views kept
    bool low_keys_ = false;    // the last frame's fresh keys there (a light left out), and its views kept
    bool low_top_on_ = false;  // the lights drawn last with a light left out (the eyes then LowTopLights)
    int low_key_now_ = 0;
    unsigned low_frame_ = 0;
    float low_share_ = 0.15f;
    float low_top_ = 0.0f;
    gr::Mat4 low_last_view_proj_[2];
    gr::Vec3 low_last_eye_[2];
    SDL_GPUGraphicsPipeline* low_steady_pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline* low_pipeline_ = nullptr;
    SDL_GPUGraphicsPipeline* low_top_pipeline_ = nullptr; // with a light left out (light_low.frag TOP)
    SDL_GPUGraphicsPipeline* low_steady_top_pipeline_ = nullptr;
    int low_pipeline_views_ = 0;
    SDL_GPUSampler* low_sampler_ = nullptr;
    bool lights_low_on_ = false;
    bool motion_thin_apart_ = false; // set_motion_thin_apart
    // The light is the moon's (Lighting::Sky::glow set): its shadows read the maps once a point, not four times.
    bool moon_shadows_ = false;
    bool grass_ = true; // set_grass
    int low_drawn_w_ = 0, low_drawn_h_ = 0;
    struct Was {
        const gr::GpuModel* model = nullptr;
        gr::Mat4 at;
    };
    std::vector<Was> last_at_;
    static Was place_of(const Item& item) { return {item.model, item.spins ? item.placement * gr::inverse(item.spin) : item.placement}; }
    bool create_motion_pipelines(SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, int views);
    bool create_edge_pipelines();
};

} // namespace openac::render
