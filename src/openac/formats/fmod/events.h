#pragma once
// A bank's events (formats/fmod/bank.h): the instruments placed along each event's parameters, their volumes and
// pitches, and the curves that move those with the parameters; and what an event sounds like at given parameter
// values: which instruments play, at what gain and pitch. docs/formats/fmod_bank.md "Events".

#include "openac/formats/fmod/bank.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace openac::fmod {

// Points along a parameter; between two, the first's shape bends the way (0 straight). Values in the stored scale.
struct Curve {
    struct Point {
        float position = 0, value = 0, shape = 0;
    };
    std::vector<Point> points;
    float at(float position) const; // before the first point its value, after the last the last's
};

// The stored scale to the property's own (volume: a fader's scale to dB; pitch: to semitones): straight between pairs.
struct ValueMap {
    std::vector<std::pair<float, float>> pairs;
    float at(float stored) const; // none: the value itself
};

// A property of an object moved by a parameter: its curve, through its map.
struct Automation {
    enum Property { Volume = 0, Pitch = 1, Fade = 4 }; // others (1000..: an effect's) are kept but not applied
    int property = 0;
    int parameter = -1; // the event's parameter (index); kTimeline its clock (s); -1 not one of the event's
    Curve curve;
    ValueMap map;
};

// The timeline's clock: a placement on it is in seconds (Event::Placement::parameter).
constexpr int kTimeline = -2;

struct Instrument {
    Guid id;
    std::vector<int> samples;        // the bank's samples: one, or a multi instrument's to choose from
    float volume_db = 0, pitch = 0;  // pitch in semitones
    bool loops = false;
    float probability = 100;         // %
    int autopitch = -1;              // the event's parameter its pitch follows (-1 none)
    float autopitch_root = 0, autopitch_min = 0; // the parameter's value at its own pitch; the pitch's least
    float start_offset = 0;          // %, where in its sample it starts
    float attack = 0, release = 0;   // s: its volume envelope's rise from silence when it starts, fall when stopped
    float random_pitch = 0;          // semitones: each play pitched up to this much up or down at random
    int bus = -1;                    // Event::buses
    std::vector<Automation> automations;
};

// A filter on a bus. Its values: a low-pass's cutoff (Hz) and resonance; a three-band EQ's low, middle and high gains
// (dB), its low and high crossovers (Hz) and its crossovers' slope (0 the gentlest).
struct Effect {
    enum Kind { LowPass, ThreeEq } kind = LowPass;
    std::array<float, 6> values{};
    std::vector<Automation> automations; // property 1000 + k moves values[k]
};

struct Bus {
    Guid id;
    int parent = -1; // Event::buses; -1 the event's master's output
    float volume_db = 0;
    std::vector<Automation> automations;
    std::vector<Effect> effects; // in the bus's order
};

struct Parameter {
    Guid id;
    std::string name; // "rpms", "throttle", ...; the built-in ones "Distance", "Event Cone Angle"
    float min = 0, max = 0, initial = 0;
    bool builtin = false; // set by the listener's place, not the game
};

// An event's 3D panner: how its volume falls with distance and how wide it sounds near.
struct Spatializer {
    enum Rolloff { LinearSquared = 0, Linear = 1, Inverse = 2, InverseTapered = 3 };
    int rolloff = LinearSquared;
    float min_distance = 1, max_distance = 20; // m: full volume within the first, (but Inverse) none past the second
    float sound_size = 0, min_extent = 0;      // m, degrees
    float gain(float distance) const;
};

struct Event {
    Guid id;
    std::optional<Spatializer> spatializer; // none: not placed in space (the same at any distance and direction)
    std::vector<Parameter> parameters;
    struct Placement {
        int instrument = 0;  // Event::instruments
        int parameter = -1;  // the sheet's parameter; kTimeline: on the timeline, start and length in seconds
        float start = 0, length = 0;
    };
    std::vector<Placement> placements; // on its parameter sheets
    std::vector<Instrument> instruments;
    std::vector<Bus> buses; // its groups and its master (the master's parent -1)
    int master = -1;
    // The timeline's loop region (seconds): reaching its end, the clock goes back to its start.
    std::optional<std::array<float, 2>> loop;
    float timeline_end = 0; // s, where its last timeline placement ends
    float doppler = 0;      // its Doppler shift's scale (1 the physical one, 0 none)
    Guid input;             // its mixer input: an input bus, routed into the game's mixer (Routing)
    int parameter(std::string_view name) const; // -1 none
};

// The game's mixer, as far as banks give it: each input bus's group (a car's bank routes each event's input into one
// of the common bank's groups) and each group's parent and volume. Routing from several banks adds up.
struct Routing {
    std::unordered_map<Guid, Guid, GuidHash> group_of_input;
    struct Group {
        Guid parent;
        bool has_parent = false;
        float volume_db = 0;
    };
    std::unordered_map<Guid, Group, GuidHash> groups;
    void add(const Routing& other);
    // The volumes (dB) of the groups from this input out to the master; 0 when it is not routed.
    float volume_db(const Guid& input) const;
};

// Every event in the bank, by its GUID; with `routing`, the bank's mixer routing added to it.
std::vector<Event> read_events(const Bank& bank, Routing* routing = nullptr);

// An event at these parameter values (Event::parameters' order): each instrument that sounds now.
struct Voice {
    int placement = 0; // Event::placements
    int instrument = 0;
    float gain = 0;  // linear, all the volumes, fades and buses on the way
    float rate = 1;  // its sample's playback speed (pitch and autopitch)
    struct Filter {
        Effect::Kind kind;
        std::array<float, 6> values; // at the parameters' values now
    };
    std::vector<Filter> filters; // the buses' on its way, from its own group out to the master
};
// `time`: the timeline's clock (s), for the placements on it.
std::vector<Voice> evaluate(const Event& event, const std::vector<float>& values, float time = 0);

float db_to_gain(float db); // -80 dB and below: silence

} // namespace openac::fmod
