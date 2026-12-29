#pragma once
// A track and a car on it: the models loaded (the track's on threads), the car's physics over the track's surfaces, and
// where each model is drawn as the car drives. The window (scene_view.h) and the headset (headset.h) both drive one.
//
// The car's moving parts follow its physics: WHEEL_xx (spins, steers, rises with the suspension), DISC_xx (spins,
// steers), SUSP_xx (steers, rises), and the steering wheel (STEER_HR, STEER_LR: turned about the node's own z axis,
// the steering column, by the input times STEER_LOCK). The cabin's instruments: needles (analog_instruments.ini, each
// ARROW_ node turned about its own z axis), lamps lit from their values on and readouts written on DISPLAY_DATA in
// the game's fonts (digital_instruments.ini, content/fonts); those under STEER_HR turn with the wheel. The driver's
// eyes are car.ini's [GRAPHICS] DRIVEREYES, in the model's frame. Its mirrors are the meshes data/mirrors.ini names.

#include "multiplayer_options.h"
#include "other_cars.h"
#include "track_stream.h"

#include "openac/feel/road.h"
#include "openac/feel/torque_levels.h"
#include "openac/formats/ac/track.h"
#include "openac/formats/ac/weather.h"
#include "openac/formats/traffic_lanes.h"
#include "openac/hud/lap_timer.h"
#include "openac/hud/snapshot.h"
#include "openac/hud/track_map.h"
#include "openac/light/clouds.h"
#include "openac/light/csp_track.h"
#include "openac/light/day.h"
#include "openac/light/look.h"
#include "openac/light/made_weather.h"
#include "openac/light/rain.h"
#include "openac/light/bolt.h"
#include "openac/light/storm.h"
#include "openac/net/lobby.h"
#include "openac/net/conditions_wire.h"
#include "openac/net/session.h"
#include "openac/net/traffic_wire.h"
#include "openac/render/forward.h"
#include "openac/render/windscreen.h"
#include "openac/sim/car_sim.h"
#include "openac/sim/driver.h"
#include "openac/net/race_wire.h"
#include "openac/race/race.h"
#include "openac/race/recording.h"
#include "openac/traffic/traffic.h"
#include "openac/sim/field.h"
#include "openac/sim/pad_steering.h"
#include "openac/sim/track_collision.h"
#include "openac/sim/wind.h"
#include "openac/sound/rain_sound.h"
#include "openac/sound/thunder.h"
#include "openac/sound/wiper_sound.h"

#include "render/math3d.h"

#include <array>
#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <unordered_map>
#include <vector>

namespace gt3r::render {
class GpuContext;
class GpuModel;
} // namespace gt3r::render

namespace openac::sound {
class Mixer;
class AudioOutput;
class CarSound;
struct Listener;
} // namespace openac::sound

namespace openac::app {

struct DriveOptions {
    bool custom_pad_steering = false; // explicitly saved advanced per-car steering
    std::string track;  // a track's folder (content/tracks/<name>)
    std::string layout; // its layout (empty: the first)
    // The track's pack (docs/STREAMING.md) to read it from instead of its models; empty: the one it has
    // (stream::find_track_pack), streamed, else its models. One built from other models than the track's now is not read.
    std::string pack;
    // With a pack: its cells loaded as the eyes and the cars come near them (TrackStream), not held whole.
    bool stream = false;
    // Streamed: its cells' made levels drawn where their error is under a pixel (docs/STREAMING.md "Made levels"): -1 the
    // view's own pixels (set_view_height), 0 none, n as if the view were n pixels high.
    int cell_levels = -1;
    // Streamed: no cell drawn past this many metres from the eyes (0: as far as each piece's own draw distance).
    float draw_limit = 0;
    // Streamed: a pack's far blocks drawn for their cells (--blocks off: the cells always, to tell them apart).
    bool blocks = true;
    bool models = false; // its models even when it has a pack (--models)
    std::string car;    // a car's folder (content/cars/<name>); empty: none
    std::string skin;   // its skin (skins/<name>); empty: the first by name
    // The install whose own files the drive reads (openac/base/game_folder.h); empty: the one the car is in.
    std::string game;
    std::string place = "AC_START_0";
    // > 0 with a place along the AI line: the car carried along the line at this speed (km/h) instead of driven, for
    // timing a stretch of the lap as a driver sees it go by.
    float glide = 0;
    // > 0: the car driven along the AI line by the driver of docs/RACE.md (Drive::advance's inputs then only the horn), at
    // up to this speed (km/h), for repeatable checks.
    float follow = 0;
    // The weather's light and sky (the game's content/weather/<name>); none found: a plain sky.
    std::string weather = "3_clear";
    // The Enhanced weather (light/made_weather.h): made at its cover from the install's clear and overcast weathers
    // (3_clear, 7_heavy_clouds) instead of the one named in `weather`; none: the named one.
    std::optional<light::MadeWeather> made;
    // The fog at this visibility, km, over the weather's own (light::set_fog); none: the weather's.
    std::optional<float> fog_km;
    // The Enhanced weather's wind near the ground, km/h (--wind; sim/wind.h), and the way it blows towards (degrees from
    // +z towards +x); none: light::kMadeWind towards light::kWindHeading. The game's weathers have none.
    std::optional<float> wind, wind_heading;
    // The Enhanced weather's thunderstorm while it rains, 0 (none) to 1 (light/storm.h: how often lightning strikes and
    // how near; --storm); none: 0.
    std::optional<float> storm;
    // For a check: a strike to the ground this far (m) the way given (degrees from +z towards +x) this many seconds into
    // the drive's storm clock, whatever the storm's own (--storm-strike <m>,<degrees>,<s>[,<hold s>]; it needs rain and
    // --storm); its bolt kept fully lit for the last that long (0: as it goes; for timing it).
    std::optional<std::array<float, 4>> storm_strike;
    float hours = 10;      // the time of day, hours since midnight (light::day_light)
    // For checks (--change-at): what a player changes in the pause menu, so many seconds into the drive, in order: vanilla,
    // enhanced, filmic, neutral, rain, dry.
    std::vector<std::pair<float, std::string>> changes;
    float time_speed = 0;  // the clock's pace: the day's seconds a second (0: it stands still)
    light::Look look = light::Look::enhanced(); // the enhancements over AC's picture (light::Look; Enhanced by default)
    light::LightLevels light_levels; // the ambient light's, the moon's and the night sky's strength by hand (kept by a restart, never saved)
    // The clouds' layout (ac::cloud_places' seed): 0, a new one each time a drive is read, as AC lays them out anew
    // each time it starts; else the same one for the same number.
    unsigned cloud_seed = 0;
    light::CloudOptions clouds; // the procedural clouds (light::Look::clouds)
    light::RainOptions rain;    // the rain (light::Look::rain; light/rain.h)
    sim::PadSteeringOptions pad_steering; // a stick's or the keys' steering (sim::PadSteering; docs/PAD_STEERING.md)
    // Stick Steering Assist, the player's (launcher::PlayerSettings::stick_assist): its strength, percent. Other than 50
    // (the defaults) it sets those of pad_steering its one slider sets (PadSteeringOptions::from_strength).
    int stick_assist = 50;
    // Where the best laps are kept (hud/best_laps.h): this car's on this layout read at the start and written when it is
    // beaten. Empty: neither (checks; a drive along the AI line by itself is never kept either way).
    std::string laps;
    // Where races are kept as they were driven (race/recording.h, docs/RACE.md "Races recorded"), the newest kRacesKept.
    // Empty: nowhere (always in a release: only builds with the debug panel record).
    std::string races;
    // A race (docs/RACE.md): its laps (0: no race), and the other cars, from the grid's first place (AC_START_0) back, the
    // player's place passed over.
    int race_laps = 0;
    std::vector<OtherCar> opponents;
    OtherCarsOptions other_cars;
    // The player's car drawn from its lighter model where one was made (app/car_lod_files.h): --light-car on|off.
    bool light_car = OtherCarsOptions::kLight;
    // Free roam (docs/LAUNCHER.md): no clock. The lap timer runs for the map alone; the HUD's session is "freeroam", the
    // pause screen's an untimed drive, and no best lap is kept.
    bool free_roam = false;
    // The gearbox as the player shifts it (the car screen's Transmission, --transmission manual): B up a gear, A down one.
    // Else automatic, reverse while B is held (docs/DRIVING.md).
    bool manual = false;
    // ABS and traction control as the player chose them (--abs, --tc; the launcher's Assists): the car's own by default.
    sim::Aids aids;
    TrafficOptions traffic;
    unsigned race_seed = 0; // who drives the other cars (sim::Field::reset); 0: anyone
    double strength = 1;    // theirs (sim::PaceOptions::strength), the same all race
    double grid_wait = 2;   // s from the start to the first light (race::Options::before)
    int heard = 4;          // the other cars heard at once, the nearest (within 150 m); 0: none
    // The player's car's steering torque level at each speed (feel/torque_levels.h), for the steering push: measured
    // as the drive loads (well under a second), or read from <user data>/cache/steering/<car>.txt when kept there for
    // the same physics, car files and setup.
    bool torque_levels = false;
    int field_threads = -1; // that move the other cars, beside the one that draws; -1: chosen from the processor
    int max_picture = 4096; // pictures larger than this are halved until they fit
    MultiplayerOptions multiplayer;
};

class Drive {
public:
    // Reads everything, printing what it read; null (the reason printed) when the track or car cannot be.
    static std::unique_ptr<Drive> load(const DriveOptions& options);
    ~Drive();

