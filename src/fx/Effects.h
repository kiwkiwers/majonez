#pragma once
#include "FxShim.h"
#include "FXTypes.h"
#include "Airwin.h"

namespace chimera
{
struct FXInfo
{
    double sr = 48000.0; float bpm = 120.f; double ppq = 0.0; bool playing = false;
    // notes, sample by sample (bit 0: a note is held, bit 1: a note starts here): all notes for the shared chains,
    // the note itself for a per-note copy. nullptr when nothing tells
    const uint8_t* gate = nullptr;
    // the pitch of the note (2.10): a per-note copy hears its own note (with its bend), the shared chains the newest
    // note still sounding. 0: none yet
    float noteHz = 0.f;
};

// ---------------------------------------------------------------- building blocks
struct DelayLine
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    void prepare (int maxSamples)
    {
        int n = 1; while (n < maxSamples + 4) n <<= 1;
        buf.assign ((size_t) n, 0.f); mask = n - 1; w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.f); }
    inline void push (float x) noexcept { buf[(size_t) w] = x; w = (w + 1) & mask; }
    inline float tap (int d) const noexcept { return buf[(size_t) ((w - 1 - d) & mask)]; }
    inline float tapCubic (float d) const noexcept
    {
        const int i = (int) d; const float f = d - (float) i;
        const float xm1 = tap (i - 1), x0 = tap (i), x1 = tap (i + 1), x2 = tap (i + 2);
        return hermite (xm1, x0, x1, x2, f);
    }
    inline float tapLinear (float d) const noexcept
    {
        const int i = (int) d; const float f = d - (float) i;
        return tap (i) + (tap (i + 1) - tap (i)) * f;
    }
};

struct OnePole
{
    float z = 0.f, a = 0.f;
    void setLP (float hz, float sr) noexcept { a = std::exp (-kTwoPi * hz / sr); }
    inline float lp (float x) noexcept { z = x + a * (z - x); return z; }
    inline float hp (float x) noexcept { return x - lp (x); }
};

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() noexcept { z1 = z2 = 0.f; }
    void setLP (float f, float q, float sr) noexcept;
    void setHP (float f, float q, float sr) noexcept;
    void setPeak (float f, float q, float db, float sr) noexcept;
    void setLowShelf (float f, float db, float sr) noexcept;
    void setHighShelf (float f, float db, float sr) noexcept;
};

struct Allpass
{
    DelayLine d; int len = 1; float g = 0.5f;
    void prepare (int maxLen) { d.prepare (maxLen); }
    inline float process (float x) noexcept
    {
        const float v = d.tap (len - 1);
        const float u = x + g * v;
        d.push (u);
        return v - g * u;
    }
    inline float processMod (float x, float delay) noexcept
    {
        const float v = d.tapCubic (juce::jmax (1.f, delay - 1.f));      // 2.14: cubic
        const float u = x + g * v;
        d.push (u);
        return v - g * u;
    }
};

// Granular pitch shifter (two crossfaded taps) used by shimmer
struct PitchShifter
{
    DelayLine d; float phase = 0.f, ratio = 2.f, window = 2048.f;
    void prepare (int maxLen) { d.prepare (maxLen); }
    inline float process (float x) noexcept
    {
        d.push (x);
        phase += (1.f - ratio) / window;
        phase -= std::floor (phase);
        const float p2 = wrapPhase (phase + 0.5f);
        const float a = d.tapCubic (2.f + phase * window), b = d.tapCubic (2.f + p2 * window);     // 2.14: cubic
        const float ga = std::sin (kPi * phase), gb = std::sin (kPi * p2);
        return a * ga + b * gb;
    }
};

