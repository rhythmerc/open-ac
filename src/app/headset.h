#pragma once
// A VR headset (builds with GT3R_XR). The eyes are drawn straight into the headset's image of two layers
// (xr::Session::eye_array), both in one pass (views 2, multiview) or one pass per eye (views 1).
//
// - run_headset: a model, standing beside it (the multiview spike's harness), its frame timings printed at the end.
// - run_headset_drive: the drive (drive.h) from the driver's seat: the seat at the car's DRIVEREYES, the head's own
//   movement on top; the controllers (or any pad) drive as docs/DRIVING.md says, both grips held turning them like the
//   car's steering wheel (`wheel_degrees` lock to lock is the car's full lock; the wheel in the car turns as the hands
//   do). A small panel over the dashboard (the debug HUD)
//   shows the speed, gear and rpm and the frame's times; the times are logged every 5 seconds. The left controller's
//   menu button pauses the drive and opens the pause screen (ui/pause_view.h, docs/PAUSE.md). In our own builds (the CMake
//   option OPENAC_DEBUG_PANEL) that has a button for the debug panel (headset_menu.h), whose Restart reads the drive it
//   was given while this one stays in view, then drives it; with a new resolution it starts the headset's session again
//   too (the drive read again).

#include "app/other_cars.h"
#include "openac/feel/haptics.h"
#include "openac/launcher/settings.h"

#include "scene/model.h"


#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace openac::app {

class Drive;
struct DriveOptions;