    // The models onto the GPU (their pictures and vertices then leave main memory); items() from then on.
    bool upload(gt3r::render::GpuContext& gpu);
    void release_gpu(); // before the device goes

    // The car driven `seconds` with these inputs: the physics' fixed steps, the rest carried to the next call. The
    // steering from a stick or keys (`pad`) eased through sim::PadSteering; else (a steering wheel) taken as it is. A
    // first call with `pad` after one without is the hands letting go of the wheel (PadSteering::release).
    void advance(const sim::Controls& controls, double seconds, bool pad = true);
    // How far the steering wheel in the car turns each way at full steering while the hands hold a wheel (and as it
    // returns once they let go), degrees; 0 (the default): the car's STEER_LOCK. The headset sets the motion wheel's
    // range, so the wheel in the car turns as the hands do. The stick and keys turn it by the car's STEER_LOCK.
    void set_wheel_lock(float degrees) { wheel_lock_ = degrees; }
    // ABS and traction control as the player chose them (the pause screen's Assists): from the next step.
    void set_aids(const sim::Aids& aids) {
        if (sim_) sim_->set_aids(aids);
    }
    // The car's own steering lock (STEER_LOCK): degrees each way; 0 without a car.
    float steer_lock() const;
    // The car's steering wheel (STEER_HR, else STEER_LR) at rest, in the car (car_placement's space): its rim's middle, its
    // column pointing ahead, and the rim's radius (m). None without one.
    struct SteeringWheel {
        gt3r::render::Vec3 centre, axis;
        float radius = 0;
    };
    std::optional<SteeringWheel> steering_wheel() const;
    // The other cars' physics since the last take, a frame: all its threads' time, and what the frame waited for it, ms.
    struct FieldTimes {
        double work = 0, waited = 0;
        int frames = 0;
    };
    FieldTimes take_field_times();
    size_t field_size() const { return field_ ? field_->size() : 0; }
    // The car at rest on its place again.
    void reset();
    // How many times reset() has put the car back: each a cut in what the driver's eyes see.
    int resets() const { return resets_; }

    // The car's sounds (sound/car_sound.h) on the system's playback device; false when the car has none or there is
    // no device. Then each frame, after advance(): heard from `listener`, the interior sounds when `inside`.
    bool start_sound();
    // The sounds into the mixer only, read by mix_sound() (for writing them to a file); update_sound() then given each
    // frame's time.
    bool start_sound_offline();
    void update_sound(const sound::Listener& listener, bool inside, double dt = -1); // dt < 0: the real time since the last
    void mix_sound(float* out, size_t frames); // interleaved stereo at 48 kHz
    std::string sound_report() const; // how many recordings each event started
    // The sound stopped and what was under way let ring out (at most 300 s: a car's longest recordings that play once
    // take over a minute): the voices still playing then, which nothing would ever stop (for checks of
    // start_sound_offline's; 0 as it should be).
    size_t sound_left_over();
    void trace_sound(std::FILE* f);   // sound::CarSound::trace
    sound::CarSound* car_sound() { return sound_.get(); } // null before start_sound()
    // How far along the AI line the car is, m (DriveOptions::follow and glide); negative without one.
    float along_line() const { return driver_ ? float(driver_->along()) : line_ ? along_ : -1.0f; }
    // Each physics step's front wheels (the road's feel) and the body's hits, kept from keep_wheel_steps(true) until taken (at most a
    // second's: the oldest let go).
    void keep_wheel_steps(bool on) { keep_steps_ = on, wheel_steps_.clear(), feel_hit_ = {}; }
    double throttle() const { return throttle_; } // the player's throttle, the last advance's (0..1)
    bool keeping_wheel_steps() const { return keep_steps_; }
    std::vector<feel::WheelStep> take_wheel_steps() { return std::exchange(wheel_steps_, {}); }
    // The body's strongest hit since the last take (sim::CarState::impact: its approach speed, m/s; 0 none), and
    // where, across the body: -1 at its right side .. 1 at its left. Kept while the wheel steps are.
    struct Hit {
        double speed = 0;
        float side = 0;
    };
    Hit take_hit() { return std::exchange(feel_hit_, {}); }
    // A world point's place across the body: -1 at its right side .. 1 at its left (its half width out, clamped).
    float side_of(const sim::V3& point) const;
    void pause_sound(bool paused); // nothing heard until it is called again with false
    void stop_sound(); // the device closed (before SDL's audio goes); start_sound() opens it again

