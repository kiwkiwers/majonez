#pragma once
// 2.12 effects: the glitch shifter and distance (classic), after Airwindows GlitchShifter and Distance3 (MIT, Chris Johnson)
#include "Effects.h"

namespace chimera
{
// ---------------------------------------------------------------- glitch shifter
// A delay tap that runs faster or slower than the sound. When it catches up with either end of its buffer it jumps,
// and it jumps to the zero crossing whose last few samples look most like where it is now (the more recent crossings
// a little favoured): a splice in a sample or two, no crossfade. TIGHTEN sets the buffer from about 1.5 s down to a
// handful of samples. The samples are kept as 24-bit integers, as in the original; its 'air' filter puts back the highs
// the interpolation loses. The original's semitones are a linear rate (an octave exact, a fifth a little sharp);
// here NOTE and FINE are exact equal temperament.
class GlitchShifterFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    struct Chan
    {
        std::vector<int32_t> p;
        std::array<int32_t, 258> offset {}, pastzero {}, previous {}, third {}, fourth {};
        int crosses = 0, realzeroes = 0, sincezerocross = 0;
        int32_t temp = 0, lasttemp = 0, thirdtemp = 0, fourthtemp = 0;
        double airPrev = 0.0, airEven = 0.0, airOdd = 0.0, position = 0.0;
        bool splicing = false;
    };
    std::array<Chan, 2> ch;
    int widthMax = 65536, gcount = 0, lastwidth = 16386;
    bool flip = false;
    float sMix = -1.f, sOut = 1.f;
};

// ---------------------------------------------------------------- distance
// Three stages, each a slew-following low pass (Distance: the further, the more the fast changes are taken out) and
// a short delay whose length follows the level (Discontinuity: loud parts arrive a little late, the air bending
// under them), with a clip at the loudness TOP DB sets in between.
class DistanceFX : public FXUnit
{
public:
    static constexpr int kBuf = 90;
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    struct Stage
    {
        double lastclamp = 0.0, clampv = 0.0, change = 0.0, prevresult = 0.0, last = 0.0;
        std::array<double, kBuf + 5> buf {};
        double pos = 0.0;
        int x = 1;
    };
    std::array<std::array<Stage, 3>, 2> st;
    float sMix = -1.f, sOut = 1.f;
};
} // namespace chimera