// ---------------------------------------------------------------- effects
class FXUnit
{
public:
    virtual ~FXUnit() = default;
    virtual void prepare (double sr, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept = 0;
    // buffered bypass: the effect keeps running while its slot is off (v.on false): the dry sound passes, nothing
    // new goes in, what is inside rings out
    virtual bool trails (const FXParams&) const noexcept { return false; }
    // effects with their own random wobble: the same seed makes two units wobble alike
    virtual void seed (uint32_t) noexcept {}
    // 2.13: how long nothing may go in and nothing come out before the unit sleeps (stops being computed until
    // something comes in again). Longer for anything that can stay quiet and then sound again on its own (echoes)
    virtual double sleepAfter (const FXParams&) const noexcept { return 2.5; }
    int type = FXEmpty;
    float trimIn = 1.f, trimOut = 1.f;    // real(ish) gear (2.9): the IN / OUT trims as they are now (ramped)
    // 2.12.2: prepare for a block size and remember it: the rack never hands the unit more at once (a host that sends
    // a bigger block than it announced used to overrun the drive's / tape's oversampling buffers)
    void prepareFor (double s, int block) { prepare (s, block); maxChunk = juce::jmax (1, block); }
    int maxChunk = 2048;
protected:
    double sr = 48000.0;
};

class DriveFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
    float dcL = 0, dcR = 0, holdL = 0, holdR = 0, holdCount = 0;
    OnePole toneL, toneR;
    float mixS = 1.f;
    // 2.12: the Airwindows characters
    aw::Pafnuty paf;
    std::array<aw::Huge, 2> huge;
    std::array<aw::Creature, 2> creature;
};

class ChorusFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    DelayLine dl, dr;
    float ph = 0.f, ph2 = 0.f;
    float fbL = 0.f, fbR = 0.f;
    aw::TakeCare care;                 // 2.12: TAKE CARE
    bool careWas = false;
};

class PhaserFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    std::array<std::array<float, 12>, 2> z {};
    float ph = 0.f, fbL = 0.f, fbR = 0.f;
};

class EqFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    std::array<std::array<Biquad, 5>, 2> bq;
    std::array<float, 10> last {};
};

// what the compressor display shows (written by the audio thread, read by the UI)
struct CompMeter
{
    static constexpr int kHist = 256;            // ~ 4 s of 15 ms steps
    std::array<std::atomic<float>, kHist> gr {}, in {}, out {};
    std::atomic<int> write { 0 };
    std::atomic<float> grNow { 0.f }, inNow { -90.f }, outNow { -90.f };
};

class CompFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override { env = 0.f; gr = 0.f; butter.reset(); }
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    float gainReductionDb() const noexcept { return gr; }
    CompMeter meter;
private:
    float env = 0.f, gr = 0.f;
    float accIn = -90.f, accOut = -90.f, accGr = 0.f;
    int accCount = 0, accLen = 720;
    aw::ButterComp butter;             // 2.12: BUTTER
    int lastChar = -1;
};

class DelayFX : public FXUnit
{
public:
    double sleepAfter (const FXParams&) const noexcept override { return 5.0; }   // 2.13: echoes up to 4 s after the last thing went in
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    DelayLine dl, dr;
    float tL = 0.f, tR = 0.f;   // smoothed delay times (samples)
    Biquad hpL, hpR, lpL, lpR;
    std::array<Allpass, 4> apL, apR;
    float lfo = 0.f, wowPhase = 0.f, drift = 0.f, driftTarget = 0.f;
    float duckEnv = 0.f;
    Rng rng { 0xDE1A };
    float lastLow = -1, lastHigh = -1;
};

class ReverbFX : public FXUnit
{
public:
    static constexpr int kLines = 16;
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    DelayLine preL, preR;
    std::array<Allpass, 8> inL, inR;
    std::array<DelayLine, kLines> lines;
    std::array<Allpass, kLines> lineAP;
    std::array<float, kLines> baseLen {}, len {}, lpState {}, loState {}, gain {}, lpCoef {}, loGain {};
    std::array<float, kLines> modPhase {}, modRate {}, randCur {}, randTarget {};
    DelayLine erL, erR;
    PitchShifter shimL, shimR;
    OnePole shimLP, shimLPR, shimHP, shimHPR;
    Biquad inLoL, inLoR, inHiL, inHiR;
    float shimFbL = 0.f, shimFbR = 0.f, duckEnv = 0.f;
    int lastMode = -1;
    float lastSize = -1.f, lastLow = -1.f, lastHigh = -1.f;
    Rng rng { 0x8EEB };
    void configure (int mode, float size, float diffusion);
};

