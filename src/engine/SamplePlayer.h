// majonez: one voice's side of a recording. Every node plays it on its own: from its start at the node's pitch (keys),
// in short overlapping slices from the node's own spot (grains), or one of its overtones (partials).
#pragma once
#include "Sample.h"

namespace mz
{
class SamplePlayer
{
public:
    // what a control block needs (all in the units the voice works in)
    struct Block
    {
        SampleRegion r;
        int nS = 0, nodes = 1, lanes = 1, stride = kMaxLanes;
        bool anchor = false;                       // the last lane is the anchor
        float srInt = 48000.f;
        bool released = false;
        double start = 0.0;                        // samples of the recording
        const float* semi = nullptr;               // each lane's pitch: semitones above the recording as it is
        // grains and partials
        float speed = 1.f;                         // how fast its place in the recording moves (1: as recorded, 0: held)
        const float* spot = nullptr;               // each lane's place to begin (0..1, between start and end)
        float place = 0.f;                         // ... and how far across the field moves it
        const float* fieldX = nullptr;             // where each lane's node is, left to right (0..1)
        float grain = 0.08f, density = 2.f, jitter = 0.f;   // seconds; grains at once; seconds either way
        // fm on the recording: each lane's bend of the read position, cycles of its note ([sample * stride + lane]; nullptr: none)
        const float* bend = nullptr;
        // the twins of split nodes: lanes from kTwin0 on, each with its node (-1: none there)
        const int8_t* twinOf = nullptr;
        int twins = 0;
    };
    SamplePlayer();
    // (no recording: remember that, so one loaded under a held note starts at once)
    // a new note: every lane from its start, the nodes up to `stagger` seconds after one another
    void begin (const SampleRegion& r, uint32_t seed, float staggerSec, float srInt, bool wasSounding) noexcept;
    // a hit: this node from its start, now
    void strike (int lane) noexcept;
    // a node splits: its twin reads on from where it is
    void copyLane (int from, int to) noexcept { l[(size_t) to] = l[(size_t) from]; }
    // poly legato: carry on where another note was
    void carryOn (const SamplePlayer& o) noexcept { l = o.l; seen = o.seen; modeSeen = o.modeSeen; }
    // adds nothing: writes every lane's samples into out ([sample * stride + lane])
    void render (const Block& b, float* out) noexcept;
    float shownAt (int lane) const noexcept { return l[(size_t) lane].shown; }    // where in the recording (0..1), below 0: silent
private:
    static constexpr int kGrains = 6;
    struct Grain { double pos = 0.0; float age = 0.f, len = 1.f, wait = 0.f, rise = 1.f; bool on = false; };
    struct Lane
    {
        double head = 0.0;                         // where it reads (keys), or how far it has moved on (grains, partials): samples of the recording
        float wait = 0.f;                          // output samples until it starts
        bool on = false, fresh = true, looping = false, first = false;
        int dir = 1;
        double oldHead = 0.0; int oldDir = 1; float oldG = 0.f;      // what it was playing when it was started again: fading
        float rise = 1.f;                          // a start in the middle of a sound comes in over a millisecond
        std::array<Grain, kGrains> g {};
        float next = 0.f;                          // output samples until the next grain
        float ph = 0.f, amp = 0.f;
        float shown = -1.f;
        uint32_t rng = 1;
    };
    std::array<Lane, kMaxLanes> l;
    const Sample* seen = nullptr;
    int modeSeen = -1;
    void again (Lane& a, float wait, bool fadeOld) noexcept;
    void keys (Lane& a, int i, const Block& b, float* out) noexcept;
    void grains (Lane& a, int i, const Block& b, float* out) noexcept;
    void partial (Lane& a, int i, int node, const Block& b, float* out) noexcept;
    bool moveOn (Lane& a, int i, const Block& b, double& where) const noexcept;
};
} // namespace mz
