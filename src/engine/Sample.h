// majonez: a recording of your own, made ready for the voices once, when it is loaded: mono, band-limited copies for
// playing it higher than it was recorded, the note it was played on, a place where it loops, and its strongest
// overtones with how each moves in time (partials). Never changes afterwards, so every voice can read it at once.
#pragma once
#include "Defs.h"

namespace mz
{
class Sample
{
public:
    static constexpr int kMaxSeconds = 60;          // a longer recording keeps its first minute
    static constexpr int kLevels = 9;               // level 0 is twice the recording's rate, each next one half the one before
    static constexpr int kGuard = 16;               // silence before and after every level (reading may run over)
    static constexpr int kPartials = kMaxNodes;     // one a node

    // a recording (any rate, already mono); nullptr and why, if there is nothing to hear in it. A file can say where it
    // loops (0..1 of its length): that is taken as it is
    static std::shared_ptr<const Sample> make (const juce::String& name, const float* mono, int n, double rate, juce::String* error = nullptr,
                                               float fileLoopA = -1.f, float fileLoopB = -1.f);
    // the one a sound was saved with (packed(), its rate)
    static std::shared_ptr<const Sample> fromPacked (const juce::String& name, const juce::MemoryBlock& flac, double rate);
    const juce::MemoryBlock& packed() const noexcept { return flac; }     // 16-bit FLAC

    juce::String name;
    uint64_t hash = 0;
    int length = 0;                                 // samples at `rate`
    double rate = 48000.0;
    float gain = 1.f;                               // brings a quiet recording up beside the wavetables
    double seconds() const noexcept { return (double) length / rate; }

    // ---- reading
    // level k: sample 0 (kGuard samples of silence lie before it and after the last)
    const float* level (int k) const noexcept { return levels[(size_t) juce::jlimit (0, kLevels - 1, k)].data() + kGuard; }
    int levelLength (int k) const noexcept { return (int) levels[(size_t) juce::jlimit (0, kLevels - 1, k)].size() - 2 * kGuard; }
    // how many of level k's samples one of the recording's is
    static double levelScale (int k) noexcept { return 2.0 / (double) (1 << k); }
    // the level to read when it runs `speed` of the recording's samples per output sample: what would fold back comes
    // down above 15 kHz or so, where nothing is heard of it
    static int levelFor (double speed) noexcept
    {
        int k = 0;
        while (k < kLevels - 1 && speed > 1.35 * (double) (1 << k)) ++k;
        return k;
    }
    // the recording itself, sample i
    float at (int i) const noexcept { return i < 0 || i >= length ? 0.f : levels[0][(size_t) (kGuard + 2 * i)]; }

    // ---- what was found in it
    bool pitched = false;                           // it has one clear note
    float rootMidi = 60.f;                          // ... which one (60 without)
    float startAt = 0.f, endAt = 1.f;               // where the sound begins and ends (0..1 of its length)
    bool loops = false;                             // it goes on long enough to loop
    float loopA = 0.f, loopB = 1.f;                 // ... from here to here, joined where they match
    // the loop end near `near` (0..1) that best joins on to the loop start (both 0..1)
    float matchLoopEnd (float loopStart, float near) const;
    // the upward zero crossing nearest to `at` (0..1), within `reach` samples
    float nearestCrossing (float at, int reach) const;
    // how alike the two places a crossfade joins are (-1..1)
    float joinLikeness (double loopStart, double loopEnd, double fade) const noexcept;
    // find the loop again within start and end
    bool findLoop (float start, float end, float& a, float& b) const;

    // ---- partials: each a sine whose loudness and pitch follow the recording
    struct Partials
    {
        int count = 0, frames = 0;
        double hop = 1.0;                           // the recording's samples from one frame to the next
        std::array<float, kPartials> ratio {};      // its pitch over the recording's note (rootMidi)
        std::vector<float> amp, dev;                // [frame * kPartials + k]: level, and semitones off its own pitch
        std::array<std::array<uint8_t, kPartials>, kPartials + 1> order {};   // for N nodes: which partial node i plays (the N strongest, low to high)
    } partials;

    // ---- the picture: the lowest and highest sample of every kPeak of them
    static constexpr int kPeak = 64;
    std::vector<std::pair<float, float>> peaks;
    void range (double from, double to, float& lo, float& hi) const noexcept;    // (samples)

private:
    std::array<std::vector<float>, kLevels> levels;
    juce::MemoryBlock flac;
    void build (const std::vector<int16_t>& q);
    void findNote (const std::vector<float>& x);
    void findEnds (const std::vector<float>& x);
    void findPartials (const std::vector<float>& x);
};

// what the voices need to know about the recording for one block (the synth works it out once for all of them)
struct SampleRegion
{
    const Sample* sample = nullptr;
    int mode = 0;                                   // 0 keys, 1 grains, 2 partials
    int loop = 0;                                   // 0 off, 1 loop, 2 back and forth, 3 while the key is held
    int root = 60;                                  // the note it was recorded on
    double end = 0.0, loopA = 0.0, loopB = 0.0, fade = 0.0;   // samples of the recording
    float likeness = 0.f;                           // of the two sides of the loop's crossfade
};
} // namespace mz
