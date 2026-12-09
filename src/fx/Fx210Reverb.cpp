// The ambient reverb (2.10): LINES after Ghost Note Audio's CloudSeedCore (MIT), GALACTIC and COSMOS after Airwindows
// Galactic and kCosmos (MIT, Chris Johnson). See Fx210.h.
#include "Fx210.h"

namespace chimera
{
namespace
{
// GALACTIC's twelve lengths (samples at 44.1 kHz, scaled by the size): three stages of four
const float kGalLen[AmbientFX::kGal] = { 3407.f, 1823.f, 859.f, 331.f,  4801.f, 2909.f, 1153.f, 461.f,  7607.f, 4217.f, 2269.f, 1597.f };
// COSMOS's grid (samples at 44.1 kHz): A..Y, five rows of five, "38 to 188 ms, a 1538 seat hall"
const float kCosLen[AmbientFX::kCos] = { 857.f, 1433.f, 1597.f, 1789.f, 1987.f,   373.f, 883.f, 1471.f, 1601.f, 1973.f,
                                         191.f, 397.f, 941.f, 1483.f, 1663.f,     149.f, 227.f, 593.f, 1061.f, 1549.f,
                                         137.f, 167.f, 313.f, 641.f, 1153.f };
// VERBITY's lengths (samples at its ~44.1 kHz rate, scaled by the size): five stages of five
const float kVerLen[AmbientFX::kVer] = { 5003.f, 4349.f, 3323.f, 2141.f, 677.f,     4951.f, 4157.f, 2791.f, 1811.f, 643.f,
                                         4919.f, 3929.f, 2767.f, 1733.f, 439.f,     4799.f, 3529.f, 2389.f, 1171.f, 349.f,
                                         4751.f, 3329.f, 2347.f, 787.f, 281.f };
constexpr float kGlide = 0.04f;          // lengths glide to a new size (per 8 samples)
// the left side runs the grid by rows, the right by columns (kCosmos)
inline int cosIdx (int side, int stage, int k) noexcept { return side == 0 ? 5 * stage + k : (4 - stage) + 5 * k; }
inline float rnd (int var, int c, int k, int salt) noexcept
{
    return hashUni ((uint32_t) var * 0x9E37u + (uint32_t) c * 0x51EDu + (uint32_t) k * 0x2C1Bu + (uint32_t) salt * 0x7F4A7C15u);
}
inline void householder4 (float* x) noexcept
{
    const float h = 0.5f * (x[0] + x[1] + x[2] + x[3]);
    for (int i = 0; i < 4; ++i) x[i] -= h;
}
inline void householder5 (float* x) noexcept
{
    const float h = 0.4f * (x[0] + x[1] + x[2] + x[3] + x[4]);
    for (int i = 0; i < 5; ++i) x[i] -= h;
}
inline float t60Gain (float seconds, float t60) noexcept { return std::pow (10.f, -3.f * seconds / juce::jmax (0.05f, t60)); }
inline float safe (float x) noexcept { return std::isfinite (x) ? juce::jlimit (-8.f, 8.f, x) : 0.f; }
} // namespace

float AmbientFX::onePoleFor (float t, float hz, float sr) noexcept
{
    if (t >= 0.9999f) return 0.f;
    t = juce::jmax (t, 0.02f);
    const float c = std::cos (kTwoPi * juce::jmin (hz, 0.45f * sr) / sr), t2 = t * t;
    const float B = (2.f * c * t2 - 2.f) / (1.f - t2);
    const float disc = juce::jmax (0.f, B * B - 4.f);
    return juce::jlimit (0.f, 0.995f, (-B - std::sqrt (disc)) * 0.5f);
}

void AmbientFX::ModAP::tick (float dt) noexcept
{
    ph += rate * dt; ph -= std::floor (ph);
    cur = juce::jmax (1.5f, cur + (base + depth * std::sin (kTwoPi * ph) - cur) * 0.5f);
}

void AmbientFX::prepare (double s, int)
{
    sr = s;
    const float fs = (float) s;
    for (int c = 0; c < 2; ++c)
    {
        pre[c].prepare ((int) (s * 0.52));
        auto& ch = lc[(size_t) c];
        ch.tapIn.prepare ((int) (s * 0.22));
        for (auto& a : ch.early) a.d.prepare ((int) (s * 0.045));
        for (auto& ln : ch.line)
        {
            ln.d.prepare ((int) (s * 0.62));
            for (auto& a : ln.ap) a.d.prepare ((int) (s * 0.04));
        }
        auto& g = gc[(size_t) c];
        for (int k = 0; k < kGal; ++k) g.d[(size_t) k].prepare ((int) (kGalLen[k] * 1.9f * 1.08f * fs / 44100.f) + 16);
        for (int k = 0; k < 4; ++k) g.in[(size_t) k].prepare ((int) (fs * 0.02f));
        g.vib.prepare ((int) (s * 0.02));
        auto& q = cc[(size_t) c];
        for (int k = 0; k < kCos; ++k)
        {
            q.a[(size_t) k].prepare ((int) (kCosLen[k] * 1.8f * fs / 44100.f + fs * 0.004f) + 16);
            q.e[(size_t) k].prepare ((int) (kCosLen[k] * 1.8f * fs / 44100.f) + 16);
        }
        auto& vq = vc[(size_t) c];
        for (int k = 0; k < kVer; ++k) vq.d[(size_t) k].prepare ((int) (kVerLen[k] * 1.08f) + 200);
        for (int k = 0; k < 4; ++k) vq.in[(size_t) k].prepare ((int) (fs * 0.02f));
    }
    verCycleEnd = juce::jlimit (1, 4, (int) std::floor (s / 44100.0));
    verLoA = std::exp (-kTwoPi * 250.f * (float) verCycleEnd / fs);
    loA = std::exp (-kTwoPi * 250.f / fs);
    reset();
}

void AmbientFX::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        pre[c].clear(); lowCut[c].reset(); highCut[c].reset();
        auto& ch = lc[(size_t) c];
        ch.tapIn.clear();
        for (auto& a : ch.early) a.d.clear();
        for (auto& ln : ch.line)
        {
            ln.d.clear(); ln.fb = 0.f; ln.lo.reset(); ln.hi.reset();
            for (auto& a : ln.ap) a.d.clear();
        }
        auto& g = gc[(size_t) c];
        for (auto& d : g.d) d.clear();
        g.vib.clear(); for (auto& a : g.in) a.d.clear(); g.fb.fill (0.f); g.lp.fill (0.f); g.lo.fill (0.f); g.iirOut = 0.f;
        auto& q = cc[(size_t) c];
        for (auto& d : q.a) d.clear();
        for (auto& d : q.e) d.clear();
        q.fb.fill (0.f); q.lp.fill (0.f); q.lo.fill (0.f);
        auto& vq = vc[(size_t) c];
        for (auto& d : vq.d) d.clear();
        for (auto& a : vq.in) a.d.clear();
        vq.fb.fill (0.f); vq.prev.fill (0.f); vq.lo.fill (0.f);
        vq.hp = vq.lp = vq.refPrev = vq.refNew = vq.early = 0.f;
    }
    verCycle = 0;
    bloomEnv = duckEnv = 0.f;
    lastEngine = lastVar = -1;
    lastSize = lastDecay = lastLow = lastHigh = -1.f;
}

