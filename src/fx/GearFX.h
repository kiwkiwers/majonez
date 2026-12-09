#pragma once
#include "Effects.h"
#include "FmRadio.h"

namespace chimera
{
// "real(ish) gear": effects modelled on existing hardware, with that hardware's controls and quirks.

// BAGNO (2.1 - 2.4: SWAMP), after the Fairfield Circuitry Shallow Water (k-field modulator). The signal path follows the pedal:
//   input preamp (BOOST / PAD jumpers) -> anti-alias low-pass -> bucket brigade delay (V3207-style, 1024
//   stages, clocked by a VCO) -> low pass gate (OTA low-pass whose cutoff follows an envelope detector with a
//   diode threshold; LPG ADJUST sets where it rests) -> MIX with the dry signal -> VOLUME.
// The VCO is driven by a microcontroller's pseudo-random staircase: new random levels at random intervals
// (RATE), smoothed by a two-pole RC "integrator" (DAMP) and scaled by DEPTH. Stereo runs as two linked pedals:
// one modulation and one envelope, two delay lines.
class SwampFX : public FXUnit
{
public:
    SwampFX();
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;

    // what the UI draws: the microcontroller's staircase, the delay time that reaches the BBD and the gate's
    // cutoff, one point every kTraceHop samples
    static constexpr int kTrace = 1024, kTraceHop = 128;
    std::array<std::atomic<float>, kTrace> traceStep {}, traceDelay {}, traceCutoff {};
    std::atomic<int> traceWrite { 0 };
    std::atomic<float> traceRate { 375.f };           // points per second
    static constexpr float kMinDelayMs = 1.7f, kMaxDelayMs = 5.12f;

private:
    // pseudo-random generator (the microcontroller)
    uint32_t rng = 0x9e3779b9u, noiseRng = 0x2545f491u;
    float level = 0.f;            // current random level 0..1
    double countdown = 0.0;       // samples to the next random step
    // DAMP: two RC poles
    float rc1 = 0.f, rc2 = 0.f;
    // bucket brigade
    DelayLine bbd[2];
    Biquad antiAlias[2];
    // low pass gate
    float env = 0.f, cutoff = 850.f;
    float lpS1[2] {}, lpS2[2] {};
    float g = 0.05f;
    // coupling caps
    OnePole inHP[2], outHP[2];
    // smoothed controls
    float sIn = 1.f, sMix = 1.f, sVol = 1.f;
    bool primed = false;
    int hop = 0;

    inline float rand01() noexcept
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng >> 8) * (1.f / 16777216.f);
    }
    inline float noise() noexcept
    {
        noiseRng ^= noiseRng << 13; noiseRng ^= noiseRng >> 17; noiseRng ^= noiseRng << 5;
        return (float) (int32_t) noiseRng * (1.f / 2147483648.f);
    }
};

// PRZYJĄŁEM, ODBIÓR (2.2 - 2.4: FUCK THAT, OVER), after the Fairfield Circuitry Roger That (FM demodulator).
// JFET preamp (DRIVE, on wet and dry) -> FM modulator -> PLL demodulator whose VCO you mistune (TUNE, R) and whose
// loop filter sets how accurately it tracks (SHIFT) -> a fixed band-pass, the F voice filter, a soft output stage
// -> WET (phase-inverted) and DRY. The pedal is mono; here each side gets its own radio.
// NOISE (not on the pedal) sets the radio's own sound: the circuit hiss (modulator noise and the JFET's) is scaled
// directly, and a squelch keyed by your playing scales whatever the receiver makes on its own between notes
// (the squeal of a mistuned receiver, crackle at the edge of lock). At noon the pedal is unchanged.
class OverFX : public FXUnit
{
public:
    OverFX();
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;

