#pragma once
// Pictures read in the background: files of any size (the game's previews are 1020x574 JPEGs, hundreds of them) decoded,
// cropped and scaled to the size they are drawn at on threads of their own, and kept while there is room.

#include "openac/base/types.h"

#include <array>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace openac::ac {
struct Picture;
}

namespace openac::ui {

struct Pixels {
    int width = 0, height = 0; // 0: the file cannot be read as a picture
    std::vector<u8> rgba;      // premultiplied alpha
};

struct PictureWanted {
    std::string path;
    int width = 0, height = 0; // the box it fills, pixels
    bool cover = true;         // the box filled and the rest cut off, the same on both sides; else all of it, inside the box
    bool screen = false;       // blended over `ground` by screening (a picture on near-black, as if lit there)
    std::array<u8, 3> ground{};
};

// `p` made as `w` asks: at the box's size (`cover`) or the largest that fits in it, never larger than the file's own.
Pixels fit_picture(const ac::Picture& p, const PictureWanted& w);

class Pictures {
public:
    Pictures() = default;
    ~Pictures() { stop(); }
    // The picture if it is ready; null while it is read (ask again each frame: what was asked for last is read first).
    std::shared_ptr<const Pixels> get(const PictureWanted& w);
    // Counts up as pictures come in.
    unsigned arrivals();
    bool reading(); // anything asked for and not in yet
    void stop();    // the threads ended and the pictures let go
    // The most bytes kept; the ones unused longest go first.
    size_t budget = size_t(192) << 20;

private:
    struct Entry {
        PictureWanted wanted;
        std::shared_ptr<const Pixels> pixels;
        u64 asked = 0;
        bool taken = false; // by a thread
    };
    void work();
    void make_room(); // (locked)
    std::mutex m_;
    std::condition_variable wake_;
    std::map<std::string, Entry> entries_;
    std::vector<std::thread> threads_;
    size_t bytes_ = 0;
    u64 clock_ = 0;
    unsigned arrivals_ = 0;
    int waiting_ = 0;
    bool stop_ = false;
};

Pictures& pictures(); // the process's

} // namespace openac::ui