void AmbientFX::build (int engine, int variation, float size) noexcept
{
    const float fs = (float) sr;
    const bool first = lastEngine != engine;
    if (engine == 0)
    {
        // the lines: 25 ms .. 400 ms (x 0.5 .. 1.5 each); in their loops four allpasses of 6 .. 36 ms (x 0.1 .. 1)
        const float lineMs = 25.f * std::pow (16.f, size);
        const float apMs = 6.f + 30.f * size, earlyMs = 8.f + 30.f * size, tapMs = 30.f + 170.f * size;
        for (int c = 0; c < 2; ++c)
        {
            auto& ch = lc[(size_t) c];
            for (int k = 0; k < kEarlyAP; ++k)
            {
                auto& a = ch.early[(size_t) k];
                a.base = juce::jmax (2.f, earlyMs * 0.001f * fs * std::pow (10.f, rnd (variation, c, k, 1)) * 0.1f);
                if (first) a.cur = a.base;
            }
            float sum2 = 0.f;
            for (int j = 0; j < kTaps; ++j)
            {
                const float pos = ((float) j + rnd (variation, c, j, 2)) / (float) kTaps;
                const float sign = rnd (variation, c, j, 3) < 0.5f ? -1.f : 1.f;
                ch.tapPos[(size_t) j] = juce::jmax (1.f, pos * tapMs * 0.001f * fs);
                ch.tapGain[(size_t) j] = sign * std::pow (10.f, (-20.f + 20.f * rnd (variation, c, j, 4)) / 20.f) * std::exp (-pos * 3.3f);
                sum2 += ch.tapGain[(size_t) j] * ch.tapGain[(size_t) j];
            }
            const float norm = 1.f / std::sqrt (juce::jmax (1e-6f, sum2));
            for (auto& gn : ch.tapGain) gn *= norm;
            for (int i = 0; i < kLines; ++i)
            {
                auto& ln = ch.line[(size_t) i];
                ln.base = (0.5f + rnd (variation, c, i, 5)) * lineMs * 0.001f * fs;
                if (first) ln.cur = ln.base;
                for (int k = 0; k < kLateAP; ++k)
                {
                    auto& a = ln.ap[(size_t) k];
                    a.base = juce::jmax (2.f, apMs * 0.001f * fs * std::pow (10.f, rnd (variation, c, i * kLateAP + k, 6)) * 0.1f);
                    if (first) a.cur = a.base;
                    a.ph = rnd (variation, c, i * kLateAP + k, 7);
                }
                ln.ph = rnd (variation, c, i, 8);
            }
        }
    }
    else if (engine == 1)
    {
        // the right side's lines a few percent off the left's (Galactic has them equal: here the two sides of a mono
        // sound part ways), and in front a few short allpasses (DIFFUSION) to soften the first echoes
        const float scale = (0.1f + 1.77f * size) * fs / 44100.f;
        static const float inMs[4] = { 4.7f, 3.6f, 2.9f, 1.9f };
        for (int c = 0; c < 2; ++c)
        {
            auto& g = gc[(size_t) c];
            for (int k = 0; k < kGal; ++k)
                g.len[(size_t) k] = juce::jmax (4.f, kGalLen[k] * scale * (c == 0 ? 1.f : 0.93f + 0.14f * rnd (variation, 1, k, 15)));
            for (int k = 0; k < 4; ++k) g.in[(size_t) k].len = juce::jmax (2, (int) (inMs[k] * (1.f + 0.5f * size) * (c == 0 ? 1.f : 1.13f) * 0.001f * fs));
        }
    }
    else if (engine == 2)
    {
        const float scale = (0.5f + 1.25f * size) * fs / 44100.f;
        for (int k = 0; k < kCos; ++k) cosLen[(size_t) k] = juce::jmax (4.f, kCosLen[k] * scale);
    }
    else
    {
        // Verbity2's room size: (size^2 * 0.9) + 0.1 of the longest lengths
        const float scale = size * size * 0.9f + 0.1f;
        static const float inMs[4] = { 3.1f, 2.3f, 1.7f, 1.1f };
        for (int k = 0; k < kVer; ++k) verLen[(size_t) k] = juce::jmax (4.f, std::floor (kVerLen[k] * scale));
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 4; ++k) vc[(size_t) c].in[(size_t) k].len = juce::jmax (2, (int) (inMs[k] * (1.f + size) * (c == 0 ? 1.f : 1.17f) * 0.001f * fs));
    }
}