// A tank of up to three springs (dispersive allpass chains in feedback loops): mono in, stereo wet out.
// Used by the spring reverb and by the reverb of JURAND KOSMOS ECHO.
struct SpringTank
{
    static constexpr int kSprings = 3, kMaxStages = 120, kMaxK = 16, kHfStages = 48;
    struct Settings { float decay = 2.5f, tension = 0.5f, length = 0.5f, tone = 0.5f, drip = 0.5f, width = 0.7f; int count = 3; };
    void prepare (double s);
    void reset();
    void configure (const Settings& st) noexcept;          // once per block
    void process (float x, float& wl, float& wr) noexcept;  // x: the drive's output
    float toneHz = 2000.f;
    void seed (uint32_t s) noexcept { rng.setSeed (s); }
private:
    struct Spring
    {
        std::vector<float> ap;                 // kMaxStages * kMaxK states
        std::array<float, kHfStages> hf {};
        DelayLine loop, loopHf;
        float fb = 0.f, fbHf = 0.f;
        OnePole lp, lpHf;
        Biquad bp;
        float modPh = 0.f;
        float detune = 1.f, pan = 0.f;
        float env = 0.f, gain = 1.f;           // 2.15: its level, and what evens it with the others
    };
    std::array<Spring, kSprings> springs;
    double sr = 48000.0;
    int K = 8, pos = 0, count = 3, stages = 80;
    float a = 0.6f, length = 0.5f, width = 0.7f;
    float envA = 1e-4f, gainA = 1e-3f;
    int evenCount = 0;
    Rng rng { 0x5921 };
};

class SpringFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    SpringTank tank;
    Biquad preHP, preLP;
};

class TapeFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
private:
    struct Hyst
    {
        float M = 0.f, Hprev = 0.f, dHprev = 0.f;
        float process (float H, float Ms, float a, float alpha, float k, float c) noexcept;
    };
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
    std::array<Hyst, 2> hy;
    std::array<Biquad, 2> preEmph, deEmph, bump, loss1, loss2, hissF;
    float dcX[2] = { 0.f, 0.f }, dcY[2] = { 0.f, 0.f };   // 2.15: the playback head hears change, not DC (the remanence stays on the tape)
    DelayLine wowL, wowR;
    float wowPh = 0.f, flPh = 0.f, flPh2 = 0.f, wowRand = 0.f, wowRandT = 0.f;
    float dropEnv = 1.f, dropTarget = 1.f; int dropTimer = 0;
    Rng rng { 0x7A9E };
    int lastSpeed = -1; float lastTone = -9.f, lastBump = -1.f, lastAge = -1.f;
    aw::ToTape9 tt9;                   // 2.12: the second machine
    int lastModel = -1;
    void ageAndHiss (float& l, float& r, float age, float hissG) noexcept;
};

// 2.14: the limiter after Signalsmith's design (signalsmith-dsp, MIT): the gain each sample needs, held at its
// deepest over the look-ahead (O(1) peak hold), let go with a release, and smoothed by a stack of box filters as long as
// the look-ahead - so the gain is down before every peak reaches it (no overshoot, nothing clipped) and moves without
// following the waveform (the 2.13 one rode each cycle of a bass note: distortion)
class LimiterFX
{
public:
    LimiterFX();
    ~LimiterFX();
    void prepare (double s);
    void process (float* L, float* R, int n) noexcept;
    float gainReductionDb() const noexcept { return grDb.load (std::memory_order_relaxed); }   // the last block's deepest, <= 0
    static inline bool as213 = false;                              // tests: the 2.13 limiter
private:
    std::atomic<float> grDb { 0.f };
    DelayLine dl, dr;
    int look = 64;
    float gain = 1.f, rel = 0.9995f, held = 1.f;
    std::vector<float> peakBuf;
    int pbPos = 0;
    struct Env;
    std::unique_ptr<Env> env;
};

// one effect for one chunk: switching on / off with a ~10 ms crossfade, a clean start, trails (from the świeżo rack).
// w: how far it is switched in (0..1), trailing: it kept running through a buffered bypass
void runSlot (FXUnit* u, float& w, bool& trailing, float* l, float* r, int n, FXParams fp, const FXInfo& info,
              bool on, float* dryL, float* dryR) noexcept;
std::unique_ptr<FXUnit> makeFX (int type);

} // namespace chimera