    // the receiver for the display: where TUNE parks it, where it really is, the carrier, how well it locks
    static constexpr int kTrace = 512, kTraceHop = 128;
    std::atomic<float> parkedHz { 20000.f }, receiverHz { 20000.f }, carrierHz { 20000.f }, signal { 1.f };
    std::array<std::atomic<float>, kTrace> traceLevel {}, traceSignal {};
    std::atomic<int> traceWrite { 0 };
    static float tuneToHz (float dial, int range) noexcept;      // TUNE (0..10) and R -> receiver free-run frequency
    static float shiftToHz (float shift) noexcept;              // SHIFT -> loop filter cutoff

private:
    FmRadio radio[2];
    Biquad bpHi[2], bpLo[2], vHi[2], vLo[2];
    OnePole inHP[2], modHP[2], outHP[2];
    float sTune = 20000.f, sLoop = 3000.f, sG = 1.f, sWet = 1.f, sDry = 0.f, sVoice = 0.f, sNoise = 1.f;
    float keyEnv = 0.f, keyHold = 0.f, squelch = 1.f;    // NOISE: is anyone talking?
    bool primed = false;
    uint32_t nrng = 0x6d2b79f5u;
    int hop = 0;
    float hopSum = 0.f;
    inline float hiss() noexcept
    {
        nrng ^= nrng << 13; nrng ^= nrng >> 17; nrng ^= nrng << 5;
        return (float) (int32_t) nrng * (1.f / 2147483648.f);
    }
};
// JURAND KOSMOS ECHO, after the Roland RE-201 Space Echo (service notes 1978, operator's manual 1982).
// The signal path follows the block diagram:
//   input jack (INSTRUMENT with its volume, or FROM PA: fixed level, echo and reverb only)
//   -> mic amp -> recording pre-amp (+ INTENSITY x the playback, the feedback) -> recording amp (pre-emphasis,
//   VR11 recording current) -> the tape (saturation set by VR21 bias, wavelength losses) -> record head
//   the tape is a loop running past the record head and three playback heads at fixed distances; the motor's
//   speed (REPEAT RATE, with inertia, wow and flutter) sets how long the tape takes from head to head. The model
//   keeps the tape position of every recorded sample, so a speed change bends what is already on the tape
//   until the tape recorded at the new speed reaches the heads, as on the machine
//   -> MODE SELECTOR (which heads) -> playback pre-amp (gap and spacing losses that follow the tape speed, the
//   head bump) -> INTENSITY back to the recording pre-amp, and ECHO VOLUME -> BASS / TREBLE (the echo only)
//   the dry input also drives three springs (REVERB VOLUME, modes 5 - 12)
//   -> output buffer -> the OUTPUT level switch.
// No hiss, no hum. Stereo runs as two machines on one motor.
class JurandFX : public FXUnit
{
public:
    double sleepAfter (const FXParams&) const noexcept override { return 40.0; }   // 2.13: the sound on sound loop comes round after up to 35 s
    JurandFX();
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    void seed (uint32_t s) noexcept override { rng.setSeed (s | 1u); tank.seed (s * 2654435761u + 7u); }

    // where the playback heads are: seconds of tape from the record head at the middle speed (measured on a
    // real machine: head 1 69 - 177 ms, head 2 131 - 337 ms, head 3 189 - 489 ms across REPEAT RATE)
    static constexpr float kHead[3] = { 0.1105f, 0.2101f, 0.3040f };
    static constexpr float kSpeedMin = 0.625f, kSpeedMax = 1.6f;     // REPEAT RATE 0 and 10
    static float rateToSpeed (float dial) noexcept { return kSpeedMin + (kSpeedMax - kSpeedMin) * clamp01 (dial / 10.f); }
    static int headsOf (int mode) noexcept;                    // MODE SELECTOR (0 - 11) -> bit per playback head
    static bool reverbOf (int mode) noexcept { return mode >= 4; }
    static float intensityGain (float dial, float adj) noexcept;  // INTENSITY -> feedback gain (loop gain 1 at the bump = runaway)
    static float syncSpeed (int mode, float beatsPerNote, float bpm) noexcept;   // SYNC: the speed that puts the longest head on the note

    // the faceplate's VU meter, the motor, the heads
    std::atomic<float> uiVu { -40.f }, uiSpeed { 1.f }, uiTapePos { 0.f };
    std::array<std::atomic<float>, 3> uiDelayMs {};
    std::atomic<bool> uiRunaway { false };