    // Each frame, before items() is drawn: the other cars at their detail level for eyes at `eyes`; a streamed track's
    // cells loaded and let go for them and the cars (take_world_change() then has where).
    void look_from(const gt3r::render::Vec3& eyes, float lod_scale = 1); // (render::Views::lod_scale)
    // For a log: the traffic's and a race's cars shown at each detail level (OtherCars::shown_by_level); "" with none.
    std::string cars_shown() const;
    // A streamed track: until the ground under the car is in (a run faster than its time, which would outrun the stream).
    void wait_for_ground();
    // A streamed track's cells wanted from these eyes all read and drawn before going on (a sweep's views, to count
    // what is drawn from each).
    void settle_at(const gt3r::render::Vec3& eyes, float lod_scale);
    // How many pixels high the view is (its vertical FOV over them: a pixel's angle, for a streamed track's levels).
    void set_view_height(int pixels) { view_height_ = pixels; }
    void set_view_ahead(const gt3r::render::Vec3& ahead) { view_ahead_ = ahead; } // the way the head looks, for the exposure's meter
    // Where the track's drawn meshes changed since the last take (a box in the world): the renderer's track shadows there
    // are drawn again (render::ForwardRenderer::world_changed).
    bool take_world_change(gt3r::render::Vec3& lo, gt3r::render::Vec3& hi);
    const TrackStream* stream() const { return stream_.get(); }
    const std::vector<render::ForwardRenderer::Item>& items() const { return items_; }
    // Each frame, with the renderer, before items() is drawn: the rain's shelter drawn straight down where its grid was
    // last begun (render::ForwardRenderer::request_cover), and once drawn each cell the higher of that and the track's
    // collision there (a tunnel's ceiling with no collision: SRP's; docs/RAIN.md "Shelter").
    void draw_cover(render::ForwardRenderer& fr);
    const render::Lighting& lighting() const { return fade_ > 0 || opening_ > 0 ? faded_ : light_; }
    // The clouds' (ForwardRenderer::update_clouds): without the fades below where the fog hides them.
    const render::Lighting& clouds_lighting() const { return fade_sky_gaps() ? faded_ : light_; }
    // The drive coming into view and going out of it, each frame (0: neither), in lighting() and the sound. `opening`, 1 to
    // 0: a fog about the eyes, its face going out from them until all is clear, of `color` (display space) for its share
    // `tint`, 1 to 0, and the weather's fog's for the rest. `closing`, 0 to
    // 1: to black as a race's end does (race_fade), its fog closing in.
    void set_fades(float opening, const gt3r::render::Vec3& color, float tint, float closing);
    // Going to black, the sky in the fog's own color, so that the two go as one (the default); off: the sky darkens sooner, gaps of it dark
    // between what the fog has taken.
    void set_fade_sky(bool on) { fade_sky_ = on; }
    void set_record_races(bool on) { record_races_ = on; } // (the race under way: to here)
    float fade() const { return fade_; } // to black, 0..1: a race's end or `closing`
    // The time of day (hours since midnight, 0 <= h < 24) and the clock's pace (the day's seconds a second), as
    // DriveOptions::hours and time_speed began them: the light follows (light::day_light).
    double hours() const { return hours_; }
    void set_hours(double hours);
    double time_speed() const { return time_speed_; }
    void set_time_speed(double speed) { time_speed_ = std::max(speed, 0.0); }
    // The cars' lights on (lights.ini's [LIGHT_n], and its brake lamps' OFF_COLOR): the sun low or down.
    bool lights_on() const { return lights_on_; }
    // The player's lights: with the others' until the driver switches them (switch_headlamps), then as switched for the
    // rest of the drive.
    bool own_lights_on() const { return own_lights_.value_or(lights_on_); }
    // The driver's switch (the pad's Y, L): off, on (low beams), high beams, off again (light::next). It sets the
    // look's headlamps (on or high) and the player's lights; returns what it shows now.
    light::Look::Headlamps switch_headlamps();
    const light::Look& look() const { return look_; }
    double lights_ms() const { return lights_ms_; } // look_from()'s listing of the lights (the track's, the cars')
    void set_look(const light::Look& look);
    const light::Exposure& exposure() const { return exposure_; }
    float night() const { return night_; } // the night's share of the light, 0 (day) .. 1
    bool exposure_by_eyes() const { return metered_eyes_; } // its light met in the eyes' picture, not the reflection map
    const light::LightLevels& light_levels() const { return light_levels_; }
    void set_light_levels(const light::LightLevels& l) { light_levels_ = l, relight(); }
    bool has_csp_config() const { return csp_ != nullptr; }
    const render::Clouds& clouds() const { return clouds_; } // the weather's (none without one)
    const render::CloudSky& cloud_sky() const { return cloud_sky_; } // the procedural clouds' (render/clouds.h)
    // The rain as it is now (light/rain.h; none while light::Look::rain is off).
    const light::RainState& rain() const { return rain_; }
    // The rain set by hand from now on (as DriveOptions::rain's forced: this state now, the clouds made heavy enough to
    // hold it), or none: the weather's again.
    void force_rain(const std::optional<light::RainState>& state);
    bool rain_forced() const { return rain_forced_; }
    // The wind near the ground (sim/wind.h; km/h, its mean): the Enhanced weather's, none in the game's (has_wind false).
    // Set from now on: the cars' wings meet it, the clouds drift sim::kWindAloft times as fast, its way unchanged.
    bool has_wind() const { return has_wind_; }
    float wind() const { return float(sim::kmh_of(wind_.speed)); }
    void set_wind(float kmh);
    // The thunderstorm (light/storm.h): the Enhanced weather's, 0 none to 1; set from now on (strikes only while it rains).
    float storm() const { return storm_.strength(); }
    void set_storm(float strength) {
        if (has_wind_) storm_.set_strength(strength);
    }
    // The Enhanced weather (light/made_weather.h; has_wind with it, the game's weathers have neither), its settings as the
    // pause screen's Weather tab has them, each set from now on:
    // - its rain (light::RainState::intensity, 0 none): the clouds' rain, which the rain eases to over half a minute and
    //   the road wets and dries by as the rain always does (light::step_rain; nothing jumps), the sky overcast while it
    //   rains (light::cover_with_rain); rain on in the look if it was off;
    // - its cover, 0 none to 1 overcast, held overcast while it rains: the weather's colours and the procedural clouds
    //   made again at it (the cloud cache draws them again);
    // - its fog, km to see through (light::set_fog).
    // The cover and rain replace any set by hand (--cloud-cover, --cloud-rain).
    bool has_made_weather() const { return made_from_.has_value(); }
    float made_rain() const { return made_rain_; }
    float made_cover() const { return made_cover_; }
    float fog_km() const;
    void set_made_rain(float intensity);
    void set_made_cover(float cover);
    void set_fog_km(float km);
    // The game's weather by name (DriveOptions::weather) when the drive has it and not the Enhanced one: its folder's
    // name and the one its weather.ini gives (as the launcher shows it); both empty otherwise.
    const std::string& named_weather() const { return named_weather_; }
    const std::string& named_weather_name() const { return named_weather_name_; }
    // Traffic (docs/TRAFFIC.md), when the drive has it: its lanes, the cars it is drawn as (their folders, each once), and
    // how dense it is ("off", "light", "normal", "heavy"; traffic::density_spacing), changed from now on: more cars put on
    // out of sight, or the farthest out of sight taken away (traffic::Params), never more than the slots made at the
    // start for the density it began at (as many as that wants at most anywhere).
    bool has_traffic() const { return traffic_ != nullptr; }
    const TrafficLanes* traffic_lanes() const { return traffic_ ? traffic_lanes_.get() : nullptr; }
    const std::vector<std::string>& traffic_kinds() const { return traffic_kind_folders_; }
    const std::string& traffic_density() const { return traffic_density_; }
    void set_traffic_density(const std::string& density);
    // Lightning's light on the sky and the scene now (Lighting::Sky::flash), for checks.
    float flash() const { return flash_; }
    bool rain_sound() const { return rain_options_.sound; }
    void set_rain_sound(bool on) { rain_options_.sound = on; }
    bool wiper_sound() const { return rain_options_.wiper_sound; }
    void set_wiper_sound(bool on) { rain_options_.wiper_sound = on; }
    // The rain's shelter also from what is drawn (draw_cover); switched, the grid is cast again.
    bool drawn_shelter() const { return rain_options_.drawn_shelter; }
    void set_drawn_shelter(bool on) { rain_options_.drawn_shelter = on, rain_drops_.cell = 0, cover_row_ = -1, cover_dry_ = false, cover_drawn_.clear(); }
    light::RainOptions::Wipers wipers() const { return rain_options_.wipers; }
    void set_wipers(light::RainOptions::Wipers w) { rain_options_.wipers = w; }
    // The splashes (render::SplashTuning; render::splash_layout's reach, metres), set by hand from the next frame.
    const render::SplashTuning& splash_tuning() const { return rain_options_.splash; }
    void set_splash_tuning(const render::SplashTuning& t) { rain_options_.splash = t; }
    // The stick's steering assist (by hand: the headset's debug panel; from the next frame, its state kept).
    const sim::PadSteeringOptions& pad_steering() const { return pad_steering_.options(); }
    void set_pad_steering(const sim::PadSteeringOptions& o) { pad_steering_.set_options(o); }
    // The player's Stick Steering Assist changed (percent): from the next frame.
    void set_stick_assist(int percent) {
        pad_steering_.set_options(sim::PadSteeringOptions::from_strength(percent / 100.0, pad_steering_.options()));
    }
    // OtherCarsOptions::full_grid, as it drives.
    float full_grid() const { return full_grid_; }
    void set_full_grid(float scale) { full_grid_ = scale; }
    float splash_reach() const { return rain_options_.splash_reach; }
    void set_splash_reach(float metres) { rain_options_.splash_reach = metres; }
    bool has_car() const { return car_ != nullptr; }
    // The player's car's steering torque levels (DriveOptions::torque_levels; empty: not asked for, or no physics).
    const feel::TorqueLevels& torque_levels() const { return torque_levels_; }
    sim::CarSim* physics() { return sim_.get(); }
    const sim::CarSim* physics() const { return sim_.get(); }
    const sim::Ground* ground() const { return road(); }

