#pragma once
// A track and a car drawn by the forward renderer in a window (drive.h): the car on the track's first grid spot
// (AC_START_0, else the first pit box). Cameras, switched with C: chase (behind the car), in the car (the driver's
// eyes), free (WASD to move, Q/E down and up, the mouse held to look, Shift faster). --shot writes frame n and quits.
// With a car on a track the car drives (docs/PHYSICS.md): keys and pad in docs/DRIVING.md. Esc (a pad's Start) pauses it
// (docs/PAUSE.md).

#include "multiplayer_options.h"
#include "other_cars.h"

#include "openac/launcher/settings.h"
#include "openac/light/clouds.h"
#include "openac/light/look.h"
#include "openac/light/made_weather.h"
#include "openac/light/rain.h"
#include "openac/sim/pad_steering.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace openac::app {

struct SceneOptions {
    std::string track;  // a track's folder (content/tracks/<name>)
    std::string layout; // its layout (empty: the first)
    std::string pack;   // DriveOptions::pack
    bool stream = false; // DriveOptions::stream
    int cell_levels = -1; // DriveOptions::cell_levels
    float draw_limit = 0; // DriveOptions::draw_limit
    bool blocks = true; // DriveOptions::blocks
    bool models = false; // DriveOptions::models
    std::string car;    // a car's folder (content/cars/<name>); empty: none
    std::string skin;   // its skin (skins/<name>); empty: the first by name
    std::string game;   // DriveOptions::game
    std::string place = "AC_START_0";
    int race_laps = 0;               // DriveOptions::race_laps
    std::vector<OtherCar> opponents; // DriveOptions::opponents
    TrafficOptions traffic;          // DriveOptions::traffic
    bool free_roam = false;          // DriveOptions::free_roam
    bool manual = false;             // DriveOptions::manual
    sim::Aids aids;                  // DriveOptions::aids
    OtherCarsOptions other_cars;
    bool light_car = OtherCarsOptions::kLight; // DriveOptions::light_car
    int field_threads = -1; // DriveOptions::field_threads
    unsigned race_seed = 0; // DriveOptions::race_seed
    double strength = 1;    // DriveOptions::strength
    double grid_wait = 2;   // DriveOptions::grid_wait
    int heard = 4;          // DriveOptions::heard
    MultiplayerOptions multiplayer; // DriveOptions::multiplayer
    float glide = 0; // DriveOptions::glide
    float follow = 0; // DriveOptions::follow
    std::string weather = "3_clear"; // DriveOptions::weather
    std::optional<openac::light::MadeWeather> made; // DriveOptions::made
    std::optional<float> fog_km;     // DriveOptions::fog_km
    std::optional<float> wind, wind_heading; // DriveOptions::wind, wind_heading
    std::optional<float> storm;              // DriveOptions::storm
    std::optional<std::array<float, 4>> storm_strike; // DriveOptions::storm_strike
    float hours = 10;                // DriveOptions::hours
    std::vector<std::pair<float, std::string>> changes; // DriveOptions::changes
    float time_speed = 0;            // DriveOptions::time_speed
    openac::light::Look look = openac::light::Look::enhanced(); // DriveOptions::look
    openac::light::LightLevels light_levels; // DriveOptions::light_levels
    unsigned cloud_seed = 0;         // DriveOptions::cloud_seed
    openac::light::CloudOptions clouds; // DriveOptions::clouds
    openac::light::RainOptions rain;    // DriveOptions::rain
    openac::sim::PadSteeringOptions pad_steering; // DriveOptions::pad_steering
    int stick_assist = 50;                        // DriveOptions::stick_assist
    int msaa = 4;
    std::string shader_cache; // HeadsetOptions::shader_cache
    int anisotropy = 4; // anisotropic texture filtering: 1 (off), 2, 4, 8 or 16
    bool shadows = true; // the sun's shadows
    bool dark_shadows = false; // drawn while the sun gives no light too (render::ShadowOptions::skip_dark off)
    bool moon_shadows = true;  // cast by the moon by night (render::ShadowOptions::moon)
    int lights_draw = 0;      // an experiment: ForwardRenderer::set_lights_draw (HeadsetOptions::lights_draw)
    bool join_draws = true;   // ForwardRenderer::set_join_draws (HeadsetOptions::join_draws)
    int lights_per_tile = 16; // the most lights a tile holds (render::LightTiles; HeadsetOptions::lights_per_tile)
    float shadow_reach[3] = {}; // m: the track's cascades' (render::ShadowOptions::distance; 0: as they are)
    bool light_shadows = OtherCarsOptions::kLight; // the cars' from lighter meshes (render::ShadowOptions::light)
    float others_shadows = -1; // m: how far the other cars cast theirs (render::ShadowOptions::travelling; -1: as it is)
    int reflection_size = 128; // the reflection map's side, texels; 0: reflections of the sky alone
    int reflection_faces = 1;  // of its six faces, how many drawn again a frame (1 to 6)
    float reflection_proxy = 15; // looked up as from where the car is now, on a sphere this many metres about it (0: as drawn)
    int wet_lamps = 128;       // the side of the map of lamps a wet road mirrors (render::ForwardRenderer::set_wet_lamps; 0: none)
    bool grass = true;         // a track's grass and bushes (render::MeshSurface::grass)
    bool draw_nearest = false; // our own draw distances (render/draw_reach.h), not AC's (which a window keeps)
    int mirror_size = 512;     // the mirrors' pictures' longer side, texels (render::MirrorOptions); 0: none
    bool mirrors = true;       // the car's mirrors show what is behind
    bool mirror_perspective = false; // each mirror its own reflection of the view (render::Mirror)
    std::string shot;
    // With shot: space warp's motion vectors of the shot's frame (ForwardRenderer::draw_motion, from the frame before)
    // written as a picture a quarter of its size: each texel's direction its hue, its length in the frame's pixels its
    // brightness (full at 32; black: nothing drawn). To a path ending in .f32: each texel's four floats as they are
    // (normalized device coordinates; w the depth), top row first.
    std::string shot_motion;
    bool motion_edges = false; // those with steady edges (render::ForwardRenderer::begin_motion_edges)
    bool motion_near_only = false; // only near things' (MotionEdges::slower false)
    int motion_margin = 1;     // their margin, texels of the motion picture, at most
    float motion_reach = 0.4f; // texels of it for each texel a frame of motion apart
    float motion_limit = 12;   // the most texels a frame from what the car carries (ForwardRenderer::MotionEdges; 0: any)
    int shot_frame = 30;
    int shot_count = 1; // above 1: so many frames from shot_frame on, each into shot with "_<frame>" before its ending
    bool taa = false;  // temporal antialiasing (render/temporal.h; not with shot_motion), its settings
    float taa_blend = 0.3f, taa_clamp = 1.25f;
    bool taa_sharp = true;
    float taa_spread = -1;    // the jitter's reach, of a pixel (below 0: half of one, all of one without MSAA)
    float texture_bias = 0;   // the world's pictures' mip bias while TAA is on (below 0: sharper)
    bool taa_car = false;     // the car too (else only what is around it)
    bool taa_mirrors = true;  // the mirrors' pictures too
    int mirror_msaa = 1;      // the mirrors' pictures' samples (1 or 2)
    float render_scale = 1;   // the frame drawn at so many times the window's size, a side (render::frame_size)
    int width = 1600, height = 900;
    std::optional<std::array<float, 3>> camera, look_at; // a free camera placed so (world)
    std::optional<std::array<float, 3>> camera_to; // and then flown there, looking that way (a streamed track's check)
    float camera_speed = 30;                       // m/s, a frame's time each frame (a shot's: 1/60 s)
    std::string sweep; // a text file of free cameras, a line each: name x y z heading pitch (radians; heading 0 looks along
                       // +z, towards +x as it grows): --shot is then the folder their pictures go to, <name>.png
    double throttle = 0, brake = 0, steer = 0; // held inputs, on top of the keys and pad (for checks)
    double steer_rate = 0;          // and the steering turned on by so much a second
    float head_yaw = 0;             // in the car, or the camera flown (camera_to): the head turned to the right, degrees (for checks)
    double report = 0;              // > 0: drive this many seconds without a window, printing the car's state
    std::string sound_out;          // with report: the car's sounds, heard from the driver's eyes, into this WAV file
    std::string sound_trace;        // and each event's gain each frame into this CSV file (sound::CarSound::trace)
    std::string feel_trace;         // and the wheels each step into this CSV file: what the feel is made from
    double frame_rate = 0;          // > 0: the report's drive stepped and heard at this many frames a second, as a
                                    // screen or headset would (the physics' whole steps within each); 0: each step
    std::string sound_levels;       // and the game's levels for it ("engine=0,tyres=0": sound::CarSound::set_level)
    bool cockpit = false;           // start in the car
    bool hud = true;                // the HUD over the drive: the player's layout, else openac.essentials' (docs/HUD.md)
    bool hud_check = false;         // with the layout of openac.check in place of the essentials
    float fov = 0;                  // the view's height, degrees (0: in the car 1 radian, about AC's own 56; else 54)
    bool sound = true;              // the car's sounds (not while taking a shot)
    std::string laps;               // DriveOptions::laps
    std::string races;              // DriveOptions::races
    bool record_races = true;       // false: none kept
    std::string settings;           // the file the pause screen's settings are kept in (launcher/settings.h); "" none
    std::string pause;              // for a shot: paused, on this of the pause screen: session, view, picture or results
};

// The settings the pause screen shows as these options, and the options as it left them.
launcher::PlayerSettings player_settings(const SceneOptions& o);
void use_settings(SceneOptions& o, const launcher::PlayerSettings& s);

int run_scene(const SceneOptions& options);

} // namespace openac::app
