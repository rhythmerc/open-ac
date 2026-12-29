#pragma once
// The headset's debug panel, opened from the pause screen (ui/pause_view.h) in our own builds (Dear ImGui, drawn with
// SDL's 2D renderer into the headset's panel canvas), in pages: Drive, the drive's car and skin, track and layout,
// weather, time of day and lighting, taken up by its Restart button; Display, the frames (refresh, half rate, space
// warp), the resolution (on Restart), antialiasing and what is shown; Wheel, the motion wheel and what the controllers
// carry (and the stick's steering assist, in its own window). Each page's columns scroll up and down; nothing in them may run past their sides (cut_off, a unit test).
// It lists what is in
// the content folder beside the drive's track (content/cars, content/tracks, content/weather), each by the name its
// own files give (a car's ui/ui_car.json, a track's or layout's ui_track.json, a weather's [LAUNCHER] NAME), else its
// folder's.
//
// The right controller points at it; its trigger (or A while pointing) clicks, its stick scrolls. The left stick
// and A move between and press its controls too.

#include "drive.h"

#include "openac/feel/haptics.h"

#include <SDL3/SDL.h>

#include <optional>
#include <string>
#include <vector>

namespace openac::app {

class HeadsetMenu {
public:
    // The pointer on the panel this frame: (u, v) from its top left, 0..1.
    struct Pointer {
        bool on = false, pressed = false;
        float u = 0, v = 0;
    };
    // The headset's settings, read and written by draw(): all but the resolution apply at once.
    struct Live {
        bool hud = true;         // the HUD's modules, over the dashboard
        bool numbers = true;     // the debug HUD: speed, gear, rpm and the frame's times, over the dashboard
        bool mirrors = true;     // the car's mirrors show what is behind
        bool mirror_perspective = false, mirror_stereo = false; // each its own reflection; for each eye
        bool space_warp = false; // half the frames drawn, the headset making the ones between
        bool half_rate = false;  // half the frames drawn, each shown twice (HeadsetOptions::half_rate)
        bool warp_head_only = false; // HeadsetOptions::warp_head_only
        bool space_warp_edges = false; // its motion steady at edges in depth
        bool space_warp_near_only = false; // only near things' (HeadsetOptions::space_warp_near_only)
        int space_warp_margin = 1;     // how far past their outline, motion texels, at most
        float space_warp_reach = 0.4f; // texels past it for each texel a frame of motion apart
        float space_warp_limit = 12;   // the farthest the scenery is moved past the car, texels a frame (0: any)
        bool space_warp_running = false; // (read) it is: the headset has it
        bool taa = false;         // temporal antialiasing: the new frame's share, the history's clamp, its filter
        float taa_blend = 0.45f, taa_clamp = 1.25f;
        bool taa_sharp = true;
        float taa_share_speed = 8, taa_box_falloff = 2; // HeadsetOptions'
        bool taa_clip = true;
        float taa_sharpen = 1; // (these three: HeadsetOptions')
        bool taa_sharpen_by_size = true;
        int compositor_sharpen = 0;
        bool can_sharpen = false; // (read) the headset's compositor can
        float texture_bias = 0;   // the world's pictures' mip bias while TAA is on
        int lights_per_tile = 16; // the most lights a grid's tile keeps (0: none drawn; HeadsetOptions::lights_per_tile)
        bool lights_low = true;   // HeadsetOptions::lights_low
        bool low_forms = true;    // HeadsetOptions::low_forms
        bool specialized = true;  // HeadsetOptions::specialized
        bool ground_lights = true; // HeadsetOptions::ground_lights
        bool lights_fine = false;  // HeadsetOptions::lights_low_fine 1 x 2 (else 1 x 1)
        bool ground_show = false;  // HeadsetOptions::ground_show
        float lights_scale = 1;   // HeadsetOptions::lights_scale
        bool taa_car = false;     // the car too
        bool grass = false;       // a track's grass and bushes (HeadsetOptions::grass)
        bool draw_nearest = true; // HeadsetOptions::draw_nearest
        bool grid_lod = true;     // OtherCarsOptions::full_grid below 1
        bool moon_shadows = true; // HeadsetOptions::moon_shadows
        bool light_shadows = false; // HeadsetOptions::light_shadows
        int anisotropy = 4;       // HeadsetOptions::anisotropy: 1 (off), 2, 4, 8 or 16
        bool can_anisotropy = true; // (read) the GPU filters so
        bool draw_choice = false; // (read) the track has a choice of it: read whole
        bool taa_auto = false;    // dynamic resolution may draw with 2x MSAA in its place (HeadsetOptions::taa_auto)
        bool taa_auto_off = false; // (read) it does now
        bool taa_mirrors = true;  // the mirrors' pictures too
        int msaa = 2;             // the eyes' samples (1: none)
        bool mirror_msaa = false; // the mirrors' pictures with two samples
        int reflection_size = 128; // the reflection map's side, texels (0: the sky alone)
        int reflection_faces = 1;  // of its six faces, how many drawn again a frame
        float render_scale = 1;   // the eyes drawn at so many times their size, a side
        bool dynamic_resolution = false;     // the eyes drawn smaller while frames don't keep up
        int dynamic_least = 50;              // the least it goes to, percent of the size chosen (HeadsetOptions::dynamic_least)
        int dynamic_hold = 0;                // held at so many percent of the size chosen (HeadsetOptions::dynamic_hold; 0: not)
        bool dynamic_upscale = true;         // and TAA enlarging them to the size chosen (HeadsetOptions::dynamic_upscale)
        bool dynamic_available = false;      // (read) they can be
        float dynamic_size = 0;              // (read) the size they are drawn at now, of the headset's
        bool taa_available = true; // (read) it can be drawn
        int wheel_degrees = 360;  // the motion wheel's turn from full left to full right (at most the car's)
        int car_wheel_degrees = 0; // (read) the car's own, lock to lock (0: unknown)
        // What the controllers carry (HeadsetOptions::haptics), the push's frequency and the other hand's share; and
        // (read) the profile in use, the last driven with (the Wheel page's cues show it first).
        feel::Haptics haptics;
        float steer_push_hz = 80;
        float other_hand = 0.5f;  // the cues' share on the hand away from the turn
        feel::Steering steering = feel::Steering::Motion;
        float hours = 10;         // the drive's time of day (Drive::hours): set when `time_moved`
        bool reset_all_requested = false; // one explicit reset: keep the selected default weather for the next drive
        bool time_moved = false;
        float time_speed = 0;     // the clock's pace (Drive::time_speed)
        light::Look look;         // the enhancements over AC's picture (Drive::look)
        bool has_csp_config = false; // (read) the track has a CSP config
        // The rain set by hand, its intensity (light::RainState; the road wet through, its water as much), or -1: the
        // weather's.
        float rain_force = -1;
        bool rain_sound = true; // its sound (Drive::rain_sound)
        int wipers = 0;         // the wipers' mode (light::RainOptions::Wipers; Drive::wipers)
        bool wiper_sound = true; // their sound (Drive::wiper_sound)
        bool drawn_shelter = true; // the rain's shelter also from what is drawn (Drive::drawn_shelter)
        float exposure_light = 0, exposure_stops = 0; bool exposure_met = false, exposure_by_eyes = false; // the light the exposure meets, and where it is (Drive::exposure)
        float night = 0; // the night's share of the light (Drive::night)
        light::LightLevels light_levels; // the ambient light's, the moon's and the night sky's strength (Drive::light_levels; kept by a restart, never saved)
        // The splashes' look by hand, for tuning by eye (Drive::splash_tuning, splash_reach; kept by a restart, never saved).
        render::SplashTuning splash;
        float splash_reach = light::RainOptions{}.splash_reach;
        bool splash_open = false; // (checks) its window opened
        bool fades_open = false;  // (checks) the fades' window opened
        bool fade_sky = true;     // HeadsetOptions::fade_sky
        bool record_races = true; // HeadsetOptions::record_races
        // The stick's steering assist by hand (Drive::pad_steering; kept by a restart, never saved), in its own window.
        sim::PadSteeringOptions pad_steering;
        bool pad_steering_open = false; // (checks) its window opened
        int refresh_hz = 0;       // the display's refresh (0: fixed)
        std::vector<float> refresh_rates;
        float eye_scale = 1;      // each eye's picture, of the headset's recommended size: on Restart
        float eye_scale_now = 1;  // (read) the running session's, its eyes `eye_width` x `eye_height`
        int eye_width = 0, eye_height = 0;
        // The controllers' vibration test (its own window, from the Vibration test button).
        struct Vibration {
            int signal = 0;          // 0 a tone, 1 a sweep, 2 clicks
            int hands = 3;           // 1 left, 2 right, 3 both
            float hz = 160, to_hz = 500, amplitude = 0.5f, seconds = 3, cycles = 2;
            int way = 0;             // 0 a waveform, 1 parametric, 2 the plain vibration (VibrationTest::Way)
            float sharpness = 0.5f;  // the parametric clicks' (0..1)
            bool struck = false;     // the waveform clicks struck and ringing down (TestSignal::click_struck)
            float ahead_ms = 60;     // the waveform queued ahead of what plays
            bool play = false, stop = false; // (set) its buttons, this frame
            bool playing = false;    // (read)
            float rate[2] = {};      // (read) each hand's waveform samples a second (0: none, or not yet known)
            float taken = 1;         // (read) of the samples given, the share the runtime took
            struct Parametric {      // (read) each hand's parametric properties, once played that way
                bool available = false, refused = false;
                float min_hz = 0, max_hz = 0, ideal_ms = 0, first_ms = 0;
            } parametric[2];
        } vibration;
    };
    enum class Action { None, Back, Restart, ResetCar, Recenter, Leave, PlayExit, PlayEntrance, PlayBoth };
    // Leave: to the launcher. Play...: the drive's fades shown as it stays, then the panel again
    // Its pages (tabs).
    enum class Tab { Drive, Display, Light, Exposure, Wheel };
    static constexpr int kTabs = 5;
    static void reset_live(Tab tab, Live& live);
    static void reset_all(Live& live);