    gt3r::render::Mat4 car_placement() const { return car_at_; } // the car model's, in the world
    // The driver's eyes in the world: x to the car's left, y up, z ahead.
    gt3r::render::Mat4 eyes() const { return car_at_ * gt3r::render::translate(eyes_); }
    float onboard_pitch() const { return onboard_pitch_; } // radians, + up: the in-car view's on a screen
    // The car's mirrors' view (render::ForwardRenderer::draw_mirror): from the driver's eyes, looking back; its field
    // and reach the game's (system/cfg/assetto_corsa.ini [MIRRORS] FOV, FAR_PLANE; else 10 degrees and 400 m).
    render::Mirror mirror() const {
        render::Mirror m = mirror_;
        m.from = eyes();
        return m;
    }
    gt3r::render::Vec3 car_position() const;
    gt3r::render::Vec3 car_heading() const; // its forward direction, level
    // "  52.3 km/h  gear 3  4120 rpm  clutch 1.00"
    std::string status_line() const;
    // The lap's timing over the layout's timing lines (hud::LapTimer); null on a layout without them.
    const hud::LapState* lap() const { return timer_ ? &timer_->state() : nullptr; }
    const hud::LapTimer* timer() const { return free_roam_ ? nullptr : timer_.get(); }
    // A race (DriveOptions::race_laps): its results as they stand. Past the flag the player drives on; kFadeAfter s
    // later the view fades to black over kFadeTime (race_fade, 0..1, done in lighting() and the sound), and the race
    // is over: the drive is left for its results (race_final, the others still racing finished at their pace).
    static constexpr double kFadeAfter = 5, kFadeTime = 1;
    bool racing() const { return race_ != nullptr; }
    float race_fade() const;
    bool race_over() const;
    // Online (docs/MULTIPLAYER.md): whether this drive is; whether we host it; started from the launcher's lobby and over
    // (the host ended it, or is gone): to be left, back to the lobby (docs/LAUNCHER.md "Online").
    bool online() const { return net_ && !net_ended_; }
    bool online_host() const { return net_ && net_->host(); }
    bool back_to_lobby() const { return net_ended_ && net_back_; }
    // A guest's conditions are the host's (docs/MULTIPLAYER.md "Conditions"): once its record has come, the weather, the
    // time and the traffic's density are set by it alone.
    bool conditions_shared() const { return conditions_shared_; }
    // The players for the pause's Players tab: we first, then the host, then the rest; their car's name (`stand_in`: ours
    // drawn for it), the link's round trip when we know it (-1 not).
    struct OnlinePlayer {
        std::string name, car;
        bool you = false, host = false, stand_in = false;
        int ping_ms = -1;
    };
    std::vector<OnlinePlayer> online_players() const;
    std::string lobby_code() const; // "" without a lobby
    race::Result race_result() const;
    race::Result race_final() const;
    // The car on its place and a new session's laps (hud::LapTimer::new_session).
    void new_session();
    const hud::SessionValues& session() const { return session_; }
    // "lap 2  1:12.348  -0.214  best 1:41.902" (an invalid lap's time marked "x", the out lap's "out lap"); empty
    // without timing lines.
    std::string lap_line() const;
    // The HUD API's values now (hud::Snapshot): the session, the lap's timing, the car and the driver's inputs. The
    // units are the defaults.
    hud::Snapshot hud_values() const;
    size_t texture_bytes() const { return texture_bytes_; }