struct HeadsetOptions {
    int views = 2;          // 2: multiview, one pass; 1: a pass per eye
    int msaa = 2;           // 1, 2, 4 or 8 samples, resolved into the headset's image
    std::string shader_cache; // a file the GPU's pipelines are kept in between runs (GpuOptions::pipeline_cache); empty: none
    int anisotropy = 4;     // anisotropic texture filtering: 1 (off), 2, 4, 8 or 16
    double loading_hold = 0; // the loading screen kept at least so many seconds (to look at it)
    bool record_races = true; // races kept as driven (DriveOptions::races)
    bool fade_sky = true; // leaving, the sky in the fog's color (Drive::set_fade_sky)
    double exit_after = -1; // for checks: Exit pressed so many s into the drive (with `pause`: in the pause screen)
    int frames = 0;         // quit after this many drawn frames (0: until the headset's session ends)
    int copies = 1;         // the model drawn this many times (a heavier scene)
    bool gpu_time = false;  // every 10th frame waits for the GPU and times its work (stalls that frame)
    // Each part of a frame on the GPU (shadows, reflection, mirrors, eyes, space warp's motion, antialiasing) in a
    // command buffer of its own, timed, and their medians logged with the frame rate (not with dynamic resolution,
    // which goes by whole frames).
    bool gpu_parts = false;
    // The most lights a tile of the lights' grid holds (render::LightTiles: those lighting the most of it).
    int lights_per_tile = 16;
    int lights_draw = 0; // an experiment: the eyes' lights from each draw's list of up to this many (render::ForwardRenderer::set_lights_draw)
    int mirror_lights = 4; // render::ForwardRenderer::set_mirror_lights (0: all)
    int wet_lamps = 128;   // the side of the map of lamps a wet road mirrors (render::ForwardRenderer::set_wet_lamps; 0: none)
    // The lights added up at space warp's (or temporal antialiasing's) motion's texels, which each pixel takes at its
    // depth (render::ForwardRenderer::draw_lights_low); off: each pixel adds up its tile's.
    bool lights_low = true;
    // Its eyes in the lean forms (render::ForwardRenderer::set_low_forms; the debug panel's Light › Lean): `--low-forms lean|whole`.
    bool low_forms = true;
    // Its eyes' shaders made for the drive's switches, what it can never have left out (render::ShaderSwitches;
    // the debug panel's Light › Specialized): `--specialize on|off`; off, every part read from the uniforms.
    bool specialized = true;
    float lights_low_share = 0.15f; // each frame's share of them as they are held steady (1: each frame's alone)
    int lights_low_fine[2] = {1, 1}; // held steady at a grid this many times finer each way (1 x 1: their own)
    bool lights_low_car = true;      // the car's own lights' share held as it moves with the car (else in the world)
    // The lights on the ground (render/forward.h set_ground_lights): levels (0: none), texels a side, level 0's half
    // side (metres), and metres more a pixel may be off the ground (1e6: all within them, for timing). `ground_lights`
    // the debug panel's switch for them, `ground_show` its tint of the pixels that take them.
    int ground_levels = 6, ground_size = 256; // (6 x 256 from 16 m: 0.4 ms less than 5 x 512 from 32 m on the Quest)
    bool ground_lights = true;
    float head_yaw = 0; // the seated space turned to the right, degrees (--head-yaw: a picture looking aside, for checks)
    float ground_half = 16, ground_test = 0, ground_rows = 1;
    bool ground_show = false;
    // Space warp's motion drawn once between the eyes for the world, each eye's made from it, the car the eyes sit in
    // drawn in both (render/forward.h draw_motion_centre): `--motion-centre on|off`.
    bool motion_centre = true;
    // The world's alpha-tested meshes left out of space warp's motion past this many metres (0: all drawn):
    // `--motion-foliage <m>` (ForwardRenderer::set_motion_cutout_reach).
    float motion_foliage = 0;
    // Meshes side by side and drawn alike drawn in one call (ForwardRenderer::set_join_draws): `--join-draws on|off`.
    bool join_draws = true;
    float lights_low_top = 0.0f;    // render::ForwardRenderer::set_lights_low_top (0: none)
    int lights_car = 0;             // render::ForwardRenderer::set_lights_car (0: as the rest)
    bool lights_cull_draws = true;  // render::ForwardRenderer::set_lights_cull_draws (docs/LIGHTING_COST.md)
    bool cars_first = true;         // render::ForwardRenderer::set_cars_first
    bool lights_bound = true;       // render::ForwardRenderer::set_lights_bound (docs/LIGHTING_COST.md)
    bool lights_ground_cull = true;  // render::ForwardRenderer::set_ground_cull (docs/LIGHTING_COST.md)
    // Their texels a side, times the motion's, 1..4 (1: the motion's own; above, the motion itself drawn that much larger,
    // space warp's targets taking its texels): sharper lamp pools and cones, the lights' pass's cost times the scale
    // squared.
    float lights_scale = 1;
    // An experiment, for comparisons: above x1 too, the lights' depth from a pass of their own (as before the motion was
    // drawn at their size: docs/LIGHTING.md).
    bool lights_own_depth = false;
    bool still_head = false; // the eyes held straight ahead (for checks: a simulated headset wobbles)
    float head_turn = 0;     // with still_head: turned this many degrees to the left a frame
    float head_move = 0;     // with still_head: carried this many metres ahead a frame
    float head_rise = 0;     // with still_head: raised this many metres a frame
    int still_world = 0;     // from this frame drawn on, the seat held where it was (the car's own motion left out)
    bool shadows = true;    // the sun's shadows (their maps drawn once a frame for both eyes)
    bool dark_shadows = false; // SceneOptions::dark_shadows
    bool moon_shadows = true;  // SceneOptions::moon_shadows (the debug panel's Light › Moon shadows)
    float shadow_reach[3] = {}; // SceneOptions::shadow_reach
    bool light_shadows = OtherCarsOptions::kLight; // SceneOptions::light_shadows (the debug panel's Light › Shadow LOD)
    float others_shadows = -1; // SceneOptions::others_shadows
    int reflection_size = 128; // the reflection map's side, texels; 0: reflections of the sky alone (the panel's setting)
    int reflection_faces = 1;  // of its six faces, how many drawn again a frame (1 to 6; the panel's setting)
    float reflection_proxy = 15; // render::ReflectionOptions::proxy (`--reflection-proxy <metres>`, 0: as drawn)
    // A track's grass and bushes (render::MeshSurface::grass; the settings' Grass and Bushes). Off in the headset: 2.1 ms
    // of the frame at Magione on the Quest (eyes, reflection and mirrors), 0.6 at Brands Hatch.
    bool grass = false;
    // A track read whole drawn by our own draw distances (render/draw_reach.h), else AC's at its cockpit's FOV
    // (render::headset_lod_scale): `--draw-distance nearest|ac`. For comparisons, not kept in args.txt.
    bool draw_nearest = true;
    int mirror_size = 512;  // the mirrors' picture's width, texels (render::MirrorOptions); 0: none
    bool mirrors = true;    // the car's mirrors show what is behind (the panel's settings, render::Mirror):
    bool mirror_perspective = false; // each its own reflection, the car in it
    bool mirror_stereo = false;      // for each eye
    bool hud = true;        // the HUD's packages on the panel (docs/HUD.md)
    bool hud_check = false; // the layout of openac.check in place of openac.essentials'
    bool debug_hud = false;  // the debug HUD: the drive's numbers on the panel
    bool sound = true;      // the car's sounds, heard from the head
    int refresh_hz = 72;    // the display's refresh, when the headset offers it (72, 80, 90, 120)
    float eye_scale = 1.25f; // the eyes' resolution, of the headset's recommended size (0.7 .. 1.3)
    int wheel_degrees = 360; // the motion wheel: the hands' turn from full left to full right (90 .. 360: two arms turn no further), at most the
                             // car's own (twice its STEER_LOCK)
    // What the controllers carry while driving (feel/haptics.h): Motion's while both grips hold the wheel, Stick's
    // while the stick steers; each cue's switch and strength.
    feel::Haptics haptics;
    float steer_push_hz = 80;      // the steering push's frequency (Hz, 55..200: the parametric vibration's range)
    float other_hand = 0.54f;       // the lock's and the push's share on the hand away from the turn (0..1)
    int foveation = 0;      // 0..3: fewer pixels shaded towards the eyes' edges, when the headset has it (multiview)
    bool space_warp = false; // half the refresh, the headset making the frames between from motion and depth (multiview)
    // Without space warp: half the refresh, each frame shown twice, the headset turning it to the head's pose the second
    // time (xr::Settings::half_rate).
    bool half_rate = false;
    // Space warp's motion the head's alone: its vectors zero, its depth kept (the scenery passing the car not carried on).
    bool warp_head_only = false;
    bool space_warp_edges = true;  // its motion steady at edges in depth (render::ForwardRenderer::begin_motion_edges)
    bool space_warp_near_only = false; // only near things' edges (MotionEdges::slower false)
    int space_warp_margin = 8;     // how far past their outline, motion texels (1..8), at most
    float space_warp_reach = 0.4f; // texels past it for each texel a frame they and what is beside them move apart
    float space_warp_limit = 12;   // the farthest the scenery is moved past the car, motion texels a frame (0: any)
    bool taa = false;       // temporal antialiasing (render/temporal.h; multiview, not with foveation), an experiment:
    float taa_blend = 0.45f, taa_clamp = 1.25f; // render::TemporalOptions (the headset's blend: the desktop's is 0.3)
    bool taa_sharp = true;
    // Enlarging (render::TemporalOptions; not kept in args.txt): the new frame's whole share where the picture moves so many
    // target pixels a frame (0: off), the clamp's samples counted by nearness (0: alike), the history clipped. On since
    // 2026-12-20: far fewer artifacts enlarging from the lower sizes, by eye in the headset.
    float taa_share_speed = 8, taa_box_falloff = 2;
    bool taa_clip = true;
    // TAA's sharpening (render::TemporalOptions::sharpen, AMD's RCAS; the player's Sharpen): its strength (0: off), growing
    // with the enlargement or fixed.
    float taa_sharpen = 1;
    bool taa_sharpen_by_size = true;
    // The headset's compositor sharpening in its place, for comparisons (gt3r::xr::Settings::sharpening: 1 its cheap filter, 2
    // its best; 0: TAA's): while the eyes are drawn smaller than shown, or at any size without taa_sharpen_by_size. Not kept
    // in args.txt; turned down 2026-12-16 for its halos.
    int compositor_sharpen = 0;
    float taa_spread = -1;    // the jitter's reach, of a pixel (below 0: half of one, all of one without MSAA)
    float texture_bias = -1;   // the world's pictures' mip bias while TAA is on (below 0: sharper)
    bool taa_car = false;     // the car too (else only what is around it): 1.4 ms of the Quest's GPU behind a full grid
    bool taa_auto = false;    // with taa and dynamic_resolution: 2x MSAA in its place while the eyes would be below 0.75 of their
                              // size with it (render/dynamic_resolution.h, TAA Auto)
    bool taa_mirrors = true;  // the mirrors' pictures too
    int mirror_msaa = 1;      // the mirrors' pictures' samples (1 or 2)
    float render_scale = 1;   // the eyes drawn at so many times `eye_scale`'s size, a side, while driving (render::frame_size)
    bool dynamic_resolution = false; // the eyes drawn smaller while frames don't keep up (render/dynamic_resolution.h)
    bool dynamic_check = false;      // or at another size every 8 frames, whatever the load (for checks)
    int dynamic_least = 50;          // the least it goes to, percent of the size chosen, a side (the player's Minimum
                                     // Resolution; never below render::DynamicResolution::kLeast of the headset's own)
    int dynamic_hold = 0;            // above 0: the eyes drawn at so many percent of the size chosen, a side (TAA's
                                     // part of what it shows), whatever the load (for comparisons; not kept in args.txt)
    bool dynamic_upscale = true;     // with it and taa: only the drawn part smaller, TAA enlarging it to the size chosen
                                     // (render::part_of's upscale; else the compositor stretches a smaller picture)
    bool taa_auto_check = false;     // with taa: TAA and TAA Auto's MSAA in turn every 60 frames, whatever the load (for checks)
    // The controls' hints beside the wheel (controls_hints.h): every drive (the settings' Always show controls tutorial,
    // --tutorial-always), else until they have been seen through once (--tutorial-seen); the gears' with a manual gearbox
    // until seen once with one (--shift-tutorial-seen).
    bool tutorial_always = false, tutorial_seen = false, shift_tutorial_seen = false;
    std::string shot;       // a PNG of both eyes side by side, drawn at frame `shot_frame` (into a texture of our own)
    int shot_frame = 60;
    int shot_count = 1;     // above 1: so many frames from shot_frame on, each into shot with "_<frame>" before its ending
    std::string shot_panel; // and one of the panel over them (the HUD, the pause screen), transparent where it is clear
    std::string pause;      // paused from the start, on this of the pause screen: session, view, picture, wheel, results or debug (for checks)
    // With `pause`: the beam from where a right hand would be to this point of the panel (0..1 from its top left), without a
    // controller (for checks).
    std::optional<std::array<float, 2>> point;
    double throttle = 0, steer = 0; // the drive's held inputs (for checks)
    // When the settings panel's choices change (a drive started, the panel closed): the drive and these options (the
    // Quest app writes them into args.txt, for the next start).
    std::function<void(const DriveOptions&, const HeadsetOptions&)> remember;
    // Called when the drive is left from the panel, before its session ends (not when the headset ends it).
    std::function<void()> leave;
};

