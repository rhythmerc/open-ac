#pragma once
// The body's hits and scrapes felt through the controllers (docs/FEEL.md), on the hand on the side they come from (a
// hit ahead or behind on both):
// - a hit (the fastest approach of a point of the body as it meets the ground or a wall, sim::CarState::impact): a
//   click sized by its speed, and from a firmer one on, a thump after it, a low tone dying away, longer the harder;
// - a scrape (the body sliding along what it touches): a grinding texture, growing with the slide's speed.

namespace openac::feel {

struct ImpactSettings {
    float hits = 0.5f, scrapes = 0.5f; // strengths 0..1
    // m/s of approach: a hit felt from `hit_least` (a faint click), full at `hit_full` (as the square root between: a
    // firm tap is clearly felt).
    float hit_least = 0.5f, hit_full = 8;
    // The click's amplitude at `hit_least`, of its full scale (1 at `hit_full`); full scale at `hits` 0.5 (twice it
    // at 1, kept within 1: the runtime overdrives its clicks, so even a small one is clearly felt).
    float click_least = 0.15f;
    float thump_from = 0.2f;          // of the way to `hit_full`: the hits followed by a thump
    float thump_most = 0.8f;          // its amplitude at `hit_full` and full strength
    float thump_short = 0.06f, thump_long = 0.3f; // s: its time to die away to a third, at `thump_from` and full
    float across = 0.6f;              // the far hand's loss for a hit or scrape at the side (none ahead or behind)
    float scrape_least = 0.5f, scrape_full = 15; // m/s of sliding: felt from, full at (as the square root between)
    float scrape_most = 0.5f;         // its amplitude at `scrape_full` and full strength
};

// Where something touches the body, across it: -1 at its right side .. 1 at its left (0: ahead or behind).
// Each hand's share of it (left, right): the near one all, the far one less by `across` × how far to the side.
void hand_shares(float side, float across, float out[2]);

struct HitFeel {
    float click[2] = {};      // each hand's click amplitude (0: none)
    float thump[2] = {};      // each hand's thump amplitude (0: none)
    float thump_seconds = 0;  // its time to die away to a third
};
HitFeel hit_feel(float speed, float side, const ImpactSettings& s);

// Each hand's grinding amplitude for the body sliding at `speed` (m/s), `touching` what it slides along.
struct ScrapeFeel {
    float amplitude[2] = {};
};
ScrapeFeel scrape_feel(bool touching, float speed, float side, const ImpactSettings& s);

} // namespace openac::feel