    struct Loaded;
    struct CarPart;

private:
    Drive() = default;
    float full_grid_ = 1;
    void place_parts();
    void place_field();
    double gauge_value(const std::string& input) const;
    // The cabin's water temperature gauge: the physics has no temperatures, so it reads a warm engine's.
    static constexpr double kWaterC = 90;
    // The brake pedal's travel from which the brake lamps are lit (not measured in AC: the least press that is meant).
    static constexpr double kBrakeLit = 0.02;
    // The sun's height (degrees) below which the cars' lights are on (after 18:00: AC's day has them off).
    static constexpr float kLightsOn = 3;

    std::vector<std::unique_ptr<Loaded>> track_;
    std::unique_ptr<Loaded> car_;
    std::unique_ptr<OtherCars> others_; // a race's; null without
    // Traffic (docs/TRAFFIC.md): its lanes, the cars on them, and the models they are drawn as, a slot each car drawn at
    // once (the traffic car's id in each, 0 none) and each slot's wheels' turn.
    std::unique_ptr<TrafficLanes> traffic_lanes_;
    std::unique_ptr<traffic::Traffic> traffic_;
    std::unique_ptr<OtherCars> traffic_cars_;
    std::vector<uint32_t> traffic_slot_;
    std::vector<float> traffic_turn_;
    unsigned traffic_seed_ = 0; // its choices' (--traffic-seed): the looks' ties broken by it too
    std::vector<size_t> traffic_kind_; // each slot's kind (its car), numbered
    std::vector<std::string> traffic_kind_folders_; // the kinds' folders
    std::string traffic_density_ = "normal";
    std::string named_weather_, named_weather_name_;
    bool traffic_drawn_ = false; // its models uploaded
    void place_traffic(double seconds);
    // The player's car against the traffic's, each physics step: each traffic car near it a body of its kind's physics stood
    // where the traffic has it (`since`: s into this frame's step of the traffic), the touch solved as the race's cars'
    // are, the body's speed after it given back to the traffic (traffic_->bump()).
    std::vector<std::unique_ptr<sim::CarSim>> traffic_bodies_;
    std::vector<long> traffic_touched_; // each slot's last touching physics step (a touch again after a while is a hit)
    // A slot whose car was hit loose (kLoose in traffic_slot_): out of the traffic, its body moved by its own physics from
    // then (the physics step it was let go at), a wreck the traffic goes round, cleared 300 m from the player.
    static constexpr uint32_t kLoose = ~uint32_t(0);
    std::vector<long> traffic_loose_at_;
    // Driving together (docs/MULTIPLAYER.md "Traffic"): a slot showing another player's wreck (kTheirWreck), its body set
    // each step from what they send (as a player's car); each wreck slot's car id (ours and theirs, for the others).
    static constexpr uint32_t kTheirWreck = ~uint32_t(0) - 1;
    static bool wreck(uint32_t slot) { return slot == kLoose || slot == kTheirWreck; }
    std::vector<uint32_t> traffic_wreck_id_;
    std::vector<net::RemoteCar> traffic_wreck_remote_;
    std::vector<double> traffic_wreck_heard_; // theirs: session ms when last sent
    // `ms`: the step's session time (their wrecks' place then).
    void step_loose_traffic(double ms);
    // Ours told the others twice a second and at once on news (a tenth of a second at most), our cars given to nearer
    // players and taken away, our wrecks 15 times a second; theirs heard into the traffic. False: the host's lanes are
    // not ours (or a guest without traffic): ours alone, nothing told.
    bool traffic_shared_ = true;
    double traffic_tell_wait_ = 0, traffic_news_wait_ = 0, traffic_wreck_wait_ = 0;
    void tell_traffic(double seconds);
    void hear_traffic_message(int from, gt3r::ByteSpan body);
    void send_traffic(const gt3r::Bytes& body, bool reliable);
    // A free slot for car `id` in its look (driving together: the look by its number, the same on every machine);
    // traffic_slot_.size() when none is free.
    size_t slot_for(uint32_t id);
    // The car's physics gone wild (not a number, or flung): put back where it last was on its wheels (keep_sane(), each
    // physics step). A wreck gone wild is cleared.
    static bool sane(const sim::CarState& s);
    void keep_sane();
    sim::V3 good_place_, good_forward_;
    bool have_good_place_ = false;
    long physics_steps_ = 0;
    void touch_traffic(double since);
    // Multiplayer (docs/MULTIPLAYER.md): the session, and the other players' cars, each as the newest state its machine
    // sent says it is now (net::RemoteCar), drawn by its own OtherCars and touched by ours through `body`, a car set to
    // that state each step. Each car read on a thread of its own when its player is known (at the start, or joining while
    // we drive), drawn once read and its first state has come: the frames never wait for it.
    struct Remote {
        int id = 0;
        std::string name;
        std::string car, car_name; // its folder's name, and its name (ours when we lack it: the folder's)
        bool stand_in = false;     // we lack its car: ours drawn in its place
        struct Arrival {
            std::unique_ptr<OtherCars> cars;
            std::unique_ptr<sound::CarSound> sound;
        };
        std::future<Arrival> coming;     // its car, while it is read
        std::unique_ptr<OtherCars> cars; // its car alone (null until read, and when it can't be)
        bool uploaded = false;           // on the GPU
        net::RemoteCar remote;
        std::unique_ptr<sim::CarSim> body;
        bool shown = false;
        long touched = -100000; // the physics step it last touched ours
        std::unique_ptr<sound::CarSound> sound;
        bool heard = false;
    };
    std::unique_ptr<net::Session> net_;
    std::vector<Remote> remotes_;
    std::string net_car_, net_skin_;  // our car's folder and skin: the others' cars are looked for beside it
    OtherCarsOptions net_cars_;
    // A player known: its car read on a thread (ours standing in when we lack it). arrive_players(): those read, placed,
    // given a body, onto the GPU when it is there.
    void add_player(const net::Player& p);
    void arrive_players();
    double net_send_wait_ = 0, net_report_wait_ = 2; // s to our next state sent, and to the next printed report
    sim::Controls net_controls_;                      // the last step's, sent with the state
    bool net_ended_ = false;                          // the host left: driving on alone (or back to the lobby)
    bool net_back_ = false;                           // from the launcher's lobby: back to it once over
    // The host's conditions (net/conditions_wire.h): the host's sent when they change, to each newcomer, every 10 s; a
    // guest's taken from them.
    bool conditions_shared_ = false;
    double conditions_wait_ = 0;
    std::optional<net::conditions_wire::Conditions> conditions_told_;
    net::conditions_wire::Conditions conditions_now() const;
    void share_conditions(double seconds);
    void take_conditions(const net::conditions_wire::Conditions& c);
    // Each physics step: the others' bodies where they are at session time `ms`, and touched by ours.
    void touch_players(double ms);
    // Each frame: the states that came and ours sent, the cars drawn where they are now.
    void step_players(double seconds);
    void hear_players(const sound::Listener& listener, double dt);
    std::unique_ptr<sim::TrackCollision> ground_;
    // The track's CSP config, read whether or not look_ uses it (before the stream, whose loads mark meshes by it).
    std::unique_ptr<light::CspTrack> csp_;
    std::unique_ptr<TrackStream> stream_; // a streamed track's (before the physics that stands on its ground)
    int cell_levels_ = -1, view_height_ = 0; // (DriveOptions::cell_levels, set_view_height)
    float stream_pixel(float lod_scale) const; // a pixel's angle for the stream (0: no levels)
    const sim::Ground* road() const { return stream_ ? static_cast<const sim::Ground*>(&stream_->ground()) : ground_.get(); }
    gt3r::render::GpuContext* gpu_ = nullptr; // from upload() to release_gpu()
    bool world_changed_ = false;
    gt3r::render::Vec3 change_lo_, change_hi_;
    std::unique_ptr<sim::CarSim> sim_;
    std::vector<std::unique_ptr<gt3r::render::GpuModel>> gpu_models_;
    std::vector<render::ForwardRenderer::Item> items_;
    size_t car_item_ = 0;
    render::Lighting light_;
    std::optional<ac::Weather> weather_; // the drive's (none: a plain sky)
    light::SkyPath sun_path_; // the game's, or the sun from the track's place (the Enhanced weather)
    double hours_ = 10, time_speed_ = 0;
    bool lights_on_ = false;
    std::optional<bool> own_lights_; // the player's lights as the driver switched them (none: with lights_on_)
    double lights_ms_ = 0;
    struct Floor {
        float y = -1e30f; // none found: its range down
        bool found = false;
        uint32_t tried = 0; // the frame it was last cast
    };
    std::unordered_map<uint64_t, Floor> floors_; // the ground under each lamp (look_from), by where it stands
    uint32_t floor_frame_ = 0;
    light::Look look_;
    std::vector<std::pair<float, std::string>> changes_; // DriveOptions::changes, those to come
    double changes_clock_ = 0;
    void make_changes(double seconds);
    light::LightLevels light_levels_;
    // The eyes' exposure (Look::exposure, night_exposure): how much each counts (0: off, or not its time), the light it meets.
    void expose();
    void meter_light(render::ForwardRenderer& fr);
    float exposure_by_day_ = 0, exposure_by_night_ = 0, night_ = 0; // (the night's share of the light)
    light::Exposure exposure_;
    std::vector<gt3r::render::Vec3> meter_texels_;
    int meter_frames_ = 0;
    bool metered_eyes_ = false; // the last met in the eyes' picture
    gt3r::render::Vec3 view_ahead_{0, 0, 0}; // (set_view_ahead; zero: not said)
    bool exposure_said_ = false;
    bool moonlit_ = false; // light_'s sun is the moon (light::day_light: from 2 degrees down)
    double csp_clock_ = 0;
    std::vector<render::Light> lights_; // this frame's, besides the sun (look_from)
    void relight();                    // light_ from the weather and the clock
    void update_csp(double seconds);   // the CSP config's conditions `seconds` on, and light_'s use of them
    render::Clouds clouds_;
    // The procedural clouds (light::Look::Clouds::Procedural): the weather's, their noise (made when first wanted),
    // how they are drawn, and how much of the sun they let through to the car (cloud_shade_; the sun's strength and
    // highlight before it, as relight leaves them).
    render::CloudSky cloud_sky_;
    render::CloudTextures cloud_textures_;
    light::CloudOptions cloud_options_;
    render::CloudShadows cloud_shadows_; // the clouds' shadows over the track (look_.cloud_shade)
    float cloud_shade_ = 1, sun_unshaded_ = 1, highlight_unshaded_ = 1;
    float road_open_ = 1; // how much of the road about the car is under the sky (light::open_road), eased: the cabins' bounce
    void shade_sun(); // light_'s sun by cloud_shade_, and its light by the rain (from clear_light_, as relight leaves it)
    render::Lighting clear_light_;
    // The rain (light/rain.h): its state, how the drive has it, the clouds' weather without it forced (with the knobs
    // set by hand), and the wetness and water the car's physics was last given.
    light::RainState rain_;
    light::RainOptions rain_options_;
    render::CloudWeather weather_clouds_;
    bool rain_forced_ = false;
    // The Enhanced weather's makings (has_made_weather): the install's clear and overcast weathers, the cover without
    // rain, the clouds' rain, the fog; and weather_, the clouds' weather and the light made again from them.
    struct MadeFrom {
        ac::Weather clear, overcast;
    };
    std::optional<MadeFrom> made_from_;
    float made_cover_ = 0, made_rain_ = 0;
    std::optional<float> fog_km_;
    void remake_weather();
    // The wind (sim/wind.h): the Enhanced weather's (has_wind_), still air in the game's; the air it gives now.
    sim::Wind wind_;
    bool has_wind_ = false;
    sim::V3 air_;
    void blow(); // air_ at the physics' clock, given to every car
    // The thunderstorm (light/storm.h): its strikes, those still flashing (1.5 s) and those whose thunder is still to be
    // heard; the bolt seen now (the nearest strike's to the ground within light::kBoltReach) and its shape from the
    // car's eyes; lightning's light on the sky and scene now.
    light::Storm storm_;
    std::optional<std::array<float, 4>> storm_strike_;
    double bolt_held_until_ = -1;
    bool storm_rolled_ = false;  // its minute before met (update_storm) since it last began
    double storm_started_ = 0;   // its clock then
    std::vector<light::Strike> flashing_, thunder_due_;
    std::optional<light::Strike> bolt_;
    render::BoltLook bolt_look_; // its shape (light/bolt.h) as ways from the eyes, and its light now
    float flash_ = 0;
    gt3r::render::Vec3 flash_dir_{0, 1, 0};
    void update_storm(double seconds);
    float wet_given_[2] = {0, 0};
    void update_rain(double seconds);
    // The falling drops as drawn (render/rain_drops.h): how far they have fallen in all, where the eyes were last; the
    // cover grid being cast a few rows a frame (its next heights, its corner, the row next: -1 none).
    render::RainDrops rain_drops_;
    double rain_fallen_[3] = {0, 0, 0};
    gt3r::render::Vec3 rain_eyes_{};
    bool rain_eyes_known_ = false;
    float cover_next_[render::RainDrops::kCover * render::RainDrops::kCover] = {};
    float cover_next_x_ = 0, cover_next_z_ = 0;
    int cover_row_ = -1;
    bool cover_dry_ = false; // the cover as drawn alone, for the cabins' light while it does not rain
    void cast_rain_cover(const gt3r::render::Vec3& eyes);
    // The cover drawn (draw_cover): wanted where the grid was begun (its corner, the heights between), and what came back.
    bool cover_draw_wanted_ = false;
    float cover_draw_x_ = 0, cover_draw_z_ = 0, cover_draw_y_ = 0;
    std::vector<float> cover_drawn_;
    float cover_drawn_x_ = 0, cover_drawn_z_ = 0;
    void merge_cover(); // the drawn cover into RainDrops::heights, where they are the same grid
    // Where the drops land (render::RainDrops splashes): each ring's ground grid being cast a few rows a frame (as the
    // cover's), and the splashes' clock.
    float ground_next_[render::RainDrops::kGrounds][render::RainDrops::kGround * render::RainDrops::kGround][4] = {};
    float ground_next_x_[render::RainDrops::kGrounds] = {}, ground_next_z_[render::RainDrops::kGrounds] = {};
    int ground_row_[render::RainDrops::kGrounds] = {-1, -1, -1};
    double splash_clock_ = 0;
    double landing_clock_ = 0; // the rain landing on the road (Lighting::Landing), seconds
    void cast_splash_ground(const gt3r::render::Vec3& eyes);
    // The rain on the windscreen (render/windscreen.h): the player's car's glass found from the driver's eyes at load
    // (none: an open car), the wiped grid's cells each of the wipers' frames cover (none: a car without wipers), where
    // the wipers are in their cycle (0..1) and how long they wait before the next (intermittent), and what is drawn.
    std::optional<render::WindscreenGlass> glass_;
    std::vector<std::vector<int>> wiper_cells_;
    double wiper_phase_ = 0;
    float wiper_wait_ = 0;
    // For their sound (sound/wiper_sound.h): how they move through their cycle (none: no wipers), and what they did since
    // the sound last heard them (its strokes counted until then).
    render::WiperStroke wiper_stroke_;
    sound::WiperHeard wiper_heard_;
    bool glass_started_ = false;
    float drift_[2] = {0, 0};      // the drops' speed across and up the glass, m/s, smoothed
    sim::V3 drift_velocity_was_{}; // the car's velocity last frame (its turn's force on them)
    float drift_push_ = 0;         // that force across the car, eased (m/s^2)
    render::Windscreen windscreen_;
    void fit_windscreen();
    void update_windscreen(double seconds);
    // The car's other glass (render::find_cabin_glass: side, rear and quarter windows), found with the windscreen;
    // whether the eyes were under a roof this frame (no drops given); its drops' motion each kind, smoothed, and the
    // car's velocity last frame (the forces on them).
    std::vector<int> cabin_glass_;
    bool glass_sheltered_ = false, cabin_started_ = false;
    float cabin_drift_[render::Windscreen::kKinds][2] = {}, cabin_cling_[render::Windscreen::kKinds] = {};
    sim::V3 cabin_velocity_was_{};
    gt3r::render::Vec3 cabin_accel_{}; // the car's acceleration in its frame, eased
    void update_cabin_glass(double seconds);
    // The drops' past on each glass (0 the windscreen, 1 + each kind of the other glass; render::GlassPast): where each
    // layer's slots have gone in all and how long the glass has dried, so drops run off its edges and dry away once
    // the rain stops; the windscreen's cells the wipers sweep (Auto: a last wipe after the rain); the windscreen's
    // clinging drops' speed, smoothed.
    render::GlassPast glass_past_[render::Windscreen::kGlasses];
    render::GlassPast::State glass_now_[render::Windscreen::kGlasses];
    std::vector<int> swept_cells_;
    float screen_cling_ = 0;
    void update_glass_past(double seconds);
    // The car as the rain is heard on it from inside (its roof, its glass panels and where they face; sound/rain_sound.h),
    // its own glass found with the windscreen, else a typical car's about the eyes.
    sound::RainCabin rain_cabin_ = sound::typical_cabin({0, 1.1f, -0.4f});
    float windscreen_wet() const; // the share of the windscreen holding drops (sound::RainHeard::windscreen_wet)
    // The spray thrown up by the cars ahead on a wet road, as thick as it is at the eyes now (0..1; light::spray_fog),
    // and where each car was the frame before (the race's, the traffic's), for their speeds.
    float spray_ = 0;
    std::vector<gt3r::render::Vec3> spray_was_[2];
    void update_spray(double seconds);
    gt3r::render::Mat4 car_at_;
    gt3r::render::Vec3 start_pos_, start_fwd_; // the place
    // Online, the track's places a car starts at (its pit boxes, grid spots, hot lap starts: the start's kind first) and
    // whether ours has been looked at for the other players: one of theirs where we start, ours moved to a free one
    // (clear_start()).
    struct StartPlace {
        gt3r::render::Vec3 position, forward;
        std::string name;
    };
    std::vector<StartPlace> start_places_;
    bool start_cleared_ = false;
    void clear_start();
    gt3r::render::Vec3 eyes_{0, 1.1f, -0.4f};
    float onboard_pitch_ = 0;
    render::Mirror mirror_;
    double sim_time_ = 0, steer_input_ = 0, throttle_ = 0, brake_ = 0;
    bool horn_ = false, held_ = false; // held: the last advance() was a wheel's
    float wheel_lock_ = 0;
    double fuel_l_ = 0, max_rpm_ = 0; // the tank (car.ini [FUEL] FUEL: none is used), the highest rpm since the start
    sim::PadSteering pad_steering_;
    size_t texture_bytes_ = 0;
    std::optional<ac::AiLine> line_; // DriveOptions::glide: the line, the speed (m/s) and how far along it the car is
    float glide_ = 0, along_ = 0;
    int resets_ = 0;
    double glide_time_ = 0; // the time the car has glided, s (the timer's clock while it does)
    // DriveOptions::follow: the line, what the car can do, its speeds round the line, and who drives it.
    std::optional<sim::RacingLine> racing_line_;
    unsigned race_seed_ = 1;             // another at each start
    std::unique_ptr<race::Race> race_;   // with DriveOptions::race_laps: car 0 the player, then the field's
    std::vector<std::string> race_names_; // each car's name, the same way
    double race_start_ = 0;               // the start line along the racing line, m
    std::vector<double> race_along_;      // each car's place round the lap from the start line, m
    double player_along_ = -1;            // the player's place along the line, m
    bool race_went_ = false;              // the field was let go
    int race_place_ = 0, race_change_ = 0; // the player's place, and places gained lately
    double race_change_until_ = 0;        // s of race time until the change is forgotten
    int race_beside_ = 0;                 // a car beside the player: -1 its left, 1 its right
    float fade_ = 0;                      // to black, as last applied: race_fade() or closing_
    float opening_ = 0, closing_ = 0;     // set_fades'
    gt3r::render::Vec3 opening_color_{};
    float opening_tint_ = 0; // how much of it
    bool fade_sky_ = true;
    static constexpr size_t kRacesKept = 10;
    std::string races_; // DriveOptions::races
    bool record_races_ = true;
    std::string race_car_, race_track_; // their folders' names
    double race_strength_ = 1;
    std::vector<std::string> field_ids_;                // each field car's folder's name
    std::unique_ptr<race::Recording> recording_;        // the race under way, from its start on
    std::string recording_name_;
    double recording_next_ = 0;                         // the race's time at its next sample, s
    size_t recording_kept_ = 0;                         // samples in the file written last
    bool recording_told_ = false;                       // written as the player finished
    std::future<bool> recording_writing_;
    void record_race();    // a sample, when one is due
    void keep_race(bool wait); // the file written, if there is more than it has; `wait`: before anything else (leaving)
    bool fade_sky_gaps() const { return fade_ > 0 && opening_ <= 0 && !fade_sky_; }
    void apply_fades();
    bool race_told_ = false;              // the player's finish logged
    render::Lighting faded_;              // light_ going to black by fade_, or in opening_'s fog
    void step_race(double seconds);
    bool held() const;                    // all stand on their brakes: before the start
    // Racing together (docs/MULTIPLAYER.md "Races"): the AI cars the host's (field_), named to the guests and sent to them
    // as players' cars are (shown there as remotes, ids kAiId + their number); the start said by the host on the session
    // clock once every player's car is on the grid; each car's finish said by its owner.
    static constexpr int kAiId = 1000;
    struct RaceCar {
        int field = -1;    // the field's car, or
        int remote = -1;   // a remote's (a player's id, or kAiId + an AI car's number)
        double along = -1; // where it was on the line, m (-1: not yet seen)
        bool told = false; // its finish said to the others (ours to tell: the host's AI cars)
    };
    std::vector<RaceCar> race_cars_;          // the referee's after ours (car 0): the field's alone, apart from online
    bool net_race_ = false;                   // an online race: its referee (race_) made when the start is said
    double net_race_go_ = 0;                  // session ms: the referee's clock at 0
    double net_race_clock_ = 0;               // s the referee was stepped
    double net_race_wait_ = 0, net_race_send_ = 0; // the host's: s waited for the players' cars; s to the AI's next states
    bool race_me_told_ = false;               // our finish said
    int net_race_laps_ = 0;
    std::vector<net::race_wire::Ai> race_ai_; // the host's AI cars, as named to the others (each field car's)
    void step_net_race(double seconds);       // the host: the start said once all are here, the AI's states sent
    void begin_net_race(const net::race_wire::Start& s);
    void hear_race_message(int from, gt3r::ByteSpan body);
    bool race_ai_named_ = false;              // the host's: race_ai_ said to the others
    sim::V3 race_car_position(const RaceCar& c, bool& known) const;
    double race_done() const;                 // race time from which the fade counts (our finish; online, the others' too)
    std::unique_ptr<sim::Field> field_;  // the other cars moving; null: they stand
    std::vector<size_t> field_cars_;     // each one's number among others_
    FieldTimes field_times_;
    std::unique_ptr<sim::CarLimits> limits_;
    sim::Pace pace_;
    std::unique_ptr<sim::Driver> driver_;
    std::optional<ac::AiLine> timing_line_; // the layout's AI line, for the timer
    std::unique_ptr<hud::LapTimer> timer_;
    std::shared_ptr<const hud::TrackMap> map_; // the HUD's map of the layout (with an AI line)
    std::string best_file_; // where the best lap is kept (DriveOptions::laps); "" not
    double best_kept_ = 0;  // the time there, s (0: none)
    std::future<bool> best_writing_;
    void keep_best(); // the best lap written when it is new
    std::array<bool, 4> wheel_off_{}; // each wheel on a surface that is not valid track, as it last touched
    bool keep_steps_ = false;
    std::vector<feel::WheelStep> wheel_steps_;
    // The sim's hits, cleared each step: the strongest since update_sound (for the sound), and since take_hit.
    struct SoundHit {
        double speed = 0, angle = 0;
        sim::V3 point;
        bool car = false; // another car's
    } sound_hit_;
    Hit feel_hit_;
    std::string car_folder_, game_folder_;
    feel::TorqueLevels torque_levels_;
    hud::SessionValues session_; // the track's, the layout's and the car's names (their folders')
    bool free_roam_ = false;     // DriveOptions::free_roam
    std::chrono::steady_clock::time_point sound_clock_;
    bool sound_clock_set_ = false, sound_paused_ = false;
    // In this order: the voices stop before the device closes, the device before the mixer it reads goes.
    std::unique_ptr<sound::Mixer> mixer_;
    std::unique_ptr<sound::AudioOutput> output_;
    std::unique_ptr<sound::CarSound> sound_;
    // The rain's (made on a thread the first time it rains, its loops being synthesized), after the mixer it plays on.
    std::unique_ptr<sound::RainSound> rain_sound_;
    std::future<std::unique_ptr<sound::RainSound>> rain_sound_coming_;
    // The wipers' (made on a thread once the car has wipers), after the mixer.
    std::unique_ptr<sound::WiperSound> wiper_sound_;
    std::future<std::unique_ptr<sound::WiperSound>> wiper_sound_coming_;
    // The thunder's (made on a thread the first time a storm strikes), after the mixer.
    std::unique_ptr<sound::Thunder> thunder_;
    std::future<std::unique_ptr<sound::Thunder>> thunder_coming_;
    std::vector<std::unique_ptr<sound::CarSound>> field_sounds_; // the other cars' (null: none), after the mixer they play on
    std::vector<char> field_heard_;                              // each one heard at the last update_sound
    // The traffic's, a copy each slot of its kind's (null: none), each heard at the last update and its gear (hear_traffic()).
    std::vector<std::unique_ptr<sound::CarSound>> traffic_sounds_;
    std::vector<char> traffic_heard_;
    std::vector<int> traffic_gear_;
    void hear_traffic(const sound::Listener& listener, double dt);
    size_t heard_ = 4;                                           // DriveOptions::heard
};

} // namespace openac::app