    // 2.10: the second machine, after the Roland RE-301 Chorus Echo (service notes 1979). Its heads sit closer
    // (40 / 80 / 210 ms at the fastest, 130 / 260 / 720 ms at the slowest), a fourth head a whole loop away (10 -
    // 35 s) plays back in sound on sound, when the erase head stops and every pass records on top of the last.
    // The chorus is a bucket brigade line (2 - 12 ms with INTENSITY) on the direct sound, which drops a little when
    // it is on; its two LFOs are added to the motor's control too, so the echoes shimmer with it (besides the
    // motor's own slow sway "for a natural echo"). The tone works on everything; the springs hear the direct
    // sound and some of the echo.
    static constexpr float kHead301[3] = { 0.060f, 0.120f, 0.320f };
    static constexpr float kSos301 = 15.f;                    // the sound on sound head: a whole loop (at the middle speed)
    static constexpr float kSpeedMin301 = 0.4545f, kSpeedMax301 = 1.5f;
    static float rateToSpeed301 (float dial) noexcept { return kSpeedMin301 + (kSpeedMax301 - kSpeedMin301) * clamp01 (dial / 10.f); }
    static int headsOf301 (int mode) noexcept;                 // MODE (0 - 6) -> bit per playback head
    static float syncSpeed301 (int mode, float beatsPerNote, float bpm) noexcept;
    std::atomic<int> uiModel { 0 };
    std::atomic<float> uiSosMs { 15000.f }, uiChorusMs { 7.f };

private:
    struct Chan
    {
        Biquad emph, deemph, pb1, pb2, bump, lowCut, bass, treble;
        OnePole inHP, outHP, recLoss;
        float pb = 0.f;                   // the playback pre-amp's output (feedback and echo)
    };
    std::array<Chan, 2> ch;
    // the tape: what the record head wrote, and where on the tape each sample went
    std::vector<double> tapePos;
    std::array<std::vector<float>, 2> tape;
    int mask = 0;
    int64_t wpos = 0;
    double X = 0.0;                        // tape position at the record head (seconds of tape at the middle speed)
    std::array<int64_t, 3> rd {};          // per head: the newest sample at or before it
    // motor and transport
    float speed = 1.f, speedCmd = 1.f;
    float capPh = 0.f, rollPh = 0.f, loopPh = 0.f, wow = 0.f, wowV = 0.f, wowTarget = 0.f, wfFrom = 0.f, wfTo = 0.f;
    int wowCount = 0;
    bool tankIdle = false;
    Rng rng { 0x5e4c0u };
    // springs
    SpringTank tank;
    Biquad revHP, revLP;
    // smoothed controls
    float sIn = 1.f, sDry = 1.f, sEcho = 0.7f, sRev = 0.f, sOut = 1.f, sFb = 0.f, sRec = 1.f, sCancel = 1.f;
    float filterSpeed = -1.f, filterHf = -1.f, toneBass = -99.f, toneTreble = -99.f;
    float vuEnv = 0.f, fbEnv = 0.f;
    int uiHop = 0;
    int64_t quietSamples = 0;                   // 2.13: how long nothing has come in (RUN ON off: a runaway dies away)
    float fbTarget (float fbT, const float* L, const float* R, int n, bool runOn) noexcept;
    bool primed = false;
    void setTapeFilters (float s, float hf, float bias) noexcept;
    float dropout (double q, int tapeKind) const noexcept;   // a worn tape's level at tape position q (the loop repeats)
    // the RE-301
    void process301 (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept;
    void seekHeads (const float* head) noexcept;            // the heads moved (the other machine): find them on the tape again
    int lastModel = -1;
    static constexpr int kSosCells = 24000;                 // the sound on sound loop, by tape position: cells per second of tape
    std::array<std::vector<float>, 2> sosTape;
    int sosMask = 0;
    int64_t sosW = 0;
    double sosPrevC = 0.0;
    float sosPrev[2] {};
    std::array<std::vector<float>, 2> choBuf;
    int choMask = 0, choW = 0;
    Biquad choPre[2][2], choPost[2][2], sosPb[2], toneLo[2], toneHi[2];
    float choPh1 = 0.f, choPh2 = 0.f, motorPh = 0.f;
    float sChorus = 0.f, sSos = 0.f, sDirect = 1.f, sChoDelay = 7.f;
    float tone301Bass = -99.f, tone301Treble = -99.f, sosCut = -1.f;
};

// GOŃ ROZKOSZ RZYMSKICH ŁAŹNI, after the Chase Bliss Thermae (manual 2022). Four MN3005 bucket brigade chips
// in series (16384 stages) under digital control: the clock sets the delay (8192 clock periods), and when the
// clock jumps, everything already in the chips comes out faster or slower - higher or lower - while new notes
// echo as played ("time shifting"). The sequencer steps the clock through the INT 1 / INT 2 intervals (INT 2
// counted from INT 1, the base step always on, each step held for its note toggle), GLIDE slides between steps.
// The chips are simulated clock tick by clock tick: the input is sampled at the clock (aliasing when it runs
// slow), the buckets lose a little at every transfer (darker at slow clocks), the output is held between ticks
// and filtered. The resonant LPF sits in the loop with REGEN; HOLD runs it away. Modulation mode, ramping /
// bounce, slowdown, step mode and trails follow the dip switches. Stereo runs as two lines on one clock.
class GonFX : public FXUnit
{
public:
    double sleepAfter (const FXParams&) const noexcept override { return 5.0; }   // 2.13: repeats
    GonFX();
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    bool trails (const FXParams& v) const noexcept override;
    void seed (uint32_t s) noexcept override { rng.setSeed (s | 1u); }

