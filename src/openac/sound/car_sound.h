#pragma once
// A car's sounds from its bank (`sfx/<car>.bank`, docs/formats/fmod_bank.md): its events played through a Mixer as
// the car drives, each from where its emitter sits on the car, heard from a listener (the driver's eyes, the
// headset's head, a camera). docs/SOUND.md.

#include "openac/formats/fmod/events.h"
#include "openac/sound/mixer.h"

#include "render/math3d.h"

#include <memory>
#include <random>
#include <string>
#include <vector>

namespace openac::sound {

struct Listener {
    gt3r::render::Vec3 position; // world
    gt3r::render::Vec3 right;    // unit: toward the listener's right ear
};

// The car each frame, in the world.
struct CarSoundState {
    double rpm = 0, throttle = 0;
    double speed_kmh = 0;      // over the ground
    double drivetrain_kmh = 0; // the driven wheels' rims
    gt3r::render::Vec3 center, front_axle, rear_axle; // the center of gravity, the axles' middles
    gt3r::render::Vec3 forward;                       // unit, the car's ahead
    bool inside = false; // the listener in the car: the interior events, else the exterior ones
};

class CarSound {
public:
    // The car folder's bank (sfx/*.bank), its events found by their paths in GUIDs.txt (beside the bank, else the
    // game's content/sfx), the engine's place from sounds.ini. Null, the reason printed, when there is no bank.
    static std::unique_ptr<CarSound> load(const std::string& car_folder, Mixer& mixer);
    ~CarSound();

    void update(const CarSoundState& state, const Listener& listener);
    void silence(); // every voice stopped (they start again on the next update)

    // Where the engine's sounds come from (sounds.ini [ENGINE] POSITION): at the front axle; 0.5 m ahead of the rear
    // axle; none given, the center of gravity.
    enum EnginePlace { Center, Front, Rear };
    EnginePlace engine_place() const { return engine_place_; }
    size_t events() const { return instances_.size(); }
    float volume = 1; // over everything

private:
    CarSound(Mixer& m) : mixer_(m) {}
    enum Emitter { AtCenter, AtEngine };
    enum When { Always, Inside, Outside };
    struct Instance {
        std::string name;
        const fmod::Event* event = nullptr;
        Emitter emitter = AtCenter;
        When when = Always;
        std::vector<int> voice; // per placement: its mixer voice, 0 none
        std::vector<char> was_in;
    };
    std::shared_ptr<const Clip> clip(int sample);
    void stop(Instance& in);

    Mixer& mixer_;
    fmod::Bank bank_;
    std::vector<fmod::Event> events_;
    std::vector<Instance> instances_;
    std::vector<std::shared_ptr<const Clip>> clips_;
    EnginePlace engine_place_ = Center;
    std::minstd_rand random_{12345};
};

} // namespace openac::sound
