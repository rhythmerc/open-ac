#pragma once
// A car's sounds from its bank (`sfx/<car>.bank`, docs/formats/fmod_bank.md): its events played through a Mixer as
// the car drives, each from where its emitter sits on the car, heard from a listener (the driver's eyes, the
// headset's head, a camera). docs/SOUND.md.

#include "openac/formats/fmod/events.h"
#include "openac/sound/mixer.h"

#include "render/math3d.h"

#include <array>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <optional>
#include <string>
#include <vector>

namespace openac::sound {

struct Listener {
    gt3r::render::Vec3 position; // world
    gt3r::render::Vec3 right;    // unit: toward the listener's right ear
};

struct WheelSoundState {
    gt3r::render::Vec3 hub;   // world
    bool contact = false;
    double load_share = 0;    // its load over its share of the car's weight at rest
    double slip_ratio = 0;    // along its heading
    double slip_angle = 0;    // degrees
    double peak_angle = 8;    // degrees: its tire's slip angle of peak grip
    double rolling_kmh = 0;   // its rim's speed
    std::string surface;      // the sound of the surface under it ("grass": the track's surfaces.ini WAV), none empty
};

// The car each frame, in the world.
struct CarSoundState {
    double rpm = 0, throttle = 0, brake = 0;
    bool horn = false; // held
    double limiter_rpm = 0;    // 0: none
    int gear = 0;              // -1 reverse, 0 neutral, 1..
    double boost = 0;          // bar
    double speed_kmh = 0;      // over the ground
    // The wind's `air_pressure`: the game's wind alone on track matches 1.073 and up (no draft; docs/SOUND.md).
    double air_pressure = 1.1;
    double drivetrain_kmh = 0; // the driven wheels' rims
    gt3r::render::Vec3 velocity;                      // m/s
    gt3r::render::Vec3 center, front_axle, rear_axle; // the center of gravity, the axles' middles
    gt3r::render::Vec3 forward;                       // unit, the car's ahead
    std::array<WheelSoundState, 4> wheels;            // LF, RF, LR, RR
    double suspension_speed = 0; // m/s, the fastest of the wheels' travel
    // The body against the track: touching, where, how fast it slides (km/h); a new hit since the last update: its
    // approach (km/h, 0 none), the angle between the car's travel and what it hit (degrees), where.
    bool body_touching = false;
    gt3r::render::Vec3 body_point;
    double body_slide_kmh = 0;
    double impact_kmh = 0, impact_angle = 0;
    gt3r::render::Vec3 impact_point;
    // Another car against it: touching, where, how fast they slide along each other (km/h); and whether the hit was one.
    bool car_touching = false;
    gt3r::render::Vec3 car_point;
    double car_slide_kmh = 0;
    bool impact_by_car = false;
    bool inside = false; // the listener in the car: the interior events, else the exterior ones
};

// Of the .bank files in a car's sfx folder (a mod may carry others: copies, its sources'), the car's: the one named as
// its folder, else the first its GUIDs.txt names (a bank:/ line, the game's common and showroom aside), else the first by
// name. Names compared without case; empty: none.
std::string car_bank(const std::string& car_folder_name, std::vector<std::string> banks, const std::string& guids);

class CarSound {
public:
    // The car folder's bank (sfx/*.bank), its events found by their paths in GUIDs.txt (beside the bank, else the
    // game's content/sfx), its sounds.ini, the game's levels (cfg/audio.ini); the game's common bank
    // (content/sfx/common.bank: surfaces, collisions) when there is one. The game is `game`, else the install the car
    // is in (openac/base/game_folder.h). Null, the reason printed, when the car has no bank.
    // `other`: another car's, heard from outside it only: its engine, turbo, limiter, shifts, backfires and skids, without
    // the common bank; only their recordings kept from its bank, the rest let go.
    static std::unique_ptr<CarSound> load(const std::string& car_folder, Mixer& mixer, const std::string& game = "", bool other = false);
    // Another car of the same kind: its own state, the same recordings (shared, read once).
    std::unique_ptr<CarSound> copy() const;
    ~CarSound();

    // The car `dt` seconds on.
    void update(const CarSoundState& state, const Listener& listener, double dt);
    void silence(); // every voice stopped (they start again on the next update)