    static constexpr int kBuckets = 8192;                      // delay = kBuckets clock periods
    static constexpr float kMinDelay = 0.008f, kMaxDelay = 60.f;
    static float intervalRatio (int position) noexcept;        // INT knob (0 - 10, 5 = off) -> clock ratio
    static float noteFraction (int toggle) noexcept { return toggle == 0 ? 1.f : (toggle == 1 ? 0.75f : 0.5f); }
    struct Steps { int count = 1; std::array<float, 3> delay {}, length {}; std::array<int, 3> which {}; };   // which: 0 base, 1 INT 1, 2 INT 2
    static Steps sequence (float pulse, int int1, int int2, int t1, int t2, int t3) noexcept;   // pulse: one tap (s)

    // the faceplate: where the sequence is, the delay time and the clock, the ramp
    std::atomic<int> uiStep { 0 }, uiSteps { 1 }, uiWhich { 0 };
    std::atomic<float> uiDelayMs { 500.f }, uiClockHz { 16384.f }, uiRamp { 0.f }, uiLevel { 0.f };
    static constexpr int kTrace = 240;
    std::array<std::atomic<float>, kTrace> traceDelay {};
    std::atomic<int> traceWrite { 0 };

private:
    struct Line
    {
        std::vector<float> fifo;
        int pos = 0;
        float held = 0.f, cti = 0.f, uPrev = 0.f, wetPrev = 0.f;
        Biquad aa1, aa2, rc1, rc2;      // the fixed filters around the chips
        float s1 = 0.f, s2 = 0.f;       // the LPF knob's filter (state variable)
        OnePole inHP, outHP;
    };
    std::array<Line, 2> line;
    Rng rng { 0x7e57a11u };
    double tick = 0.0;
    float logDelay = -0.6931472f, incPrev = 0.f;
    int stepIdx = 0; double stepTime = 0.0; bool stepPrev = false, holdPrev = false;
    float ramp = 0.f; int rampDir = 1; uint32_t lastDips = 0xffffffffu;
    float lfoPh = 0.f, lfoGlitch = 0.f, lfoGlitchT = 0.f, lfoHeld = 0.f, lfoSm = 0.f; int glitchCount = 0;
    float sDry = 1.f, sWet = 0.f, sIn = 1.f, sRegen = 0.f, sCut = 4000.f;
    float g = 0.2f, svfK = 0.7f, a1 = 0.f, a2 = 0.f, a3 = 0.f;
    int traceHop = 0;
    bool primed = false;
};
} // namespace chimera