// Effective public Quest release defaults, from args_file.cpp plus the original
// main.cpp reflection override and release-only recording policy.
inline HeadsetOptions quest_defaults() {
    HeadsetOptions h;
    h.taa = true; h.msaa = 2; h.render_scale = 1;
    h.reflection_size = 256; h.dynamic_resolution = true; h.space_warp = true;
    h.record_races = false;
    return h;
}
void reset_quest_section(HeadsetOptions& h, const std::string& key);

// Argument round-trip for the diagnostic HUD (default remains off).
inline bool read_debug_hud_arg(const std::string& arg, bool& enabled) {
    if (arg == "--debug-hud") enabled = true;
    else if (arg == "--no-debug-hud") enabled = false;
    else return false;
    return true;
}

// The settings the pause screen shows as these options; and what changed on it, from `before` to `after`, put into the
// options (the rest, set finer in the debug panel, left alone).
launcher::PlayerSettings player_settings(const HeadsetOptions& o);
void use_settings(HeadsetOptions& o, const launcher::PlayerSettings& before, const launcher::PlayerSettings& after);

// 0 on success; 1 when no headset or no device.
int run_headset(const gt3r::scene::Model& model, const HeadsetOptions& options);
// The drive read (Drive::load) while the headset shows the loading screen (loading_screen.h), then driven. kDriveUnread:
// its car or track cannot be read (said why).
inline constexpr int kDriveUnread = 4;
int run_headset_drive(const DriveOptions& drive_options, const HeadsetOptions& options);

} // namespace openac::app
