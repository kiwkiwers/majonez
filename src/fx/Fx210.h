#pragma once
// 2.10 effects: the ring modulator (classic) and JURAND WYMIAR D (real(ish) gear, after the Roland SDD-320)
#include "Effects.h"

namespace chimera
{
// ---------------------------------------------------------------- ring modulator
// A ring modulator that can stay musical. The carrier follows the note (each per-note copy its own note, with its
// bends) times a ratio that snaps to the simple ones, so the sum and difference tones land on a harmonic series
// instead of anywhere; or it runs free (below 20 Hz a tremolo). Inspirations: the Maestro RM-1 (a diode ring: some
// input and carrier bleed through, the diodes round the carrier), Fairfield Circuitry's Randy's Revenge (sine to
// square, a low-pass on the wet only), Airwindows RingModulator (MIT; its "soar": a geometric-mean multiplier that
// lifts the quiet parts and softens the clang).
class RingFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    static float snapRatio (float r) noexcept;                // the nearest of the ratios that stay in tune
    static float carrierHz (int track, float freq, float ratio, bool snap, float fineCents, float noteHz) noexcept;
    std::atomic<float> uiCarrierHz { 0.f };
private:
    double phL = 0.0, phR = 0.0;
    float logHz = 0.f, envL = 0.f, envR = 0.f;
    float sMix = 0.f, sOut = 1.f, sSoar = 0.f, sBleed = 0.f, sShape = 0.f, sSpread = 0.f;
    float lpCut = -1.f, g = 0.f, k = 1.4142f, a1 = 0.f, a2 = 0.f, a3 = 0.f;
    float ic1[2] {}, ic2[2] {}, dc[2] {};
    bool primed = false;
};

// ---------------------------------------------------------------- JURAND WYMIAR D
// After the Roland SDD-320 Dimension D (service notes 1979). Each side: the input (STEREO, or MONO: the left to both),
// a bucket brigade line (MN3007 clocked by an MN3101, between NE570 compander halves, band-limited around it); one
// LFO (a Schmitt trigger and an integrator: a triangle with its corners rounded by the next stage) sweeps the two
// lines against each other. The outputs cross: each side gets its own delayed sound and the other side's
// subtracted, so the effect is width and air, not a chorus wobble, and in mono it cancels to the dry sound.
// DIMENSION MODE: 1 and 2 share the slow LFO (4 s, the full swing), 3 and 4 the faster one (2 s, about 0.65 of it);
// 1 sweeps less, 4 mixes in more. Two buttons at once (as on the unit, they can be pressed together) run faster
// and deeper than either.
class WymiarFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    struct Mode { float rateHz = 0.f, depthMs = 0.f, wet = 0.f; };
    static Mode modeOf (int buttons) noexcept;                 // bit per button (0: OFF)
    static constexpr float kCentreMs = 4.5f;
    // the faceplate's meter and the display
    std::atomic<float> uiLevelDb { -60.f }, uiLfo { 0.f }, uiDelayL { kCentreMs }, uiDelayR { kCentreMs };
private:
    struct Line { std::vector<float> buf; Biquad pre1, pre2, post1, post2; };
    std::array<Line, 2> line;
    int mask = 0, w = 0;
    double lfoPh = 0.0;
    float sRate = 0.25f, sDepth = 0.f, sWet = 0.f, levelEnv = 0.f;
    int uiHop = 0;
    bool primed = false;
};

