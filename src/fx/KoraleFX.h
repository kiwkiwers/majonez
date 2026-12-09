#pragma once
// KORALE: a granular texture effect - the DSP of Emilie Gillet's open-source texture synthesizer (MIT licence,
// third_party/mutable), run as it is, at its own sample rates, with the parts of the hardware that shape the sound
// (pot laws and smoothing, the input gain control, the seed and freeze logic) re-implemented around it.
#include "Effects.h"

namespace chimera
{
// the panel knobs are the pots' positions (0..1); these are the laws the hardware reads them with
namespace KoraleLaw
{
    inline float attenuverter (float pot) noexcept                // -1..1, a small dead zone at noon
    {
        const float v = pot - 0.5f;
        return (2.f / 0.47f) * v * std::max (std::abs (v) - 0.03f, 0.f);
    }
    float detune (float pot) noexcept;                             // semitones: detents at 0, 1, 3, 4, 7, 12, 24
    float manualGain (float pot) noexcept;                         // the input gain (pot 0 = automatic)
    float sampleRate (int media) noexcept;                         // the codec's rate for each quality
}

juce::String koraleValueText (int k, float v);                     // "" = the usual formatting

class KoraleFX : public FXUnit
{
public:
    double sleepAfter (const FXParams& v) const noexcept override { return v.choice (KorP::SeedIn) >= 2 ? 1.0e30 : 10.0; }   // 2.13: grains from the reel; seeded by the clock it may sound again any time
    KoraleFX();
    ~KoraleFX() override;
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    // for the panel
    std::atomic<uint32_t> uiTriggers { 0 };          // grains started so far
    std::atomic<float> uiReserve { 1.f };            // how much of the recording is still free (freeze: it fills up)
    std::atomic<float> uiGain { 1.f };               // the input gain control (x)
    std::atomic<float> uiIn { 0.f }, uiOut { 0.f };   // peak levels (after the gain control / at the output)
    std::atomic<bool> uiDelayMode { false }, uiSeedGate { false }, uiFrozen { false };
    std::atomic<int> uiMedia { 3 };
    std::atomic<float> uiModuleRate { 48000.f };
    struct Impl;
private:
    std::unique_ptr<Impl> impl;
};
}
