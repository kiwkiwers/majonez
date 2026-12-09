#pragma once
// 2.12: engines after Airwindows plugins (MIT, Chris Johnson), used inside the classic effects:
//   drive    PAFNUTY (Pafnuty2), FRACTURE (Fracture2), HUGE (Huge), CREATURE (Creature)
//   tape     the TOTAPE9 machine (ToTape9)
//   chorus   TAKE CARE (TakeCare)
//   compressor BUTTER (ButterComp2)
// Ported from the published source (double precision kept where the algorithm leans on it); the knobs map onto
// the effects' own parameters.
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace chimera::aw
{
// ---------------------------------------------------------------- drive characters (per sample, at the drive's 2x rate)
// PAFNUTY: Chebyshev polynomials T2 .. T10 weighted (Pafnuty2's scaling and signed squares), added to the input
struct Pafnuty
{
    std::array<double, 9> w {};           // the weights of harmonics 2 .. 10
    void set (const float* knobs) noexcept;     // nine bipolar knobs (-1 .. 1)
    double effect (double x) const noexcept;     // x within -1 .. 1
};
// FRACTURE: density, x *= |x| + 1 a few times, then a sine wrap past +-pi/2 held back by the threshold
double fracture (double x, double density, int folds, double threshold) noexcept;
// HUGE: odd Chebyshev harmonics 3 .. 13, each switched off while its slew is too fast (no aliasing, lots of grunge)
struct Huge
{
    std::array<double, 6> prev {}, limit {};
    double prevOut = 0.0;
    double process (double x, double threshold, double attack) noexcept;   // x: the trimmed input
    void reset() noexcept { prev.fill (0.0); limit.fill (0.0); prevOut = 0.0; }
};
// CREATURE: stages of soft slew (sin of the difference), inverted when their number is odd
struct Creature
{
    static constexpr int kMaxStages = 128;
    std::array<double, kMaxStages> slew {};
    double process (double x, double source, int stages) noexcept;
    void reset() noexcept { slew.fill (0.0); }
};

// ---------------------------------------------------------------- ToTape9
struct ToTape9
{
    struct Knobs { double input = 0.5, tilt = 0.5, shape = 0.5, flutter = 0.5, flutSpd = 0.5, bias = 0.5, headBump = 0.5, headFreq = 0.5, output = 0.5; };
    void prepare (double sampleRate) noexcept { sr = sampleRate; reset(); }
    void reset() noexcept;
    void process (float* L, float* R, int n, const Knobs& k) noexcept;
private:
    double sr = 48000.0;
    double iirEnc[2] {}, compEnc[2] {}, avgEnc[2] {}, iirDec[2] {}, compDec[2] {}, avgDec[2] {};
    std::array<std::array<double, 1002>, 2> d {};
    double sweep[2] { 3.14159265358979, 3.14159265358979 }, nextmax[2] { 0.5, 0.5 };
    int gcount = 0;
    std::array<double, 27> gslew {};
    double hysteresis[2] {};
    std::array<std::array<double, 33>, 2> avg32 {}, avg16 {}, avg8 {}, avg4 {}, avg2 {}, post32 {}, post16 {}, post8 {}, post4 {}, post2 {};
    double lastDark[2] {};
    int avgPos = 0;
    double headBump[2] {};
    double hdbA[11] {}, hdbB[11] {};     // freq, reso, a0, a1, a2, b1, b2, sL1, sL2, sR1, sR2
    double lastSample[2] {};
    bool wasPosClip[2] {}, wasNegClip[2] {};
    std::array<std::array<double, 18>, 2> intermediate {};
    std::array<std::array<double, 34>, 2> slewHist {};
    uint32_t fpd[2] { 17, 31 };
};

// ---------------------------------------------------------------- TakeCare
struct TakeCare
{
    static constexpr int kBuf = 32767 + 5;
    struct Knobs { double rateHz = 0.5, rando = 0.5, depth = 0.5, regen = 0.0, derez = 0.5, buffer = 0.3, out = 1.0; };
    void prepare (double sampleRate);                 // allocates
    void reset() noexcept;
    // the wet signal only (into wetL / wetR)
    void process (const float* inL, const float* inR, float* wetL, float* wetR, int n, const Knobs& k) noexcept;
    bool ready() const noexcept { return ! a[0].empty(); }
private:
    double sr = 48000.0;
    std::array<std::vector<float>, 18> a;          // AL BL CL DL EL FL GL HL IL, AR BR CR DR ER FR GR HR IR
    std::array<int, 18> c {};
    double f3AL = 0, f3BL = 0, f3CL = 0, f3CR = 0, f3FR = 0, f3IR = 0, avg3L = 0, avg3R = 0;
    double bez[17] {};
    double rotate = 0.0, oldfpd = 0.429296, vibDepth = 0.0, derezA = 0.5, derezB = 0.5;
    int buf = 8192;
    double lastSample[2] {};
    bool wasPosClip[2] {}, wasNegClip[2] {};
    uint32_t fpdL = 0x2545F491u;
};

// ---------------------------------------------------------------- ButterComp2
struct ButterComp
{
    void reset() noexcept;
    // compress 0 .. 1; returns the deepest gain change of the block in dB (for the meter)
    void process (float* L, float* R, int n, double compress, double outGain, double wet, double sampleRate, float* grOut) noexcept;
private:
    double controlApos[2] { 1, 1 }, controlAneg[2] { 1, 1 }, controlBpos[2] { 1, 1 }, controlBneg[2] { 1, 1 };
    double targetpos[2] { 1, 1 }, targetneg[2] { 1, 1 }, lastOutput[2] {};
    bool flip = false;
};
} // namespace chimera::aw
