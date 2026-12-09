#include "Fx211.h"

namespace chimera
{
void LoFiFX::prepare (double s, int)
{
    sr = s;
    Rng r (0xD1A1u);
    for (auto& d : dnl) d = r.bi();
    reset();
}

void LoFiFX::reset()
{
    for (auto& c : ch) { c = Chan(); }
    lastCut = -1.f;
    primed = false;
}

float LoFiFX::convert (float x, float bits, float ulaw, float gate, float glitter, const float* dnlTab) noexcept
{
    const float v = juce::jlimit (-1.f, 1.f, x);                              // full scale: the converter clips
    const float mu = std::pow (255.f, ulaw) - 1.f;
    const bool comp = mu > 1e-3f;
    const float lnMu = comp ? std::log1p (mu) : 1.f;
    float u = comp ? std::copysign (std::log1p (mu * std::abs (v)) / lnMu, v) : v;
    const float levels = std::exp2 (juce::jlimit (1.f, 16.f, bits) - 1.f);
    const float lsb = 1.f / levels;
    if (gate < 0.f && std::abs (u) < -gate * juce::jmin (3.f * lsb, 0.06f)) u = 0.f;   // a dead zone: the quiet parts gate out
    const float off = gate > 0.f ? gate * 1.5f * lsb : 0.f;                   // an offset: the floor comes up and roars
    const float code = std::round ((u + off) * levels);
    float q = code;
    if (glitter > 0.f && dnlTab != nullptr) q += glitter * 0.45f * dnlTab[(int) code & 255];   // uneven steps
    q = q * lsb - off;
    q = juce::jlimit (-1.f, 1.f, q);
    return comp ? std::copysign ((std::pow (1.f + mu, std::abs (q)) - 1.f) / mu, q) : q;
}

void LoFiFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const float fs = (float) sr;
    const float rate = juce::jlimit (100.f, fs, v.get (LofP::Rate));
    const float bits = v.get (LofP::Bits), ulaw = v.get (LofP::Ulaw), square = v.get (LofP::Square), round = v.get (LofP::Round);
    const float glitter = v.get (LofP::Glitter), gate = v.get (LofP::Gate), filter = v.get (LofP::Filter);
    const float tDrive = dbToGain (v.get (LofP::Drive)), tMix = v.get (LofP::Mix), tOut = dbToGain (v.get (LofP::Out));
    if (! primed) { sDrive = tDrive; sMix = tMix; sOut = tOut; primed = true; }
    const float cut = juce::jmin (rate * 0.42f, fs * 0.45f);
    if (std::abs (cut - lastCut) > 0.5f)
    {
        for (auto& c : ch)
        {
            // in: eighth-order Butterworth (what an anti-aliasing filter is for); out: fourth-order (reconstruction)
            c.inA.setLP (cut, 0.5098f, fs); c.inB.setLP (cut, 0.6013f, fs); c.inC.setLP (cut, 0.9000f, fs); c.inD.setLP (cut, 2.5629f, fs);
            c.outA.setLP (cut, 0.5412f, fs); c.outB.setLP (cut, 1.3066f, fs);
        }
        lastCut = cut;
    }
    const float baseStep = rate / fs;
    const float a = 1.f - std::exp (-1.f / (0.02f * fs));
    const float dcA = 1.f - std::exp (-kTwoPi * 8.f / fs);
    float* io[2] = { L, R };
    for (int i = 0; i < n; ++i)
    {
        sDrive += (tDrive - sDrive) * a; sMix += (tMix - sMix) * a; sOut += (tOut - sOut) * a;
        for (int c = 0; c < 2; ++c)
        {
            auto& C = ch[(size_t) c];
            const float dry = io[c][i];
            float x = dry * sDrive;
            if (filter > 0.f) x += (C.inD.process (C.inC.process (C.inB.process (C.inA.process (x)))) - x) * filter;
            // the clock: a new point when it comes round (GLITTER: each period a little off)
            C.cycle += C.step;
            if (C.cycle >= 1.f)
            {
                C.cycle -= std::floor (C.cycle);
                C.p2 = C.p1; C.p1 = C.p0;
                C.p0 = convert (x, bits, ulaw, gate, glitter, dnl.data());
                C.step = baseStep * (1.f + glitter * 0.06f * rng.bi());
                if (C.step >= 1.f) C.cycle = 0.f;
            }
            const float t = juce::jmin (1.f, C.cycle);
            // joined (a line from the previous point to the newest) or held (the previous point)
            const float lin = C.p1 + (C.p0 - C.p1) * t * (1.f - square);
            // rounded: a quadratic B-spline over the last three points
            const float bez = 0.5f * (1.f - t) * (1.f - t) * C.p2 + (-t * t + t + 0.5f) * C.p1 + 0.5f * t * t * C.p0;
            float y = lin + (bez - lin) * round;
            if (filter > 0.f) y += (C.outB.process (C.outA.process (y)) - y) * filter;
            if (gate > 0.f) { C.dc += (y - C.dc) * dcA; y -= C.dc; }
            y /= juce::jmax (1.f, sDrive * 0.5f + 0.5f);                    // the drive mostly back out
            io[c][i] = (dry + (y - dry) * sMix) * sOut;
        }
    }
}
} // namespace chimera
