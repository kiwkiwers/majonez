// majonez: rhythm lanes. Up to four rows of 16 steps that hit the swarm in time with the song: each step off, a hit or
// an accent, with a chance and a ratchet (2 - 4 quick hits); a lane drawn by hand or Euclidean (hits spread as evenly
// as they go, turned). Each lane plays a band of the swarm, from the nodes nearest the Observer out, or all of them.
#pragma once
#include "Defs.h"

namespace mz
{
struct RhythmLane
{
    bool on = false;
    int steps = 16, rate = 13;            // rate: a syncNames() index (13: 1/16)
    int band = 0;                         // 0 all the nodes, 1 the nearest quarter ... 4 the farthest
    bool euclid = false;
    int hits = 4, rotate = 0;
    std::array<uint8_t, 16> step {};      // 0 off, 1 hit, 2 accent
    std::array<uint8_t, 16> chance {};    // 0 - 100 %
    std::array<uint8_t, 16> ratchet {};   // 1 - 4
    // what it plays (Euclidean: made from hits and rotate, accents where drawn)
    uint8_t at (int i) const noexcept;
};

// the Observer's own path (moves: your path): a closed loop drawn in the field, kept as points around its middle (knob
// units, evenly spaced along it); the Observer goes round it once a lap, the x and y knobs where its middle sits
struct ObsPath
{
    static constexpr int kPoints = 64;
    std::array<float, kPoints> x {}, y {};
    ObsPath();                            // a figure eight
    // from points as drawn (knob units): their middle (out), and the loop, evenly spaced
    static ObsPath fromStroke (const std::vector<juce::Point<float>>& pts, juce::Point<float>& middle);
    juce::Point<float> at (float lap) const noexcept;    // where on it, a lap in 0..1
    juce::String toString() const;
    static ObsPath fromString (const juce::String& s);
};

struct RhythmLanes
{
    std::array<RhythmLane, 4> lane;
    RhythmLanes();                        // lane 1 on the quarters (accent on the one); 2 - 4 off, Euclidean, ready
    juce::ValueTree toTree() const;
    static RhythmLanes fromTree (const juce::ValueTree& t);
};

// k hits as evenly as they go over n steps, turned by r
bool euclidHit (int i, int n, int k, int r) noexcept;
} // namespace mz