// ---------------------------------------------------------------- ambient reverb
// Three tanks behind one set of knobs.
// LINES, after Ghost Note Audio's CloudSeedCore (MIT): a tapped early delay and a chain of slowly modulated allpasses,
// then a dozen independent feedback lines, each with its own modulated allpass chain, shelves and drifting length
// inside the loop; left and right are separate networks with their own random lengths, so the tail is wide on its own.
// GALACTIC, after Airwindows Galactic (MIT, Chris Johnson): a vibrato pre-delay into three 4x4 Householder matrices
// in a row, the left fed back into the right and the right into the left: dark, vast, a little seasick. Here the right
// side's lines are a few percent off the left's (wider), and a few short allpasses in front soften the first echoes.
// COSMOS, after Airwindows kCosmos (MIT): 25 lines a side in five 5x5 Householder stages, the right side running the
// grid in the transposed order, the two sides crossing at the end of each pass; the input first runs once through
// the same grid without feedback (the early reflections). Its self-limiting regeneration became BLOOM here (for all
// of them): the tail is held back while the input is loud and rings out in full when it stops.
// VERBITY (2.12), after Airwindows Verbity2 (MIT): five 5x5 Householder stages in a row, fed back with Verbity's own
// soft limit (louder tails let go sooner) and its "mulch": the feedback softened at random, a high pass in front and
// a low pass after (DAMPING here).
class AmbientFX : public FXUnit
{
public:
    static constexpr int kLines = 12, kLateAP = 4, kEarlyAP = 8, kTaps = 24, kGal = 12, kCos = 25, kVer = 25;
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    // one-pole low pass coefficient whose gain at hz is t (0 < t <= 1): damping per pass of a loop
    static float onePoleFor (float t, float hz, float sr) noexcept;
private:
    struct ModAP
    {
        DelayLine d; float base = 1.f, depth = 0.f, rate = 0.f, ph = 0.f, cur = 1.f, g = 0.6f;
        inline float process (float x) noexcept
        {
            const float v = d.tapCubic (juce::jmax (1.f, cur - 1.f));      // 2.14: cubic (was linear: dull, and noisy as it moves)
            const float u = x + g * v;
            d.push (u);
            return v - g * u;
        }
        void tick (float dt) noexcept;   // every 8 samples: the length follows its sine
    };
    struct Line
    {
        DelayLine d; float base = 1.f, depth = 0.f, rate = 0.f, ph = 0.f, cur = 1.f, g = 0.f, fb = 0.f;
        std::array<ModAP, kLateAP> ap;
        Biquad lo, hi;
    };
    struct LinesChan
    {
        DelayLine tapIn;
        std::array<float, kTaps> tapPos {}, tapGain {};
        std::array<ModAP, kEarlyAP> early;
        std::array<Line, kLines> line;
    };
    std::array<LinesChan, 2> lc;
    int earlyStages = 6;
    // GALACTIC
    struct GalChan { std::array<DelayLine, kGal> d; DelayLine vib; std::array<float, 4> fb {}, lp {}, lo {}; float iirOut = 0.f; std::array<float, kGal> len {}; std::array<Allpass, 4> in; };
    std::array<GalChan, 2> gc;
    double galPh = 0.0; float galRateMul = 1.f;
    // COSMOS
    struct CosChan { std::array<DelayLine, kCos> a, e; std::array<float, 5> fb {}, lp {}, lo {}; };
    std::array<CosChan, 2> cc;
    std::array<float, kCos> cosLen {};
    std::array<float, 5> cosModPh {};
    // VERBITY (2.12, after Airwindows Verbity2): five stages of five lines, the fourth's 3 / -2 matrix (a
    // Householder), the last stage crossing over to the other side; it runs at about 44.1 kHz (every 2nd sample at
    // 96 kHz) and joins its samples with lines
    struct VerChan { std::array<DelayLine, kVer> d; std::array<float, 5> fb {}, prev {}, lo {}; std::array<Allpass, 4> in;
                     float hp = 0.f, lp = 0.f, refPrev = 0.f, refNew = 0.f, early = 0.f; };
    std::array<VerChan, 2> vc;
    std::array<float, kVer> verLen {};
    std::array<float, 5> verModPh {};
    int verCycle = 0, verCycleEnd = 1;
    float verG = 0.f, verLoGain = 1.f, verLoA = 0.f;
    uint32_t verSeed = 0x5eedu;
    // shared
    DelayLine pre[2];
    Biquad lowCut[2], highCut[2];
    float lastLow = -1.f, lastHigh = -1.f, lastSize = -1.f, lastDecay = -1.f, lastDamp = -1.f, lastBass = -1.f, lastDiff = -1.f, lastMod = -1.f, lastRate = -1.f;
    int lastEngine = -1, lastVar = -1, modTick = 0;
    bool lastFreeze = false;
    float bloomEnv = 0.f, duckEnv = 0.f;
    // the loop gains, per pass, and the damping and bass filters for GALACTIC and COSMOS
    float galG = 0.f, cosG = 0.f, galLpA = 0.f, cosLpA = 0.f, galLoGain = 1.f, cosLoGain = 1.f, loA = 0.f;
    void build (int engine, int variation, float size) noexcept;      // lengths (on engine, variation or size changes)
    void decayFilters (int engine, float decay, float damp, float bass, bool freeze) noexcept;
};
} // namespace chimera
