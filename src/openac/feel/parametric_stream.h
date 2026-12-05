#pragma once
// A live vibration as a parametric stream (XR_EXT_haptic_parametric) on one controller: from an amplitude and a
// frequency known only as they happen, and clicks, the frames to send.
// - Each update sends the values to a fixed lead ahead of now (kLeadFrames of the runtime's frames): the Quest 3's
//   reads about one and a half of its frames (54 ms) ahead of what it plays, and an update may come a display frame
//   late. A change of value is felt about the lead later, drawn straight from the last value sent.
// - A click starts the stream over, the click at its start: felt at once, not a lead later (a new stream cancels
//   the one playing; the values carry on in the new one).
// - Nothing to feel ends the stream (once what was sent is at nothing).
// The frequency's 0..1 spans `lo_hz`..`hi_hz` (set on the stream's first frame), taken as even in Hz.

#include "openac/feel/test_signal.h"

#include <optional>

namespace openac::feel {

struct StreamTiming {
    double frame = 0.036, first = 0.072; // s: the runtime's frame (how often it wants one), its first frame's least
};

struct StreamFrame {
    enum class Type { First, Middle, Last };
    Type type = Type::First;
    ParametricPiece piece; // times in seconds from the stream's start
};

class ParametricStream {
public:
    static constexpr double kLeadFrames = 2.75; // the lead, in the runtime's frames (99 ms of 36)
    static constexpr double kLeast = 0.005;     // s: no frame for less new than this

    // At `now` (s, any clock): the values now and whether a click comes now. A frame to send, if one is due.
    std::optional<StreamFrame> update(double now, float amplitude, float hz, bool click, float click_amplitude,
                                      float click_sharpness, const StreamTiming& timing, float lo_hz, float hi_hz);
    // The stream ended from outside (stopped, or the runtime refused a frame): the next one starts it again.
    void reset() { running_ = false; }
    bool running() const { return running_; }

private:
    bool running_ = false;
    double start_ = 0, to_ = 0; // the stream's start (on `now`'s clock), and how far it is sent (from its start)
    float last_amplitude_ = 0;
};

} // namespace openac::feel
