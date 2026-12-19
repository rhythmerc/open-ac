#pragma once
// A race as it was driven, kept to be looked at afterwards: where every car was ten times a second, how it was driven, and what
// the race was made of (its cars, strength and seed), so that a player's race can be gone through (tools/race-report.py) and
// the drivers tried against how people drive. docs/RACE.md "Races recorded".
//
// A file is a line of JSON (what Recording's first fields say, and the results), then the samples one after another, little
// endian: the race's time (float, s), then kCarBytes a car in the header's order.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace openac::race {

struct RecordedCar {
    float x = 0, y = 0, z = 0;              // m, the world's
    float distance = 0;                     // Car::distance
    float heading = 0;                      // rad: atan2 of its nose's x and z
    float speed = 0;                        // m/s along its nose
    float left = 0;                         // m left of the racing line
    float throttle = 0, brake = 0, steer = 0; // 0..1, steer -1..1; none for a car of another machine's
    int gear = 0;
    int side = 0;         // an AI car passing another: 1 on its left, -1 on its right
    bool follows = false; // an AI car held up by the one ahead
    bool seen = true;     // false: not there (another machine's, not yet heard of)
};

struct Recording {
    static constexpr double kRate = 10; // samples a second
    static constexpr size_t kCarBytes = 30;
    static constexpr size_t kMost = size_t(64) << 20; // bytes: past it no more is taken

    struct Who {
        std::string car, name; // its folder's name, and as shown
        std::string driver;    // "player", "ai" or "other" (another machine's)
        int position = 0;      // the results, as they stood when the file was written
        double finish = 0, best = 0; // s; 0: not finished, no lap
    };
    std::string track, layout;
    double length = 0; // m: the lap's
    int laps = 0;
    uint32_t seed = 0;
    double strength = 1;
    std::vector<Who> cars;

    // One more sample; `now` has a car for each of `cars`.
    void add(double time, const std::vector<RecordedCar>& now);
    size_t size() const { return cars.empty() ? 0 : samples_.size() / sample_bytes(); }
    double time(size_t i) const;
    RecordedCar car(size_t i, size_t which) const;

    std::vector<uint8_t> write() const;
    // None when it is not one, or of another version.
    static std::optional<Recording> read(const std::vector<uint8_t>& file);

private:
    size_t sample_bytes() const { return 4 + cars.size() * kCarBytes; }
    std::vector<uint8_t> samples_;
};

// `bytes` as `folder`/`name`, the folder made, and the oldest by name removed until `most` are left. False: not written.
bool keep_recording(const std::string& folder, const std::string& name, const std::vector<uint8_t>& bytes, size_t most);

} // namespace openac::race
