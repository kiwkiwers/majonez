#include "Fx210.h"

namespace chimera
{
//==============================================================================
// ring modulator
float RingFX::snapRatio (float r) noexcept
{
    static const float list[] = { 0.25f, 1.f / 3.f, 0.5f, 2.f / 3.f, 0.75f, 1.f, 4.f / 3.f, 1.5f, 2.f, 2.5f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f };
    float best = list[0], bd = 1e9f;
    const float lr = std::log2 (juce::jmax (1e-3f, r));
    for (float c : list) { const float d = std::abs (std::log2 (c) - lr); if (d < bd) { bd = d; best = c; } }
    return best;
}

float RingFX::carrierHz (int track, float freq, float ratio, bool snap, float fineCents, float noteHz) noexcept
{
    const float base = (track == 1 && noteHz > 0.f) ? noteHz * (snap ? snapRatio (ratio) : ratio) : freq;
    return base * std::exp2 (fineCents / 1200.f);
}

void RingFX::prepare (double s, int)
{
    sr = s;
    reset();
}

void RingFX::reset()
{
    phL = phR = 0.0;
    envL = envR = 0.f;
    for (int c = 0; c < 2; ++c) ic1[c] = ic2[c] = dc[c] = 0.f;
    lpCut = -1.f;
    primed = false;
}

void RingFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept
{
    const float fs = (float) sr;
    const int track = v.choice (RingP::Track);
    const float hz = juce::jlimit (0.1f, fs * 0.45f, carrierHz (track, v.get (RingP::Freq), v.get (RingP::Ratio), v.on (RingP::Snap),
                                                                 v.get (RingP::Fine), info.noteHz));
    const float tLog = std::log2 (hz);
    const float tMix = v.get (RingP::Mix), tOut = dbToGain (v.get (RingP::Out));
    const float tSoar = v.get (RingP::Soar), tBleed = v.get (RingP::Bleed), tShape = v.get (RingP::Shape), tSpread = v.get (RingP::Spread);
    if (! primed)
    {
        logHz = tLog; sMix = tMix; sOut = tOut; sSoar = tSoar; sBleed = tBleed; sShape = tShape; sSpread = tSpread;
        primed = true;
    }
    const float cut = juce::jlimit (20.f, fs * 0.45f, v.get (RingP::Lpf));
    if (cut != lpCut)
    {
        lpCut = cut;
        g = std::tan (kPi * cut / fs); k = 1.41421356f;
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    const float aGlide = 1.f - std::exp (-1.f / (0.004f * fs));       // the carrier glides with the note (bends, legato)
    const float aP = 1.f - std::exp (-1.f / (0.01f * fs));
    const float aEnvUp = 1.f - std::exp (-1.f / (0.002f * fs)), aEnvDn = 1.f - std::exp (-1.f / (0.08f * fs));
    const float aDc = 1.f - std::exp (-kTwoPi * 12.f / fs);
    constexpr float kSoarFloor = 0.02f;
    for (int i = 0; i < n; ++i)
    {
        logHz += (tLog - logHz) * aGlide;
        sMix += (tMix - sMix) * aP; sOut += (tOut - sOut) * aP; sSoar += (tSoar - sSoar) * aP;
        sBleed += (tBleed - sBleed) * aP; sShape += (tShape - sShape) * aP; sSpread += (tSpread - sSpread) * aP;
        const float f = std::exp2 (logHz);
        phL += (double) (f / fs); phL -= std::floor (phL);
        phR += (double) (f * (1.f + 0.003f * sSpread) / fs); phR -= std::floor (phR);
        // the carrier: a sine, squared off by a soft clipper (held back where it would alias)
        const float kMax = juce::jlimit (1.f, 30.f, fs / (6.f * f));
        const float kk = 1.f + (kMax - 1.f) * sShape * sShape;
        const float tk = std::tanh (kk);
        const float rmsC = 0.7071f + 0.2929f * (1.f - std::exp (-(kk - 1.f) / 3.f));
        auto carrier = [&] (double ph) { const float s0 = std::sin ((float) (kTwoPi * ph)); return kk > 1.001f ? std::tanh (kk * s0) / tk : s0; };
        const float c[2] = { carrier (phL), carrier (phR + 0.25 * sSpread) };
        float* io[2] = { L + i, R + i };
        float* env[2] = { &envL, &envR };
        for (int ch = 0; ch < 2; ++ch)
        {
            const float x = *io[ch];
            const float ax = std::abs (x);
            float& e = *env[ch];
            e += (ax - e) * (ax > e ? aEnvUp : aEnvDn);
            const float cc = c[ch];
            // plain multiplication ...
            float y = x * cc;
            // ... softened towards the geometric mean (the larger of the two against the smaller plus a floor),
            // brought back to the input's level
            if (sSoar > 1e-4f)
            {
                float inM = ax, snM = std::abs (cc) + kSoarFloor * kSoarFloor;
                if (inM < snM) { inM = std::abs (cc); snM = ax + kSoarFloor * kSoarFloor; }
                const float geo = juce::jmax (0.f, std::sqrt (inM * snM) - kSoarFloor) * (x * cc >= 0.f ? 1.f : -1.f);
                y += (geo * std::sqrt (e + 1e-5f) - y) * sSoar;
            }
            // the diode ring: a rounder carrier, and the input and the carrier leaking through (while you play)
            if (sBleed > 1e-4f)
            {
                const float cd = std::tanh (2.5f * cc) * (1.f / 0.98661f);
                y += (x * cd - y) * 0.6f * sBleed;
                y += sBleed * (0.12f * x + 0.05f * cc * juce::jmin (1.f, e * 4.f));
            }
            y *= 1.f / rmsC;
            // the low-pass on the wet only, and no DC (the difference tone of a note with itself)
            const float v3 = y - ic2[ch];
            const float v1 = a1 * ic1[ch] + a2 * v3;
            const float v2 = ic2[ch] + a2 * ic1[ch] + a3 * v3;
            ic1[ch] = 2.f * v1 - ic1[ch]; ic2[ch] = 2.f * v2 - ic2[ch];
            dc[ch] += (v2 - dc[ch]) * aDc;
            float wet = v2 - dc[ch];
            if (! std::isfinite (wet)) { wet = 0.f; ic1[ch] = ic2[ch] = dc[ch] = 0.f; }
            *io[ch] = (x + (wet - x) * sMix) * sOut;
        }
    }
    uiCarrierHz.store (std::exp2 (logHz), std::memory_order_relaxed);
}

//==============================================================================
// JURAND WYMIAR D
WymiarFX::Mode WymiarFX::modeOf (int buttons) noexcept
{
    // the four buttons alone (rate, sweep either side of the centre, how much of the lines is mixed in)
    static const Mode m[4] = { { 0.25f, 0.62f, 0.45f }, { 0.25f, 1.0f, 0.5f }, { 0.5f, 0.65f, 0.5f }, { 0.5f, 0.65f, 0.62f } };
    Mode r;
    int count = 0;
    for (int k = 0; k < 4; ++k)
        if ((buttons >> k) & 1)
        {
            ++count;
            r.rateHz = juce::jmax (r.rateHz, m[k].rateHz);
            r.depthMs = juce::jmax (r.depthMs, m[k].depthMs);
            r.wet = juce::jmax (r.wet, m[k].wet);
        }
    if (count > 1)
    {
        // more of the switch's contacts closed: more current into the integrator (faster), a bigger swing
        r.rateHz *= 1.f + 0.25f * (float) (count - 1);
        r.depthMs *= 1.f + 0.1f * (float) (count - 1);
        r.wet = juce::jmin (0.8f, r.wet + 0.04f * (float) (count - 1));
    }
    return r;
}

void WymiarFX::prepare (double s, int)
{
    sr = s;
    int len = 1;
    while (len < (int) (0.02 * s) + 8) len <<= 1;
    mask = len - 1;
    const float fs = (float) s;
    for (auto& l : line)
    {
        l.buf.assign ((size_t) len, 0.f);
        // around the chips: the anti-aliasing and reconstruction filters (two poles each side, twice)
        l.pre1.setLP (11000.f, 0.54f, fs); l.pre2.setLP (11000.f, 1.31f, fs);
        l.post1.setLP (10500.f, 0.54f, fs); l.post2.setLP (10500.f, 1.31f, fs);
    }
    reset();
}

void WymiarFX::reset()
{
    for (auto& l : line)
    {
        std::fill (l.buf.begin(), l.buf.end(), 0.f);
        for (auto* b : { &l.pre1, &l.pre2, &l.post1, &l.post2 }) b->reset();
    }
    w = 0;
    lfoPh = 0.0;
    levelEnv = 0.f;
    primed = false;
}

void WymiarFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const float fs = (float) sr;
    const int buttons = v.choice (WymP::Buttons) & 15;
    const bool bypass = v.on (WymP::Bypass);
    const bool mono = v.choice (WymP::InputMode) == 1;
    const Mode m = modeOf (buttons);
    const float tWet = (bypass || buttons == 0) ? 0.f : m.wet;
    const float tDepth = m.depthMs * 0.001f * fs, tRate = m.rateHz > 0.f ? m.rateHz : sRate;
    if (! primed) { sWet = tWet; sDepth = tDepth; sRate = tRate; primed = true; }
    const float aP = 1.f - std::exp (-1.f / (0.03f * fs));
    const float aLvl = 1.f - std::exp (-1.f / (0.08f * fs));
    const float centre = kCentreMs * 0.001f * fs;
    for (int i = 0; i < n; ++i)
    {
        sWet += (tWet - sWet) * aP; sDepth += (tDepth - sDepth) * aP; sRate += (tRate - sRate) * aP;
        // the triangle, its corners rounded
        lfoPh += (double) (sRate / fs); lfoPh -= std::floor (lfoPh);
        const float tri = 4.f * std::abs ((float) lfoPh - 0.5f) - 1.f;
        const float lfo = tri * (1.5f - 0.5f * tri * tri);
        const float xl = L[i], xr = mono ? xl : R[i];
        const float in[2] = { xl, xr };
        float d[2];
        for (int c = 0; c < 2; ++c)
        {
            auto& ln = line[(size_t) c];
            // into the chips (they clip softly past their swing)
            float u = ln.pre2.process (ln.pre1.process (in[c]));
            u = 1.2f * fastTanh (u * (1.f / 1.2f));
            ln.buf[(size_t) w] = u;
            // the two lines swept against each other
            const float dl = juce::jmax (2.f, centre + (c == 0 ? 1.f : -1.f) * sDepth * lfo);
            const float rp = (float) w - dl;
            const float fl = std::floor (rp);
            const int i0 = (int) fl;
            const float t = rp - fl;
            const float y0 = ln.buf[(size_t) ((i0 - 1) & mask)], y1 = ln.buf[(size_t) (i0 & mask)];
            const float y2 = ln.buf[(size_t) ((i0 + 1) & mask)], y3 = ln.buf[(size_t) ((i0 + 2) & mask)];
            d[c] = ln.post2.process (ln.post1.process (hermite (y0, y1, y2, y3, t)));
        }
        w = (w + 1) & mask;
        // crossed over: each side its own line minus the other's
        const float side = sWet * (d[0] - d[1]);
        L[i] = xl + side;
        R[i] = xr - side;
        const float a = juce::jmax (std::abs (L[i]), std::abs (R[i]));
        levelEnv += (a - levelEnv) * (a > levelEnv ? 0.5f : aLvl);
        if (i == n - 1)
        {
            uiLfo.store (lfo, std::memory_order_relaxed);
            uiDelayL.store ((centre + sDepth * lfo) / fs * 1000.f, std::memory_order_relaxed);
            uiDelayR.store ((centre - sDepth * lfo) / fs * 1000.f, std::memory_order_relaxed);
        }
    }
    if ((uiHop += n) >= 256) { uiHop = 0; uiLevelDb.store (gainToDb (levelEnv), std::memory_order_relaxed); }
}
} // namespace chimera