    // `current`: the drive running now (its track's folder says where the content folder is).
    HeadsetMenu(SDL_Renderer* renderer, const DriveOptions& current);
    ~HeadsetMenu();
    HeadsetMenu(const HeadsetMenu&) = delete;
    HeadsetMenu& operator=(const HeadsetMenu&) = delete;

    // One frame of the panel into the renderer's target (w x h), `dt` seconds after the last. `status`: a line beside
    // its buttons; `busy`: a drive is being read (Restart waits).
    Action draw(int w, int h, double dt, const Pointer& pointer, Live& live, const std::string& status, bool busy);
    // The choices made on it (the current drive's until changed).
    const DriveOptions& chosen() const { return chosen_; }
    // The drive now running (after a restart): what the panel says is driven (no layout given: the track's first).
    void set_current(const DriveOptions& d);
    // Settings with every option of the panel shown (all turned on, a Quest 3's numbers): for pictures and checks.
    static Live everything_shown();
    // Opens a page at the next draw.
    void show(Tab t) { show_ = int(t); }
    // What the last draw could not show whole: a column whose content ran past its side, or the panel past its bottom
    // ("<where>: <n> px past ..."). Empty: everything fits. (A change is logged too: "debug panel: cut off: ...".)
    const std::vector<std::string>& cut_off() const { return cut_off_; }

private:
    struct Entry {
        std::string folder, layout, name;
    };
    void list_skins();
    void draw_drive(float height);
    void draw_display(float height, Live& live);
    void draw_light(float height, Live& live);
    void draw_exposure(float height, Live& live);
    void draw_wheel(float height, Live& live);
    void fit(const char* where, bool height = false); // after a window's content: what ran past it, into cut_off_
    void draw_vibration(int w, int h, Live::Vibration& v);
    void draw_splash_tuning(int w, int h, Live& live);
    void draw_fades(int w, int h, Live& live, Action& action);
    void draw_pad_steering(int w, int h, Live& live);
    std::string name_of_car(const std::string& folder) const;
    std::string name_of_track(const std::string& folder, const std::string& layout) const;
    std::string name_of_weather(const std::string& name) const;

    SDL_Renderer* renderer_;
    std::string content_;  // the cars' and tracks' folders' folder
    std::string weather_;  // the game's weathers
    DriveOptions current_, chosen_;
    std::vector<Entry> cars_, skins_, tracks_, weathers_;
    std::string skins_of_; // the car skins_ lists
    bool scroll_to_ = true;  // bring the chosen rows into view at the next frame
    int exposure_side_ = -1; // the Exposure page's own: 0 the day's, 1 the night's, -1 not chosen yet (as the time is)
    bool vibration_open_ = false, splash_open_ = false, pad_steering_open_ = false, fades_open_ = false;
    int show_ = -1; // the page to open at the next draw (-1: as it is)
    float pad_strength_ = 0.5f; // the stick steering's one slider, as last moved
    std::optional<feel::Steering> cue_profile_; // the profile the Wheel page's cues show (none yet: the one in use)
    std::vector<std::string> cut_off_, cut_logged_;
};

} // namespace openac::app
