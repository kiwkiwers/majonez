#pragma once
// 2.11 effects: the lo-fi (classic)
#include "Effects.h"

namespace chimera
{
// ---------------------------------------------------------------- lo-fi
// An old sampler's converters. A clock takes points from the sound at RATE (with GLITTER, a little unevenly); each
// point is clipped at full scale and quantised to BITS, optionally through uLaw companding (Pockey2: the steps finer
// where the sound is quiet); the points are then joined by lines or held as steps (SQUARE, after DeRez5) and their
// corners rounded with a quadratic Bezier (ROUND, after DeRez5's Bright and DeBez). GATE / ROAR moves the quantiser
// against the signal's zero (after DeBez / HipCrush): a dead zone that gates the quiet parts, or an offset that brings
// the noise floor up. FILTER sets how much the converters' low passes (at half the rate) stand in the way of aliasing.
// Our own code, after Airwindows DeRez5, DeBez, BitGlitter and Pockey2 (MIT, Chris Johnson).
class LoFiFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    // one point through the converter: clip, compand, quantise (with the converter's uneven steps), expand
    static float convert (float x, float bits, float ulaw, float gate, float glitter, const float* dnl) noexcept;
private:
    struct Chan
    {
        float cycle = 1.f, step = 1.f, p0 = 0.f, p1 = 0.f, p2 = 0.f, dc = 0.f;
        Biquad inA, inB, inC, inD, outA, outB;
    };
    std::array<Chan, 2> ch;
    std::array<float, 256> dnl {};
    Rng rng { 0x10F1u };
    float lastCut = -1.f;
    float sDrive = 1.f, sMix = 1.f, sOut = 1.f;
    bool primed = false;
};
} // namespace chimera
