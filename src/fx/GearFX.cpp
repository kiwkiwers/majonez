#include "GearFX.h"

namespace chimera
{
namespace
{
// discrete two-transistor input preamp: lots of headroom, a touch of asymmetry
inline float preampStage (float u) noexcept { return 3.f * std::tanh ((u + 0.05f) * (1.f / 3.f)) - 0.0499954f; }
// the BBD runs from 5 V: it saturates (softly, slightly lopsided) around 1.0 in these units
inline float bbdStage (float b) noexcept { return std::tanh (b + 0.1f) - 0.0996680f; }
// output stage: clean up to +6 dB, then rounds off
inline float outputStage (float x) noexcept
{
    const float a = std::abs (x);
    if (a < 2.f) return x;
    return std::copysign (2.f + 2.f * std::tanh ((a - 2.f) * 0.5f), x);
}
} // namespace

SwampFX::SwampFX()
{
    // every box has its own microcontroller: two SWAMPs never wobble in step
    static std::atomic<uint32_t> boxes { 0 };
    uint32_t h = 0x9e3779b9u * (boxes.fetch_add (1) + 1u);
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    rng = h | 1u;
    noiseRng = (h * 2654435761u) | 1u;
}

void SwampFX::prepare (double s, int)
{
    sr = s;
    const int maxD = (int) std::ceil (kMaxDelayMs * 0.001 * sr) + 8;
    for (int c = 0; c < 2; ++c)
    {
        bbd[c].prepare (maxD);
        antiAlias[c].setLP (6500.f, 0.707f, (float) sr);    // filter in front of the bucket brigade
        inHP[c].setLP (16.f, (float) sr);                   // coupling capacitors
        outHP[c].setLP (10.f, (float) sr);
    }
    traceRate.store ((float) (sr / kTraceHop));
    reset();
}

void SwampFX::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        bbd[c].clear(); antiAlias[c].reset();
        inHP[c].z = outHP[c].z = 0.f;
        lpS1[c] = lpS2[c] = 0.f;
    }
    level = 0.5f; rc1 = rc2 = 0.5f; countdown = 0.0;
    env = 0.f; cutoff = 850.f; g = 0.05f;
    primed = false; hop = 0;
    for (int i = 0; i < kTrace; ++i) { traceStep[(size_t) i].store (0.5f); traceDelay[(size_t) i].store (kMaxDelayMs); traceCutoff[(size_t) i].store (850.f); }
}

void SwampFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const float fs = (float) sr;
    const float rate = juce::jmax (0.01f, v.get (SwmP::Rate));
    const float dampS = juce::jmax (0.0005f, v.get (SwmP::Damp) * 0.001f);
    const float depth = clamp01 (v.get (SwmP::Depth));
    const float lpg = clamp01 (v.get (SwmP::Lpg));
    const float mix = clamp01 (v.get (SwmP::Mix));
    const float volDb = v.get (SwmP::Volume);
    const float rest = v.get (SwmP::LpgAdjust);
    // BOOST adds 6 dB in the preamp, PAD takes 6 dB off; as shipped with PAD on (line level) the gain is unity
    const float inGain = dbToGain ((v.on (SwmP::Boost) ? 6.f : 0.f) - (v.on (SwmP::Pad) ? 6.f : 0.f));
    const float vol = volDb <= -59.9f ? 0.f : dbToGain (volDb);

    // DAMP: two RC poles. DEPTH: how far the staircase pushes the clock VCO (clock = base * (1 + swing * level))
    const float aRC = 1.f - std::exp (-1.f / (dampS * fs));
    const float swing = 2.f * depth * depth;
    const float dMax = kMaxDelayMs * 0.001f * fs;
    // envelope detector: rectifier gain set by LPG, a diode threshold, fast attack and slow recovery
    const float detGain = 8.f * lpg * lpg;
    const float aAtt = 1.f - std::exp (-1.f / (0.0012f * fs)), aRel = 1.f - std::exp (-1.f / (0.15f * fs));
    const float aSm = 1.f - std::exp (-1.f / (0.005f * fs));
    const float stepPerSample = rate / fs;
    const float k = 1.f / 0.6f;            // the OTA low-pass: two poles, no resonance
    const float fMax = juce::jmin (16000.f, 0.45f * fs);
    if (! primed) { sIn = inGain; sMix = mix; sVol = vol; primed = true; }

    float a1 = 0.f, a2 = 0.f, a3 = 0.f;
    auto coeffs = [&] {
        g = std::tan (kPi * juce::jlimit (20.f, fMax, cutoff) / fs);
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    };
    coeffs();

    for (int i = 0; i < n; ++i)
    {
        sIn += (inGain - sIn) * aSm; sMix += (mix - sMix) * aSm; sVol += (vol - sVol) * aSm;

        // the microcontroller: a new random level at random intervals; RATE runs its clock
        countdown -= stepPerSample;
        if (countdown <= 0.0) { level = rand01(); countdown += 0.25 + 1.5 * (double) rand01(); }
        rc1 += (level - rc1) * aRC;
        rc2 += (rc1 - rc2) * aRC;
        const float delay = dMax / (1.f + swing * rc2);

        float* io[2] = { L + i, R + i };
        float u[2];
        float peak = 0.f;
        for (int c = 0; c < 2; ++c)
        {
            u[c] = preampStage (inHP[c].hp (*io[c] * sIn));
            peak = juce::jmax (peak, std::abs (u[c]));
        }
        const float e = juce::jmax (0.f, detGain * peak - 0.25f);
        env += (e - env) * (e > env ? aAtt : aRel);
        cutoff = rest + 12000.f * env;
        if ((i & 3) == 0) coeffs();

        for (int c = 0; c < 2; ++c)
        {
            bbd[c].push (bbdStage (antiAlias[c].process (u[c])));
            const float wet = bbd[c].tapCubic (delay);         // 2.13: no BBD hiss (it hissed with nothing going in)
            // OTA low-pass (topology-preserving SVF); the OTA's input stage rounds off big swings
            const float x = 2.5f * std::tanh (wet * 0.4f);
            const float v3 = x - lpS2[c];
            const float v1 = a1 * lpS1[c] + a2 * v3;
            const float v2 = lpS2[c] + a2 * lpS1[c] + a3 * v3;
            lpS1[c] = 2.f * v1 - lpS1[c];
            lpS2[c] = 2.f * v2 - lpS2[c];
            const float out = (u[c] + (v2 - u[c]) * sMix) * sVol;
            *io[c] = outputStage (outHP[c].hp (out));
        }

        if (++hop >= kTraceHop)
        {
            hop = 0;
            const int w = traceWrite.load (std::memory_order_relaxed);
            traceStep[(size_t) w].store (level, std::memory_order_relaxed);
            traceDelay[(size_t) w].store (delay / fs * 1000.f, std::memory_order_relaxed);
            traceCutoff[(size_t) w].store (juce::jlimit (20.f, fMax, cutoff), std::memory_order_relaxed);
            traceWrite.store ((w + 1) % kTrace, std::memory_order_release);
        }
    }
}

//==============================================================================
// PRZYJĄŁEM, ODBIÓR
namespace
{
// JFET common-source stage: unity for small signals, rounds off sooner on one side than the other
inline float jfetStage (float v) noexcept { return (std::tanh (0.9f * v + 0.2f) - 0.19737532f) * (1.f / 0.864939f); }
inline float opampStage (float w) noexcept { return 1.5f * std::tanh (w * (1.f / 1.5f)); }
}

OverFX::OverFX()
{
    static std::atomic<uint32_t> radios { 0 };
    uint32_t h = 0x85ebca6bu * (radios.fetch_add (1) + 7u);
    h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    radio[0].seed (h); radio[1].seed (h * 2654435761u + 1u);
    nrng = h | 1u;
}

float OverFX::tuneToHz (float dial, int range) noexcept
{
    // wide at the ends, finer in the middle: the station sits at noon
    const float u = juce::jlimit (-1.f, 1.f, dial / 5.f - 1.f);
    const float halfSpan = range > 0 ? 5.f : 3.f;              // octaves either side of the carrier
    return (float) FmRadio::kCarrier * std::exp2 (halfSpan * (0.6f * u + 0.4f * u * u * u));
}

float OverFX::shiftToHz (float shift) noexcept { return 12000.f * std::pow (150.f / 12000.f, clamp01 (shift)); }

void OverFX::prepare (double s, int)
{
    sr = s;
    const float fs = (float) sr;
    for (int c = 0; c < 2; ++c)
    {
        radio[c].prepare (sr);
        bpHi[c].setHP (60.f, 0.707f, fs); bpLo[c].setLP (9000.f, 0.707f, fs);     // the fixed band-pass
        vHi[c].setHP (300.f, 0.707f, fs); vLo[c].setLP (3000.f, 0.707f, fs);      // F: the voice filter
        inHP[c].setLP (12.f, fs); modHP[c].setLP (20.f, fs); outHP[c].setLP (15.f, fs);
    }
    reset();
}

void OverFX::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        radio[c].reset();
        for (auto* b : { &bpHi[c], &bpLo[c], &vHi[c], &vLo[c] }) b->reset();
        inHP[c].z = modHP[c].z = outHP[c].z = 0.f;
    }
    primed = false; hop = 0; hopSum = 0.f;
    keyEnv = 0.f; keyHold = 0.f; squelch = 1.f;
}

void OverFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const float fs = (float) sr;
    const int range = v.choice (OvrP::Range);
    const float tuneHz = tuneToHz (v.get (OvrP::Tune), range);
    const float loopHz = shiftToHz (v.get (OvrP::Shift));
    const float G = dbToGain (36.f * clamp01 (v.get (OvrP::Drive)));
    const float wetDb = v.get (OvrP::Wet), dryDb = v.get (OvrP::Dry);
    const float wet = wetDb <= -59.9f ? 0.f : dbToGain (wetDb), dry = dryDb <= -59.9f ? 0.f : dbToGain (dryDb);
    const float voice = v.choice (OvrP::Filter) > 0 ? 1.f : 0.f;
    const float noiseDb = v.get (OvrP::Noise);
    const float noise = noiseDb <= -59.9f ? 0.f : dbToGain (noiseDb);
    const float norm = (float) (2.0 * radio[0].vcoSpan / FmRadio::kDev);
    const float aT = 1.f - std::exp (-1.f / (0.02f * fs)), aS = 1.f - std::exp (-1.f / (0.005f * fs));
    // the squelch: opens in ~1 ms when you play, holds 40 ms, then lets the radio's own sound back in over ~0.3 s
    const float aKeyA = 1.f - std::exp (-1.f / (0.001f * fs)), aKeyR = 1.f - std::exp (-1.f / (0.3f * fs));
    const float holdLen = 0.04f * fs;
    if (! primed) { sTune = tuneHz; sLoop = loopHz; sG = G; sWet = wet; sDry = dry; sVoice = voice; sNoise = noise; primed = true; }

    for (int i = 0; i < n; ++i)
    {
        sTune += (tuneHz - sTune) * aT; sLoop += (loopHz - sLoop) * aT;
        sG += (G - sG) * aS; sWet += (wet - sWet) * aS; sDry += (dry - sDry) * aS; sVoice += (voice - sVoice) * aS;
        sNoise += (noise - sNoise) * aS;
        float* io[2] = { L + i, R + i };
        // is there a signal going in? (-66 dBFS closed .. -50 dBFS fully open, after DRIVE)
        {
            const float in = juce::jmax (std::abs (*io[0]), std::abs (*io[1])) * sG;
            const float open = clamp01 ((gainToDb (in) + 66.f) * (1.f / 16.f));
            if (open >= keyEnv) { keyEnv += (open - keyEnv) * aKeyA; keyHold = holdLen; }
            else if (keyHold > 0.f) keyHold -= 1.f;
            else keyEnv += (open - keyEnv) * aKeyR;
            // between notes the receiver's own sound is scaled by NOISE, under the notes it is the signal
            squelch = keyEnv + sNoise * (1.f - keyEnv);
        }
        float level = 0.f;
        for (int c = 0; c < 2; ++c)
        {
            // JFET preamp (its own hiss rises with the gain, and with NOISE)
            const float pre = jfetStage ((inHP[c].hp (*io[c]) + hiss() * 2e-5f * sNoise) * sG);
            // the radio: transmit, receive, take the loop voltage as audio
            radio[c].tuneHz = sTune; radio[c].loopHz = sLoop; radio[c].noise = 0.0012 * (double) sNoise;
            const float loopV = (float) radio[c].process (modHP[c].hp (pre));
            float w = -outHP[c].hp (loopV) * norm;
            w = bpLo[c].process (bpHi[c].process (w));
            const float voiced = vLo[c].process (vHi[c].process (w));
            w = opampStage (w + (voiced - w) * sVoice) * squelch;
            level = juce::jmax (level, std::abs (w));
            *io[c] = w * sWet + pre * sDry;
        }
        hopSum = juce::jmax (hopSum, level);
        if (++hop >= kTraceHop)
        {
            hop = 0;
            const double fA = radio[0].carrierNow(), fD = radio[0].receiverNow();
            float q = 0.f;
            for (double k : { 1.0 / 3.0, 1.0, 3.0 }) q = juce::jmax (q, (float) std::exp (-std::abs (fD / (k * fA) - 1.0) / 0.02));
            parkedHz.store (sTune, std::memory_order_relaxed);
            receiverHz.store ((float) fD, std::memory_order_relaxed);
            carrierHz.store ((float) fA, std::memory_order_relaxed);
            signal.store (q, std::memory_order_relaxed);
            const int w = traceWrite.load (std::memory_order_relaxed);
            traceLevel[(size_t) w].store (hopSum, std::memory_order_relaxed);
            traceSignal[(size_t) w].store (q, std::memory_order_relaxed);
            traceWrite.store ((w + 1) % kTrace, std::memory_order_release);
            hopSum = 0.f;
        }
    }
}
} // namespace chimera