    // Where the engine's sounds come from (sounds.ini [ENGINE] POSITION): at the front axle; 0.5 m ahead of the rear
    // axle; none given, the center of gravity.
    enum EnginePlace { Center, Front, Rear };
    EnginePlace engine_place() const { return engine_place_; }
    size_t events() const { return instances_.size(); }
    // How many recordings each event has started so far ("engine_int 12, limiter 2, ...").
    std::string report() const;
    float volume = 1; // over everything
    // A level of the game's (cfg/audio.ini [LEVELS]: master, engine, wind, tyres, surfaces), or "other" for the events
    // under none of them (the bodywork, the horn, the collisions); false for another name. For checks: one kind of
    // sound alone.
    bool set_level(const std::string& name, float value);
    // An event parameter held at a value in every event that has it, over what the car's state gives (for checks).
    std::map<std::string, float> held;
    // Each update, each heard event's gain before its recordings' own (0 when it is not playing) as CSV lines:
    // seconds, event (a wheel's with its index), gain, recordings started so far, the Doppler shift (a factor of the
    // pitch). For checks; none: nothing written.
    std::FILE* trace = nullptr;

private:
    CarSound(Mixer& m) : mixer_(m) {}
    CarSound(const CarSound&) = default;
    enum Emitter { AtCenter, AtEngine, AtExhaust, AtWheel, AtBody, AtImpact, AtCar };
    enum When { Always, Inside, Outside };
    enum Kind { Engine, Transmission, Wind, Turbo, Limiter, Gear, Backfire, Wheel, Skid, Bodywork, Surface, Hit, Scrape, Horn, CarHit, CarScrape };
    // A bank and its events, the recordings decoded as they are first played.
    struct Source {
        fmod::Bank bank;
        std::vector<fmod::Event> events;
        std::vector<std::shared_ptr<const Clip>> clips;
    };
    struct Instance {
        std::string name;
        Source* source = nullptr;
        std::string surface; // a surface's: its sound
        const fmod::Event* event = nullptr;
        Kind kind = Engine;
        Emitter emitter = AtCenter;
        int wheel = -1;
        When when = Always;
        bool playing = false, fresh = false; // fresh: started, not yet played
        float time = 0;         // its timeline's clock, s
        std::vector<int> voice; // per placement: its mixer voice, 0 none
        std::vector<char> was_in;
        std::vector<float> rate_of; // per placement: its random pitch, taken when it starts
        int started = 0;
        float quiet = 0; // s it has been silent while playing (a skid stops after a while, not at once)
        float group_gain = 1; // the game's mixer groups it plays through (fmod::Routing)
        // How it is placed in space: the event's own panner, or (another car's event without one, made for the
        // player's own car) its engine's; none: the same at any distance and direction.
        std::optional<fmod::Spatializer> placed;
    };
    double trace_time_ = 0;
    std::shared_ptr<const Clip> clip(Source& source, int sample);
    void add(Source& source, const fmod::Event& event, const char* name, Kind kind, Emitter emitter, When when);
    void start(Instance& in);
    void stop(Instance& in);
    void play(Instance& in, const std::vector<float>& values, float gain, float pan_left, float pan_right, float doppler,
              double dt);

    Mixer& mixer_;
    std::vector<std::shared_ptr<Source>> sources_;
    std::vector<Instance> instances_;
    fmod::Routing routing_;
    EnginePlace engine_place_ = Center;
    // The game's levels (cfg/audio.ini [LEVELS]), linear.
    float level_master = 1, level_engine = 1, level_wind = 1, level_tyres = 1, level_surfaces = 1, level_other = 1;
    // sounds.ini.
    float skid_entry = 0.45f, skid_volume = 0.7f;
    float backfire_max_gas = 0.4f, backfire_min_rpm = 3500, backfire_max_rpm = 15000, backfire_trigger_gas = 0.8f;
    // What the triggers remember.
    int last_gear_ = 0;
    float gear_state_ = 1; // the last shift: 1 up, 0 down (the gear events' `state`)
    bool gear_seen_ = false, backfire_armed_ = false;
    float limiter_decay_ = 1; // s since the engine was last at its limiter
    float scrape_decay_ = 1;  // s since the body last touched the track
    float car_scrape_decay_ = 1; // and another car
    gt3r::render::Vec3 last_ear_;
    bool ear_seen_ = false;
    gt3r::render::Vec3 ear_velocity_;
    std::minstd_rand random_{12345};
    mutable int copies_ = 0;
};

} // namespace openac::sound