void AmbientFX::decayFilters (int engine, float decay, float damp, float bass, bool freeze) noexcept
{
    const float fs = (float) sr;
    const float hiRatio = juce::jmax (0.08f, 1.f - 0.92f * damp);
    if (engine == 0)
    {
        for (int c = 0; c < 2; ++c)
            for (auto& ln : lc[(size_t) c].line)
            {
                float len = ln.base;
                for (auto& a : ln.ap) len += a.base;
                const float secs = len / fs;
                if (freeze) { ln.g = 1.f; ln.lo.setLowShelf (250.f, 0.f, fs); ln.hi.setHighShelf (2500.f, 0.f, fs); continue; }
                const float g = t60Gain (secs, decay);
                const float gHi = t60Gain (secs, decay * hiRatio), gLo = t60Gain (secs, decay * bass);
                ln.g = g;
                ln.lo.setLowShelf (250.f, juce::jlimit (-40.f, 20.f, gainToDb (gLo / g)), fs);
                ln.hi.setHighShelf (2500.f, juce::jlimit (-40.f, 0.f, gainToDb (gHi / g)), fs);
            }
        return;
    }
    // GALACTIC and COSMOS: one gain per pass, a one-pole for the highs, a low split for the bass
    float pass = 0.f;
    if (engine == 1) for (int s = 0; s < 3; ++s) { float m = 0.f; for (int k = 0; k < 4; ++k) m += gc[0].len[(size_t) (4 * s + k)] + gc[1].len[(size_t) (4 * s + k)]; pass += m * 0.125f; }
    else if (engine == 2) for (int k = 0; k < kCos; ++k) pass += cosLen[(size_t) k] * 0.2f;
    else for (int k = 0; k < kVer; ++k) pass += verLen[(size_t) k] * 0.2f * (float) verCycleEnd;
    const float secs = pass / fs;
    float g = 1.f, lpA = 0.f, loGain = 1.f;
    if (! freeze)
    {
        g = t60Gain (secs, decay);
        lpA = onePoleFor (t60Gain (secs, decay * hiRatio) / g, 4000.f, fs);
        loGain = juce::jmin (t60Gain (secs, decay * bass) / g, 0.9995f / g);
    }
    if (engine == 1) { galG = g; galLpA = lpA; galLoGain = loGain; }
    else if (engine == 2) { cosG = g; cosLpA = lpA; cosLoGain = loGain; }
    else { verG = g; verLoGain = loGain; }
}

void AmbientFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const float fs = (float) sr;
    const int engine = juce::jlimit (0, 3, v.choice (AmbP::Engine));
    const int variation = juce::jlimit (0, 7, v.choice (AmbP::Variation));
    const float size = v.get (AmbP::Size), decay = v.get (AmbP::Decay), damp = v.get (AmbP::Damp), bass = v.get (AmbP::Bass);
    const float diffusion = v.get (AmbP::Diffusion), early = v.get (AmbP::Early);
    const float modDepth = v.get (AmbP::ModDepth), modRate = v.get (AmbP::ModRate);
    const bool freeze = v.on (AmbP::Freeze);
    if (engine != lastEngine)
    {
        // another tank: start it empty
        for (int c = 0; c < 2; ++c)
        {
            for (auto& ln : lc[(size_t) c].line) { ln.d.clear(); for (auto& a : ln.ap) a.d.clear(); ln.lo.reset(); ln.hi.reset(); }
            for (auto& a : lc[(size_t) c].early) a.d.clear();
            for (auto& d : gc[(size_t) c].d) d.clear();
            for (auto& d : cc[(size_t) c].a) d.clear();
            for (auto& d : cc[(size_t) c].e) d.clear();
            gc[(size_t) c].fb.fill (0.f); cc[(size_t) c].fb.fill (0.f);
            for (auto& d : vc[(size_t) c].d) d.clear();
            vc[(size_t) c].fb.fill (0.f); vc[(size_t) c].prev.fill (0.f);
        }
    }
    const bool rebuilt = engine != lastEngine || variation != lastVar || std::abs (size - lastSize) > 0.001f;
    if (rebuilt) build (engine, variation, size);
    if (rebuilt || decay != lastDecay || damp != lastDamp || bass != lastBass || freeze != lastFreeze)
        decayFilters (engine, decay, damp, bass, freeze);
    if (engine == 0 && (rebuilt || diffusion != lastDiff || modDepth != lastMod || modRate != lastRate))
    {
        earlyStages = 3 + juce::roundToInt (diffusion * 5.f);
        const float gE = 0.45f + 0.3f * diffusion, gL = 0.5f + 0.35f * diffusion;
        for (int c = 0; c < 2; ++c)
        {
            auto& ch = lc[(size_t) c];
            for (int k = 0; k < kEarlyAP; ++k)
            {
                auto& a = ch.early[(size_t) k];
                a.g = gE;
                a.depth = juce::jmin (a.base - 2.f, modDepth * 0.0006f * fs * (0.85f + 0.3f * rnd (variation, c, k, 9)));
                a.rate = modRate * 0.7f * (0.85f + 0.3f * rnd (variation, c, k, 10));
            }
            for (int i = 0; i < kLines; ++i)
            {
                auto& ln = ch.line[(size_t) i];
                ln.depth = juce::jmin (ln.base - 4.f, modDepth * 0.002f * fs * (0.7f + 0.3f * rnd (variation, c, i, 11)));
                ln.rate = modRate * (0.7f + 0.3f * rnd (variation, c, i, 12));
                for (int k = 0; k < kLateAP; ++k)
                {
                    auto& a = ln.ap[(size_t) k];
                    a.g = (k & 1) ? -gL : gL;
                    a.depth = juce::jmin (a.base - 2.f, modDepth * 0.0008f * fs * (0.85f + 0.3f * rnd (variation, c, i * kLateAP + k, 13)));
                    a.rate = modRate * 0.6f * (0.85f + 0.3f * rnd (variation, c, i * kLateAP + k, 14));
                }
            }
        }
    }
    lastEngine = engine; lastVar = variation; lastSize = size; lastDecay = decay; lastDamp = damp; lastBass = bass;
    lastFreeze = freeze; lastDiff = diffusion; lastMod = modDepth; lastRate = modRate;

    const float lowCutHz = v.get (AmbP::LowCut), highCutHz = v.get (AmbP::HighCut);
    if (lowCutHz != lastLow || highCutHz != lastHigh)
    {
        for (int c = 0; c < 2; ++c) { lowCut[c].setHP (lowCutHz, 0.6f, fs); highCut[c].setLP (highCutHz, 0.6f, fs); }
        lastLow = lowCutHz; lastHigh = highCutHz;
    }
    const float mix = v.get (AmbP::Mix);
    const float preS = v.get (AmbP::Predelay) * 0.001f * fs;
    const float bloom = freeze ? 0.f : v.get (AmbP::Bloom);
    const float width = v.get (AmbP::Width), duck = v.get (AmbP::Duck);
    const float dryG = juce::jmin (1.f, 2.f * (1.f - mix)), wetG = juce::jmin (1.f, 2.f * mix);
    const float envA = std::exp (-1.f / (0.01f * fs)), envR = std::exp (-1.f / (0.6f * fs));
    const float duckA = std::exp (-1.f / (0.005f * fs)), duckR = std::exp (-1.f / (0.3f * fs));
    const float dt8 = 8.f / fs;
    const float earlyOut = early * 0.6f;
    const float kLinesOut = 0.98f / std::sqrt ((float) kLines);
    // GALACTIC's vibrato pre-delay: up to +-127 samples at 44.1 kHz, the two sides a quarter turn apart
    const float vibDepth = modDepth * 127.f * fs / 44100.f;
    const double galInc = (double) modRate * 2.0 * juce::MathConstants<double>::pi / sr;
    const float cosModDepth = modDepth * 0.0008f * fs;

    for (int i = 0; i < n; ++i)
    {
        if ((modTick++ & 7) == 0)
        {
            if (engine == 0)
                for (auto& ch : lc)
                {
                    for (int k = 0; k < earlyStages; ++k) ch.early[(size_t) k].tick (dt8);
                    for (auto& ln : ch.line)
                    {
                        ln.ph += ln.rate * dt8; ln.ph -= std::floor (ln.ph);
                        ln.cur = juce::jmax (2.f, ln.cur + (ln.base + ln.depth * std::sin (kTwoPi * ln.ph) - ln.cur) * 0.5f);
                        for (auto& a : ln.ap) a.tick (dt8);
                    }
                }
            else if (engine == 2)
                for (int k = 0; k < 5; ++k) { cosModPh[(size_t) k] += modRate * (0.8f + 0.1f * (float) k) * dt8; cosModPh[(size_t) k] -= std::floor (cosModPh[(size_t) k]); }
            else if (engine == 3)
                for (int k = 0; k < 5; ++k) { verModPh[(size_t) k] += modRate * (0.75f + 0.12f * (float) k) * dt8; verModPh[(size_t) k] -= std::floor (verModPh[(size_t) k]); }
        }
        // the input: pre-delay, the cuts
        const float inL = L[i], inR = R[i];
        pre[0].push (inL); pre[1].push (inR);
        float x[2] = { preS > 1.f ? pre[0].tapLinear (preS) : inL, preS > 1.f ? pre[1].tapLinear (preS) : inR };
        for (int c = 0; c < 2; ++c) x[c] = highCut[c].process (lowCut[c].process (x[c]));
        const float lvl = juce::jmax (std::abs (inL), std::abs (inR));
        bloomEnv = lvl > bloomEnv ? lvl + (bloomEnv - lvl) * envA : lvl + (bloomEnv - lvl) * envR;
        duckEnv = lvl > duckEnv ? lvl + (duckEnv - lvl) * duckA : lvl + (duckEnv - lvl) * duckR;
        const float hold = 1.f - bloom * 0.9f * clamp01 (bloomEnv * 3.f);
        if (freeze) { x[0] = 0.f; x[1] = 0.f; }
        float wet[2] = { 0.f, 0.f };

        if (engine == 0)
        {
            for (int c = 0; c < 2; ++c)
            {
                auto& ch = lc[(size_t) c];
                // a fifth of the other side, as CloudSeed's input mix
                float u = 0.8f * x[c] + 0.2f * x[1 - c];
                ch.tapIn.push (u);
                float e = 0.f;
                for (int j = 0; j < kTaps; ++j) e += ch.tapIn.tap ((int) ch.tapPos[(size_t) j]) * ch.tapGain[(size_t) j];
                u = u * (1.f - 0.5f * early) + e * early;
                for (int k = 0; k < earlyStages; ++k) u = ch.early[(size_t) k].process (u);
                float sum = 0.f;
                for (auto& ln : ch.line)
                {
                    float y = ln.d.tapCubic (juce::jmax (1.f, ln.cur - 1.f));          // 2.14: cubic
                    for (auto& a : ln.ap) y = a.process (y);
                    y = ln.hi.process (ln.lo.process (y));
                    sum += y;
                    ln.d.push (safe (u + y * ln.g * hold));
                }
                wet[c] = sum * kLinesOut + u * earlyOut;
            }
        }
        else if (engine == 1)
        {
            galPh += galInc;
            if (galPh > 2.0 * juce::MathConstants<double>::pi) galPh -= 2.0 * juce::MathConstants<double>::pi;
            float fbNext[2][4];
            for (int c = 0; c < 2; ++c)
            {
                auto& g = gc[(size_t) c];
                g.vib.push (x[c]);
                const float off = 1.f + (std::sin ((float) galPh + (float) c * 1.5707963f) + 1.f) * vibDepth;
                float xin = g.vib.tapCubic (off);
                for (auto& a : g.in) { a.g = 0.62f * diffusion; xin = a.process (xin); }
                float o[4];
                for (int s = 0; s < 3; ++s)
                {
                    for (int k = 0; k < 4; ++k) o[k] = g.d[(size_t) (4 * s + k)].tap ((int) g.len[(size_t) (4 * s + k)] - 1);
                    // the first stage takes the input and the other side's last stage
                    if (s == 0)
                        for (int k = 0; k < 4; ++k) g.d[(size_t) k].push (safe (xin + gc[(size_t) (1 - c)].fb[(size_t) k] * galG * hold));
                    householder4 (o);
                    if (s < 2) for (int k = 0; k < 4; ++k) g.d[(size_t) (4 * (s + 1) + k)].push (o[k]);
                }
                // o: the last stage, mixed: what goes round again (damped), and the output
                float out = 0.f;
                for (int k = 0; k < 4; ++k)
                {
                    out += o[k];
                    float y = o[k];
                    g.lp[(size_t) k] = y + galLpA * (g.lp[(size_t) k] - y); y = g.lp[(size_t) k];
                    g.lo[(size_t) k] = y + loA * (g.lo[(size_t) k] - y);
                    fbNext[c][k] = y + g.lo[(size_t) k] * (galLoGain - 1.f);
                }
                const float lpOut = 0.25f + 0.75f * (1.f - damp) * (1.f - damp);
                g.iirOut += (out * 0.4f - g.iirOut) * lpOut;
                wet[c] = g.iirOut;
            }
            for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k) gc[(size_t) c].fb[(size_t) k] = fbNext[c][k];
        }
        else if (engine == 3)
        {
            // VERBITY
            const float hpA = (0.007f + damp * 0.022f) / std::sqrt ((float) verCycleEnd);
            const float lpA = (1.f - damp * 0.75f) / std::sqrt ((float) verCycleEnd);
            for (int c = 0; c < 2; ++c)
            {
                auto& q = vc[(size_t) c];
                q.hp += (x[c] - q.hp) * hpA; x[c] -= q.hp;
                for (auto& a : q.in) { a.g = 0.6f * diffusion; x[c] = a.process (x[c]); }
            }
            if (++verCycle >= verCycleEnd)
            {
                verCycle = 0;
                const float interpMax = freeze ? 0.f : 0.07f + damp * 0.4f;
                const float vMod = modDepth * 0.0006f * fs / (float) verCycleEnd;
                float fbNext[2][5];
                for (int c = 0; c < 2; ++c)
                {
                    auto& q = vc[(size_t) c];
                    // the mulch: each feedback averaged with the one before, by a random amount
                    verSeed ^= verSeed << 13; verSeed ^= verSeed >> 17; verSeed ^= verSeed << 5;
                    const float interp = interpMax + interpMax * ((float) verSeed * 2.3283064e-10f);
                    for (int k = 0; k < 5; ++k)
                    {
                        q.fb[(size_t) k] = q.fb[(size_t) k] * (1.f - interp) + q.prev[(size_t) k] * interp;
                        q.prev[(size_t) k] = q.fb[(size_t) k];
                    }
                    float o[5];
                    for (int s = 0; s < 5; ++s)
                    {
                        for (int k = 0; k < 5; ++k)
                        {
                            float in;
                            if (s == 0)
                            {
                                // Verbity2's regeneration: the louder the feedback, the less of it comes back
                                const float f = q.fb[(size_t) k] * verG * hold;
                                in = x[c] + (freeze ? f : f * juce::jmax (0.f, 1.f - std::abs (f)));
                            }
                            else in = o[k];
                            auto& d = q.d[(size_t) (5 * s + k)];
                            d.push (safe (in));
                            const float len = verLen[(size_t) (5 * s + k)];
                            o[k] = (s == 4 && vMod > 0.5f) ? d.tapCubic (juce::jmax (1.f, len - juce::jmin (len * 0.5f, vMod) * (1.f + std::sin (kTwoPi * verModPh[(size_t) k] + (float) c * 1.7f))))
                                                           : d.tap ((int) len);
                        }
                        if (s == 0) q.early = (o[0] + o[1] + o[2] + o[3] + o[4]) * 0.4472136f;
                        if (s < 4) householder5 (o);
                    }
                    const float out = o[0] + o[1] + o[2] + o[3] + o[4];
                    householder5 (o);
                    // B and D stay on their side, A, C and E cross over (as Verbity2's feedback)
                    for (int k = 0; k < 5; ++k)
                    {
                        float y = o[k];
                        q.lo[(size_t) k] = y + verLoA * (q.lo[(size_t) k] - y);
                        y += q.lo[(size_t) k] * (verLoGain - 1.f);
                        fbNext[(k & 1) ? c : 1 - c][k] = y;
                    }
                    q.refPrev = q.refNew;
                    q.refNew = out * 0.42f + q.early * earlyOut;
                }
                for (int c = 0; c < 2; ++c) for (int k = 0; k < 5; ++k) vc[(size_t) c].fb[(size_t) k] = fbNext[c][k];
            }
            const float t = (float) verCycle / (float) verCycleEnd;
            for (int c = 0; c < 2; ++c)
            {
                auto& q = vc[(size_t) c];
                const float y = q.refPrev + (q.refNew - q.refPrev) * t;
                q.lp += (y - q.lp) * lpA;
                wet[c] = q.lp;
            }
        }
        else
        {
            float fbNext[2][5];
            for (int c = 0; c < 2; ++c)
            {
                auto& q = cc[(size_t) c];
                // the early pass: the grid once, no feedback
                float o[5];
                float ein = x[c];
                for (int s = 0; s < 5; ++s)
                {
                    for (int k = 0; k < 5; ++k) { const int id = cosIdx (c, s, k); o[k] = q.e[(size_t) id].tap ((int) cosLen[(size_t) id] - 1); }
                    if (s == 0) for (int k = 0; k < 5; ++k) q.e[(size_t) cosIdx (c, 0, k)].push (ein);
                    householder5 (o);
                    if (s < 4) for (int k = 0; k < 5; ++k) q.e[(size_t) cosIdx (c, s + 1, k)].push (o[k]);
                }
                const float er = (o[0] + o[1] + o[2] + o[3] + o[4]) * 0.4472136f;
                const float lateIn = x[c] * (1.f - diffusion) + er * diffusion;
                // the tank
                float t[5];
                for (int s = 0; s < 5; ++s)
                {
                    for (int k = 0; k < 5; ++k)
                    {
                        const int id = cosIdx (c, s, k);
                        if (s == 4 && cosModDepth > 0.5f)
                            t[k] = q.a[(size_t) id].tapCubic (cosLen[(size_t) id] - 1.f + cosModDepth * (1.f + std::sin (kTwoPi * cosModPh[(size_t) k] + (float) c * 1.3f)));
                        else
                            t[k] = q.a[(size_t) id].tap ((int) cosLen[(size_t) id] - 1);
                    }
                    if (s == 0)
                        for (int k = 0; k < 5; ++k) q.a[(size_t) cosIdx (c, 0, k)].push (safe (lateIn + cc[(size_t) (1 - c)].fb[(size_t) k] * cosG * hold));
                    if (s < 4) { householder5 (t); for (int k = 0; k < 5; ++k) q.a[(size_t) cosIdx (c, s + 1, k)].push (t[k]); }
                }
                float out = t[0] + t[1] + t[2] + t[3] + t[4];
                householder5 (t);
                for (int k = 0; k < 5; ++k)
                {
                    float y = t[k];
                    q.lp[(size_t) k] = y + cosLpA * (q.lp[(size_t) k] - y); y = q.lp[(size_t) k];
                    q.lo[(size_t) k] = y + loA * (q.lo[(size_t) k] - y);
                    fbNext[c][k] = y + q.lo[(size_t) k] * (cosLoGain - 1.f);
                }
                wet[c] = out * 0.36f + er * earlyOut;
            }
            for (int c = 0; c < 2; ++c) for (int k = 0; k < 5; ++k) cc[(size_t) c].fb[(size_t) k] = fbNext[c][k];
        }

        const float mid = (wet[0] + wet[1]) * 0.5f, side = (wet[0] - wet[1]) * 0.5f * width;
        const float dg = 1.f - duck * clamp01 (duckEnv * 3.f);
        L[i] = inL * dryG + (mid + side) * wetG * dg;
        R[i] = inR * dryG + (mid - side) * wetG * dg;
    }
}
} // namespace chimera
