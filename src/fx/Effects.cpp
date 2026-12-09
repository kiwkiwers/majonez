#include "Effects.h"
#include "signalsmith/dsp/envelopes.h"
#include "KoraleFX.h"
#include "GearFX.h"
#include "ToolFX.h"
#include "Fx210.h"
#include "Fx211.h"
#include "Fx212.h"

namespace chimera
{

//==============================================================================
static void rbjNorm (Biquad& q, float b0, float b1, float b2, float a0, float a1, float a2) noexcept
{
    q.b0 = b0 / a0; q.b1 = b1 / a0; q.b2 = b2 / a0; q.a1 = a1 / a0; q.a2 = a2 / a0;
}
void Biquad::setLP (float f, float Q, float sr) noexcept
{
    const float w = kTwoPi * clampf (f, 10.f, sr * 0.49f) / sr, c = std::cos (w), al = std::sin (w) / (2.f * Q);
    rbjNorm (*this, (1 - c) * 0.5f, 1 - c, (1 - c) * 0.5f, 1 + al, -2 * c, 1 - al);
}
void Biquad::setHP (float f, float Q, float sr) noexcept
{
    const float w = kTwoPi * clampf (f, 10.f, sr * 0.49f) / sr, c = std::cos (w), al = std::sin (w) / (2.f * Q);
    rbjNorm (*this, (1 + c) * 0.5f, -(1 + c), (1 + c) * 0.5f, 1 + al, -2 * c, 1 - al);
}
void Biquad::setPeak (float f, float Q, float db, float sr) noexcept
{
    const float A = std::pow (10.f, db / 40.f);
    const float w = kTwoPi * clampf (f, 10.f, sr * 0.49f) / sr, c = std::cos (w), al = std::sin (w) / (2.f * Q);
    rbjNorm (*this, 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
}
void Biquad::setLowShelf (float f, float db, float sr) noexcept
{
    const float A = std::pow (10.f, db / 40.f);
    const float w = kTwoPi * clampf (f, 10.f, sr * 0.49f) / sr, c = std::cos (w), s = std::sin (w);
    const float al = s * 0.5f * std::sqrt (2.f), sa = 2.f * std::sqrt (A) * al;
    rbjNorm (*this, A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
             (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
}
void Biquad::setHighShelf (float f, float db, float sr) noexcept
{
    const float A = std::pow (10.f, db / 40.f);
    const float w = kTwoPi * clampf (f, 10.f, sr * 0.49f) / sr, c = std::cos (w), s = std::sin (w);
    const float al = s * 0.5f * std::sqrt (2.f), sa = 2.f * std::sqrt (A) * al;
    rbjNorm (*this, A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
             (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
}

//==============================================================================
// Drive
void DriveFX::prepare (double s, int maxBlock)
{
    sr = s;
    os = std::make_unique<juce::dsp::Oversampling<float>> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
    os->initProcessing ((size_t) maxBlock);
    reset();
}
void DriveFX::reset()
{
    if (os) os->reset();
    dcL = dcR = 0; holdL = holdR = 0; holdCount = 0; toneL.z = toneR.z = 0;
    for (auto& h : huge) h.reset();
    for (auto& c : creature) c.reset();
}

void DriveFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const int type = v.choice (DrvP::Type);
    const float amt = v.get (DrvP::Amt);
    const float mix = v.get (DrvP::Mix);
    const float outG = dbToGain (v.get (DrvP::Out));
    const float tone = v.get (DrvP::Tone);
    float dryL[2048], dryR[2048];
    std::copy (L, L + n, dryL); std::copy (R, R + n, dryR);
    const float g = dbToGain (amt * 36.f);
    const float comp = 1.f / (1.f + amt * 2.5f);
    if (type == 4)
    {
        const float crush = v.get (DrvP::Crush);
        const float bits = 16.f - crush * 13.f;
        const float q = std::exp2 (bits - 1.f);
        const float hold = 1.f + crush * crush * 40.f;
        for (int i = 0; i < n; ++i)
        {
            holdCount += 1.f;
            if (holdCount >= hold) { holdCount -= hold; holdL = std::round (L[i] * g * q) / q; holdR = std::round (R[i] * g * q) / q; }
            L[i] = clampf (holdL, -1.f, 1.f) * comp; R[i] = clampf (holdR, -1.f, 1.f) * comp;
        }
    }
    else if (type >= DrvType::Pafnuty)
    {
        // 2.12: the Airwindows characters, at the 2x rate
        float* chans[2] = { L, R };
        juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
        auto up = os->processSamplesUp (block);
        const double overallscale = 2.0 * sr / 44100.0;
        float knobs[9];
        for (int h = 0; h < 9; ++h) knobs[h] = v.get (DrvP::H2 + h);
        if (type == DrvType::Pafnuty) paf.set (knobs);
        const double amount = (double) amt * 1.5;
        const double density = 0.25 + (double) amt * 9.75;
        const int folds = juce::jlimit (0, 8, (int) v.get (DrvP::Folds));
        const double thresh = v.get (DrvP::Thresh);
        const double trim = 0.05 + (double) amt * 0.95;
        const double hugeComp = 0.8 * 0.2 / juce::jmax (0.2, trim);
        const double hThr = (double) v.get (DrvP::Nasty) * 0.05 + 0.05, hAtt = hThr * 8.0 / overallscale;
        const double source = 1.0 - std::pow (1.0 - (double) amt, 5.0);
        const float depth = v.get (DrvP::Depth);
        const int stages = juce::jlimit (1, aw::Creature::kMaxStages, (int) (depth * depth * 32.f * std::sqrt ((float) overallscale)) + 1);
        for (int c = 0; c < 2; ++c)
        {
            float* x = up.getChannelPointer ((size_t) c);
            float& dc = c == 0 ? dcL : dcR;
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                const double in = x[i];
                double y;
                switch (type)
                {
                    case DrvType::Pafnuty:
                        y = in + paf.effect (juce::jlimit (-1.0, 1.0, in)) * amount;
                        dc += ((float) y - dc) * 0.0005f; y -= dc;                       // the even harmonics bring DC
                        break;
                    case DrvType::Fracture: y = aw::fracture (in, density, folds, thresh); break;
                    case DrvType::Huge:     y = huge[(size_t) c].process (in * trim, hThr, hAtt) * hugeComp; break;
                    default:                y = creature[(size_t) c].process (in, source, stages); break;
                }
                x[i] = std::isfinite (y) ? (float) juce::jlimit (-4.0, 4.0, y) : 0.f;
            }
        }
        os->processSamplesDown (block);
    }
    else
    {
        float* chans[2] = { L, R };
        juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
        auto up = os->processSamplesUp (block);
        for (int c = 0; c < 2; ++c)
        {
            float* x = up.getChannelPointer ((size_t) c);
            float& dc = c == 0 ? dcL : dcR;
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                const float in = x[i] * g;
                float y;
                switch (type)
                {
                    case 1: y = fastTanh (in + 0.3f) - 0.2913f; dc += (y - dc) * 0.0005f; y -= dc; break;
                    case 2: y = clampf (in, -1.f, 1.f); break;
                    case 3: y = std::sin (in * 1.5707963f); break;
                    default: y = fastTanh (in); break;
                }
                x[i] = y * comp;
            }
        }
        os->processSamplesDown (block);
    }
    toneL.setLP (1200.f, (float) sr); toneR.a = toneL.a;
    const float lo = dbToGain (-6.f * tone), hi = dbToGain (6.f * tone);
    for (int i = 0; i < n; ++i)
    {
        float l = L[i], r = R[i];
        if (std::abs (tone) > 0.01f)
        {
            const float ll = toneL.lp (l), lr = toneR.lp (r);
            l = ll * lo + (l - ll) * hi; r = lr * lo + (r - lr) * hi;
        }
        L[i] = (dryL[i] + (l - dryL[i]) * mix) * outG;
        R[i] = (dryR[i] + (r - dryR[i]) * mix) * outG;
    }
}

//==============================================================================
// Chorus / ensemble / flanger / vibrato
void ChorusFX::prepare (double s, int)
{
    sr = s;
    dl.prepare ((int) (s * 0.06)); dr.prepare ((int) (s * 0.06));
    care.prepare (s);
    reset();
}
void ChorusFX::reset() { dl.clear(); dr.clear(); fbL = fbR = 0; care.reset(); careWas = false; }

void ChorusFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const int mode = v.choice (ChoP::Mode);
    if (mode == 4)
    {
        // 2.12: TAKE CARE, after Airwindows TakeCare
        if (! careWas) { care.reset(); careWas = true; }
        aw::TakeCare::Knobs k;
        k.rateHz = v.get (ChoP::Rate); k.rando = v.get (ChoP::Rando); k.depth = v.get (ChoP::Depth);
        k.regen = v.get (ChoP::Fb) / 0.95f; k.derez = v.get (ChoP::Derez); k.buffer = v.get (ChoP::Buffer);
        k.out = 1.6;                                  // the wet comes out about 4 dB under the dry
        const float mix = v.get (ChoP::Mix), width = v.get (ChoP::Width);
        float wl[2048], wr[2048];
        for (int off = 0; off < n; off += 2048)
        {
            const int m = juce::jmin (2048, n - off);
            care.process (L + off, R + off, wl, wr, m, k);
            for (int i = 0; i < m; ++i)
            {
                const float mid = (wl[i] + wr[i]) * 0.5f, side = (wl[i] - wr[i]) * 0.5f * width;
                L[off + i] = L[off + i] * (1.f - mix) + (mid + side) * mix;
                R[off + i] = R[off + i] * (1.f - mix) + (mid - side) * mix;
            }
        }
        return;
    }
    careWas = false;
    const float rate = v.get (ChoP::Rate);
    const float depth = v.get (ChoP::Depth);
    const float base = v.get (ChoP::Delay) * 0.001f * (float) sr;
    const float fb = v.get (ChoP::Fb);
    const float mix = v.get (ChoP::Mix);
    const float width = v.get (ChoP::Width);
    const float s = (float) sr;
    const float inc = rate / s;
    for (int i = 0; i < n; ++i)
    {
        ph = wrapPhase (ph + inc);
        ph2 = wrapPhase (ph2 + 6.1f / s);
        float wl = 0.f, wr = 0.f;
        const float inL = L[i], inR = R[i];
        switch (mode)
        {
            case 1: // ensemble: 3 voices 120 degrees apart + fast shimmer
            {
                dl.push (inL + inR * 0.2f); dr.push (inR + inL * 0.2f);
                for (int k = 0; k < 3; ++k)
                {
                    const float p = ph + (float) k / 3.f;
                    const float m = std::sin (kTwoPi * p) * 0.8f + std::sin (kTwoPi * (ph2 + (float) k * 0.31f)) * 0.2f;
                    const float d = base * 0.7f + 1.f + (1.f + m) * depth * 0.004f * s;
                    const float pr = p + 0.5f * width;
                    const float mr = std::sin (kTwoPi * pr) * 0.8f + std::sin (kTwoPi * (ph2 + (float) k * 0.31f + 0.5f)) * 0.2f;
                    const float dR = base * 0.7f + 1.f + (1.f + mr) * depth * 0.004f * s;
                    wl += dl.tapCubic (d) * 0.45f; wr += dr.tapCubic (dR) * 0.45f;
                }
                break;
            }
            case 2: // flanger
            {
                const float b = 1.f + base * 0.25f;
                const float m = std::sin (kTwoPi * ph), mr = std::sin (kTwoPi * (ph + 0.25f * width));
                dl.push (inL + fbL * fb); dr.push (inR + fbR * fb);
                wl = dl.tapCubic (b + (1.f + m) * depth * 0.003f * s);
                wr = dr.tapCubic (b + (1.f + mr) * depth * 0.003f * s);
                fbL = wl; fbR = wr;
                break;
            }
            case 3: // vibrato
            {
                const float m = std::sin (kTwoPi * ph), mr = std::sin (kTwoPi * (ph + 0.25f * width));
                dl.push (inL); dr.push (inR);
                wl = dl.tapCubic (2.f + (1.f + m) * depth * 0.003f * s);
                wr = dr.tapCubic (2.f + (1.f + mr) * depth * 0.003f * s);
                L[i] = inL + (wl - inL) * mix; R[i] = inR + (wr - inR) * mix;
                continue;
            }
            default: // chorus: two voices per side
            {
                dl.push (inL + fbL * fb * 0.5f); dr.push (inR + fbR * fb * 0.5f);
                for (int k = 0; k < 2; ++k)
                {
                    const float p = ph + 0.5f * (float) k;
                    const float d = base + 1.f + (1.f + std::sin (kTwoPi * p)) * depth * 0.004f * s;
                    const float dR = base + 1.f + (1.f + std::sin (kTwoPi * (p + 0.25f * width))) * depth * 0.004f * s;
                    wl += dl.tapCubic (d) * 0.6f; wr += dr.tapCubic (dR) * 0.6f;
                }
                fbL = wl; fbR = wr;
                break;
            }
        }
        L[i] = inL * (1.f - mix * 0.5f) + wl * mix;
        R[i] = inR * (1.f - mix * 0.5f) + wr * mix;
    }
}

//==============================================================================
// Phaser
void PhaserFX::prepare (double s, int) { sr = s; reset(); }
void PhaserFX::reset() { for (auto& c : z) c.fill (0.f); fbL = fbR = 0.f; }

void PhaserFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    static const int stagesTab[] = { 4, 6, 8, 12 };
    const int stages = stagesTab[juce::jlimit (0, 3, v.choice (PhaP::Stages))];
    const float rate = v.get (PhaP::Rate);
    const float depth = v.get (PhaP::Depth);
    const float centre = v.get (PhaP::Center);
    const float fb = v.get (PhaP::Fb);
    const float mix = v.get (PhaP::Mix);
    const float stereo = v.get (PhaP::Stereo);
    const float s = (float) sr;
    float aL = 0, aR = 0;
    for (int i = 0; i < n; ++i)
    {
        if ((i & 15) == 0)
        {
            ph = wrapPhase (ph + rate * 16.f / s);
            auto coef = [&] (float p) {
                const float f = clampf (centre * std::exp2 (depth * 2.5f * std::sin (kTwoPi * p)), 30.f, s * 0.45f);
                const float t = std::tan (kPi * f / s);
                return (t - 1.f) / (t + 1.f);
            };
            aL = coef (ph); aR = coef (ph + stereo * 0.5f);
        }
        float xs[2] = { L[i] + fbL * fb, R[i] + fbR * fb };
        const float as[2] = { aL, aR };
        for (int c = 0; c < 2; ++c)
        {
            float x = xs[c];
            for (int k = 0; k < stages; ++k)
            {
                const float y = as[c] * x + z[(size_t) c][(size_t) k];
                z[(size_t) c][(size_t) k] = x - as[c] * y;
                x = y;
            }
            xs[c] = x;
        }
        fbL = xs[0]; fbR = xs[1];
        L[i] = L[i] * (1.f - mix * 0.5f) + xs[0] * mix * 0.7f;
        R[i] = R[i] * (1.f - mix * 0.5f) + xs[1] * mix * 0.7f;
    }
}

//==============================================================================
// EQ
void EqFX::prepare (double s, int) { sr = s; last.fill (-1e9f); reset(); }
void EqFX::reset() { for (auto& c : bq) for (auto& b : c) b.reset(); }

void EqFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    std::array<float, 10> p {
        v.get (EqP::LowCut), v.get (EqP::LowFreq), v.get (EqP::LowGain), v.get (EqP::MidFreq), v.get (EqP::MidGain),
        v.get (EqP::MidQ), v.get (EqP::HighFreq), v.get (EqP::HighGain), v.get (EqP::HighCut), 0.f };
    if (p != last)
    {
        const float s = (float) sr;
        for (auto& c : bq)
        {
            c[0].setHP (p[0], 0.707f, s);
            c[1].setLowShelf (p[1], p[2], s);
            c[2].setPeak (p[3], p[5], p[4], s);
            c[3].setHighShelf (p[6], p[7], s);
            c[4].setLP (p[8], 0.707f, s);
        }
        last = p;
    }
    const bool lc = p[0] > 21.f, hc = p[8] < 19900.f;
    const bool ls = std::abs (p[2]) > 0.05f, ms = std::abs (p[4]) > 0.05f, hs = std::abs (p[7]) > 0.05f;
    float* ch[2] = { L, R };
    for (int c = 0; c < 2; ++c)
    {
        auto& b = bq[(size_t) c];
        float* x = ch[c];
        for (int i = 0; i < n; ++i)
        {
            float y = x[i];
            if (lc) y = b[0].process (y);
            if (ls) y = b[1].process (y);
            if (ms) y = b[2].process (y);
            if (hs) y = b[3].process (y);
            if (hc) y = b[4].process (y);
            x[i] = y;
        }
    }
}

//==============================================================================
// Compressor
void CompFX::prepare (double s, int) { sr = s; accLen = juce::jmax (64, (int) (s * 0.015)); reset(); }

void CompFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const int character = v.choice (CmpP::Character);
    if (character != lastChar) { butter.reset(); env = 0.f; lastChar = character; }
    if (character == 1)
    {
        // 2.12: BUTTER, after Airwindows ButterComp2; the meter shows its gain per ~15 ms
        const float makeup = dbToGain (v.get (CmpP::Makeup));
        const float mix = v.get (CmpP::Mix);
        for (int off = 0; off < n; off += 64)
        {
            const int m = juce::jmin (64, n - off);
            float inPk = 0.f;
            for (int i = 0; i < m; ++i) inPk = std::max (inPk, std::max (std::abs (L[off + i]), std::abs (R[off + i])));
            float grDb = 0.f;
            butter.process (L + off, R + off, m, v.get (CmpP::Butter), makeup, mix, sr, &grDb);
            float outPk = 0.f;
            for (int i = 0; i < m; ++i) outPk = std::max (outPk, std::max (std::abs (L[off + i]), std::abs (R[off + i])));
            accIn = std::max (accIn, gainToDb (inPk));
            accOut = std::max (accOut, gainToDb (outPk));
            accGr = std::min (accGr, grDb);
            env = grDb;
            accCount += m;
            if (accCount >= accLen)
            {
                const int w = meter.write.load (std::memory_order_relaxed);
                meter.gr[(size_t) w].store (accGr, std::memory_order_relaxed);
                meter.in[(size_t) w].store (accIn, std::memory_order_relaxed);
                meter.out[(size_t) w].store (accOut, std::memory_order_relaxed);
                meter.write.store ((w + 1) % CompMeter::kHist, std::memory_order_release);
                meter.grNow.store (accGr, std::memory_order_relaxed);
                meter.inNow.store (accIn, std::memory_order_relaxed);
                meter.outNow.store (accOut, std::memory_order_relaxed);
                accIn = accOut = -90.f; accGr = 0.f; accCount = 0;
            }
        }
        gr = env;
        return;
    }
    const float thr = v.get (CmpP::Thresh);
    const float ratio = juce::jmax (1.f, v.get (CmpP::Ratio));
    const float att = std::exp (-1.f / (v.get (CmpP::Attack) * 0.001f * (float) sr));
    const float rel = std::exp (-1.f / (v.get (CmpP::Release) * 0.001f * (float) sr));
    const float knee = v.get (CmpP::Knee);
    const float makeup = v.get (CmpP::Makeup);
    const float mix = v.get (CmpP::Mix);
    float maxGr = 0.f;
    for (int i = 0; i < n; ++i)
    {
        const float lvl = gainToDb (std::max (std::abs (L[i]), std::abs (R[i])));
        const float over = lvl - thr;
        float g;
        if (2.f * over < -knee) g = 0.f;
        else if (2.f * std::abs (over) <= knee && knee > 0.f) g = (1.f / ratio - 1.f) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.f * knee);
        else g = (1.f / ratio - 1.f) * over;
        env = g < env ? g + (env - g) * att : g + (env - g) * rel;
        maxGr = std::min (maxGr, env);
        const float gain = dbToGain (env + makeup);
        L[i] = L[i] * (1.f - mix) + L[i] * gain * mix;
        R[i] = R[i] * (1.f - mix) + R[i] * gain * mix;
        // display: peak levels and the deepest reduction per ~15 ms
        accIn = std::max (accIn, lvl);
        accOut = std::max (accOut, gainToDb (std::max (std::abs (L[i]), std::abs (R[i]))));
        accGr = std::min (accGr, env);
        if (++accCount >= accLen)
        {
            const int w = meter.write.load (std::memory_order_relaxed);
            meter.gr[(size_t) w].store (accGr, std::memory_order_relaxed);
            meter.in[(size_t) w].store (accIn, std::memory_order_relaxed);
            meter.out[(size_t) w].store (accOut, std::memory_order_relaxed);
            meter.write.store ((w + 1) % CompMeter::kHist, std::memory_order_release);
            meter.grNow.store (accGr, std::memory_order_relaxed);
            meter.inNow.store (accIn, std::memory_order_relaxed);
            meter.outNow.store (accOut, std::memory_order_relaxed);
            accIn = accOut = -90.f; accGr = 0.f; accCount = 0;
        }
    }
    gr = maxGr;
}

//==============================================================================
// Delay
void DelayFX::prepare (double s, int)
{
    sr = s;
    dl.prepare ((int) (s * 4.2)); dr.prepare ((int) (s * 4.2));
    const float apMs[] = { 4.77f, 3.59f, 12.7f, 9.3f };
    for (int i = 0; i < 4; ++i)
    {
        apL[(size_t) i].prepare ((int) (s * 0.03)); apR[(size_t) i].prepare ((int) (s * 0.03));
        apL[(size_t) i].len = (int) (apMs[i] * 0.001f * s); apR[(size_t) i].len = (int) (apMs[i] * 1.13f * 0.001f * s);
    }
    reset();
}
void DelayFX::reset()
{
    dl.clear(); dr.clear(); tL = tR = 0.f;
    hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset();
    for (auto& a : apL) a.d.clear();
    for (auto& a : apR) a.d.clear();
    lastLow = lastHigh = -1;
}

void DelayFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept
{
    int mode = v.choice (DlyP::Mode);
    if (mode == 2) mode = 3;                                  // majonez: the tape mode is gone, diffuse moved up
    const float s = (float) sr;
    float timeL, timeR;
    if (v.on (DlyP::Sync))
    {
        const float beat = 60.f / juce::jmax (20.f, info.bpm);
        timeL = (float) tempoDivisionBeats (v.choice (DlyP::DivL)) * beat;
        timeR = (float) tempoDivisionBeats (v.choice (DlyP::DivR)) * beat;
    }
    else { timeL = v.get (DlyP::TimeL) * 0.001f; timeR = v.get (DlyP::TimeR) * 0.001f; }
    const float maxT = 4.0f;
    const float targetL = clampf (timeL, 0.001f, maxT) * s, targetR = clampf (timeR, 0.001f, maxT) * s;
    if (tL <= 0.f) { tL = targetL; tR = targetR; }
    const bool freeze = v.on (DlyP::Freeze);
    const float fb = freeze ? 1.f : clampf (v.get (DlyP::Fb), 0.f, 1.05f);
    const float mix = v.get (DlyP::Mix);
    const float low = v.get (DlyP::LowCut), high = v.get (DlyP::HighCut);
    if (low != lastLow || high != lastHigh)
    {
        hpL.setHP (low, 0.6f, s); hpR.setHP (low, 0.6f, s);
        const float hc = mode == 2 ? juce::jmin (high, 6500.f) : high;
        lpL.setLP (hc, 0.6f, s); lpR.setLP (hc, 0.6f, s);
        lastLow = low; lastHigh = high;
    }
    const float modDepth = v.get (DlyP::ModDepth) * (mode == 2 ? 3.f : 1.f);
    const float modRate = v.get (DlyP::ModRate);
    const float sat = v.get (DlyP::Sat) + (mode == 2 ? 0.25f : 0.f);
    const float diffuse = mode == 3 ? juce::jmax (0.55f, v.get (DlyP::Diffuse)) : v.get (DlyP::Diffuse);
    const float width = v.get (DlyP::Width);
    const float duck = v.get (DlyP::Duck);
    const float satG = 1.f + sat * 4.f, satC = 1.f / std::sqrt (satG);
    for (auto& a : apL) a.g = diffuse * 0.62f;
    for (auto& a : apR) a.g = diffuse * 0.62f;
    const float slew = 1.f - std::exp (-1.f / (0.12f * s));
    const float duckA = std::exp (-1.f / (0.005f * s)), duckR = std::exp (-1.f / (0.25f * s));
    for (int i = 0; i < n; ++i)
    {
        tL += (targetL - tL) * slew; tR += (targetR - tR) * slew;
        lfo = wrapPhase (lfo + modRate / s);
        float m = std::sin (kTwoPi * lfo);
        if (mode == 2)
        {
            wowPhase = wrapPhase (wowPhase + 7.3f / s);
            if (rng.uni() < 0.0005f) driftTarget = rng.bi();
            drift += (driftTarget - drift) * 0.0002f;
            m = m * 0.6f + drift * 0.4f + std::sin (kTwoPi * wowPhase) * 0.08f;
        }
        const float md = modDepth * 0.004f * s * m;
        const float inL = L[i], inR = R[i];
        float wl = dl.tapCubic (juce::jmax (1.f, tL + md));
        float wr = dr.tapCubic (juce::jmax (1.f, tR - md * 0.7f));
        // feedback processing
        float fl = wl, fr = wr;
        if (! freeze)
        {
            fl = lpL.process (hpL.process (fl)); fr = lpR.process (hpR.process (fr));
            if (sat > 0.001f) { fl = fastTanh (fl * satG) * satC; fr = fastTanh (fr * satG) * satC; }
        }
        if (diffuse > 0.01f) for (int k = 0; k < 4; ++k) { fl = apL[(size_t) k].process (fl); fr = apR[(size_t) k].process (fr); }
        const float gIn = freeze ? 0.f : 1.f;
        if (mode == 1) { dl.push ((inL + inR) * 0.5f * gIn + fr * fb); dr.push (fl * fb); }
        else { dl.push (inL * gIn + fl * fb); dr.push (inR * gIn + fr * fb); }
        // ducking
        const float lvl = std::max (std::abs (inL), std::abs (inR));
        duckEnv = lvl > duckEnv ? lvl + (duckEnv - lvl) * duckA : lvl + (duckEnv - lvl) * duckR;
        const float dg = 1.f - duck * clamp01 (duckEnv * 3.f);
        const float mid = (wl + wr) * 0.5f, side = (wl - wr) * 0.5f * width;
        wl = (mid + side) * dg; wr = (mid - side) * dg;
        L[i] = inL * juce::jmin (1.f, 2.f * (1.f - mix)) + wl * juce::jmin (1.f, 2.f * mix);
        R[i] = inR * juce::jmin (1.f, 2.f * (1.f - mix)) + wr * juce::jmin (1.f, 2.f * mix);
    }
}

//==============================================================================
// Reverb: modulated 16-line FDN with Hadamard mixing, in-loop allpass diffusion,
// frequency dependent decay, input diffusion, early reflections and shimmer.
namespace
{
const float kLineMs[ReverbFX::kLines] = { 37.1f, 41.9f, 47.3f, 53.3f, 58.7f, 64.9f, 71.3f, 77.9f,
                                          84.1f, 90.7f, 97.1f, 104.3f, 111.1f, 118.7f, 126.1f, 133.9f };
const float kLineAPms[ReverbFX::kLines] = { 3.1f, 4.3f, 5.3f, 3.7f, 6.1f, 4.9f, 7.3f, 5.9f, 3.3f, 6.7f, 4.1f, 8.3f, 5.1f, 7.9f, 4.7f, 9.1f };
const float kSignL[ReverbFX::kLines] = { 1, -1, 1, 1, -1, 1, -1, -1, 1, 1, -1, 1, -1, 1, 1, -1 };
const float kSignR[ReverbFX::kLines] = { 1, 1, -1, 1, 1, -1, -1, 1, -1, 1, 1, -1, -1, -1, 1, 1 };
inline void hadamard16 (float* x) noexcept
{
    for (int h = 1; h < 16; h <<= 1)
        for (int i = 0; i < 16; i += h * 2)
            for (int j = i; j < i + h; ++j) { const float a = x[j], b = x[j + h]; x[j] = a + b; x[j + h] = a - b; }
    for (int i = 0; i < 16; ++i) x[i] *= 0.25f;
}
struct ModeInfo { float scale; int numIn; float inMs[8]; float inG; float er; };
const ModeInfo kModes[5] = {
    { 0.42f, 4, { 1.3f, 2.9f, 4.3f, 6.1f }, 0.62f, 1.0f },                                  // Room
    { 1.0f, 6, { 2.4f, 3.7f, 6.3f, 9.1f, 12.7f, 16.3f }, 0.68f, 0.6f },                     // Hall
    { 0.62f, 6, { 1.1f, 1.7f, 2.9f, 4.1f, 5.9f, 7.9f }, 0.74f, 0.0f },                       // Plate
    { 2.1f, 8, { 4.3f, 7.1f, 11.3f, 17.9f, 23.3f, 29.7f, 37.1f, 44.9f }, 0.72f, 0.2f },      // Cloud
    { 1.15f, 6, { 2.4f, 3.7f, 6.3f, 9.1f, 12.7f, 16.3f }, 0.68f, 0.3f } };                  // Shimmer
}

void ReverbFX::prepare (double s, int)
{
    sr = s;
    preL.prepare ((int) (s * 0.55)); preR.prepare ((int) (s * 0.55));
    for (auto& a : inL) a.prepare ((int) (s * 0.06));
    for (auto& a : inR) a.prepare ((int) (s * 0.06));
    for (int i = 0; i < kLines; ++i)
    {
        lines[(size_t) i].prepare ((int) (s * (kLineMs[i] * 0.001f * 1.6f * 2.1f + 0.01f)));
        lineAP[(size_t) i].prepare ((int) (s * 0.02));
        modRate[(size_t) i] = 0.11f + 0.07f * (float) i;
        modPhase[(size_t) i] = (float) i / (float) kLines;
    }
    erL.prepare ((int) (s * 0.25)); erR.prepare ((int) (s * 0.25));
    shimL.prepare ((int) (s * 0.2)); shimR.prepare ((int) (s * 0.2));
    shimL.window = shimR.window = (float) (s * 0.08);
    shimLP.setLP (5500.f, (float) s); shimLPR.a = shimLP.a;
    shimHP.setLP (220.f, (float) s); shimHPR.a = shimHP.a;
    reset();
}

void ReverbFX::reset()
{
    preL.clear(); preR.clear();
    for (auto& a : inL) a.d.clear();
    for (auto& a : inR) a.d.clear();
    for (auto& l : lines) l.clear();
    for (auto& a : lineAP) a.d.clear();
    erL.clear(); erR.clear();
    shimL.d.clear(); shimR.d.clear();
    lpState.fill (0.f); loState.fill (0.f);
    shimFbL = shimFbR = duckEnv = 0.f;
    lastMode = -1;
    inLoL.reset(); inLoR.reset(); inHiL.reset(); inHiR.reset();
}

void ReverbFX::configure (int mode, float size, float diffusion)
{
    const auto& mi = kModes[juce::jlimit (0, 4, mode)];
    const float scale = mi.scale * (0.35f + 1.25f * size);
    const float s = (float) sr;
    for (int i = 0; i < kLines; ++i)
    {
        baseLen[(size_t) i] = kLineMs[i] * 0.001f * s * scale;
        lineAP[(size_t) i].len = juce::jmax (2, (int) (kLineAPms[i] * 0.001f * s * juce::jmin (1.5f, 0.6f + scale * 0.5f)));
        lineAP[(size_t) i].g = (i & 1 ? -1.f : 1.f) * (0.25f + 0.35f * diffusion);
    }
    for (int k = 0; k < 8; ++k)
    {
        inL[(size_t) k].len = juce::jmax (2, (int) (mi.inMs[k] * 0.001f * s * juce::jmin (2.f, 0.5f + size)));
        inR[(size_t) k].len = juce::jmax (2, (int) (mi.inMs[k] * 1.087f * 0.001f * s * juce::jmin (2.f, 0.5f + size)));
        inL[(size_t) k].g = inR[(size_t) k].g = mi.inG * diffusion;
    }
}

void ReverbFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const int mode = v.choice (RvbP::Mode);
    const float size = v.get (RvbP::Size);
    const float diffusion = v.get (RvbP::Diffusion);
    if (mode != lastMode || std::abs (size - lastSize) > 0.002f)
    {
        if (mode != lastMode) for (auto& l : lines) l.clear();
        configure (mode, size, diffusion);
        lastMode = mode; lastSize = size;
    }
    else
    {
        for (int k = 0; k < 8; ++k) inL[(size_t) k].g = inR[(size_t) k].g = kModes[mode].inG * diffusion;
        for (int i = 0; i < kLines; ++i) lineAP[(size_t) i].g = (i & 1 ? -1.f : 1.f) * (0.25f + 0.35f * diffusion);
    }
    const auto& mi = kModes[mode];
    const float s = (float) sr;
    const bool freeze = v.on (RvbP::Freeze);
    const float decay = v.get (RvbP::Decay);
    const float damp = v.get (RvbP::Damp);
    const float bass = v.get (RvbP::Bass);
    const float alpha = 1.f - damp * 0.88f;
    for (int i = 0; i < kLines; ++i)
    {
        const float Ls = baseLen[(size_t) i] + (float) lineAP[(size_t) i].len;
        if (freeze) { gain[(size_t) i] = 1.f; lpCoef[(size_t) i] = 0.f; loGain[(size_t) i] = 1.f; continue; }
        const float g = std::pow (10.f, -3.f * Ls / (decay * s));
        gain[(size_t) i] = g;
        float b = (std::log (10.f) / 4.f) * std::log10 (g) * (1.f - 1.f / (alpha * alpha));
        lpCoef[(size_t) i] = clampf (b, 0.f, 0.97f);
        const float gLo = std::pow (10.f, -3.f * Ls / (decay * bass * s));
        loGain[(size_t) i] = juce::jmin (gLo / g, 1.f / g * 0.9995f);
    }
    const float lowCut = v.get (RvbP::LowCut), highCut = v.get (RvbP::HighCut);
    if (lowCut != lastLow || highCut != lastHigh)
    {
        inLoL.setHP (lowCut, 0.6f, s); inLoR.setHP (lowCut, 0.6f, s);
        inHiL.setLP (highCut, 0.6f, s); inHiR.setLP (highCut, 0.6f, s);
        lastLow = lowCut; lastHigh = highCut;
    }
    const float mix = v.get (RvbP::Mix);
    const float pre = v.get (RvbP::Predelay) * 0.001f * s;
    const float modDepth = v.get (RvbP::ModDepth) * 0.0016f * s * (mode == 3 ? 2.2f : 1.f) * juce::jmin (1.5f, 0.5f + size);
    const float modRateMul = v.get (RvbP::ModRate);
    const float shimmer = mode == 4 ? v.get (RvbP::Shimmer) : 0.f;
    static const float shimRatios[] = { 2.f, 1.4983f, 2.9966f, 4.f, 0.5f };
    shimL.ratio = shimR.ratio = shimRatios[juce::jlimit (0, 4, v.choice (RvbP::ShimPitch))];
    const float width = v.get (RvbP::Width);
    const float duck = v.get (RvbP::Duck);
    const float early = v.get (RvbP::Early) * mi.er;
    const float dryG = juce::jmin (1.f, 2.f * (1.f - mix)), wetG = juce::jmin (1.f, 2.f * mix);
    const float duckA = std::exp (-1.f / (0.005f * s)), duckR = std::exp (-1.f / (0.3f * s));
    const float loA = std::exp (-kTwoPi * 250.f / s);
    const float erScale = juce::jmin (1.f, 0.3f + size);
    static const float erT[8] = { 0.0043f, 0.0097f, 0.0151f, 0.0211f, 0.0293f, 0.0371f, 0.0463f, 0.0587f };
    static const float erG[8] = { 0.84f, -0.71f, 0.62f, -0.55f, 0.47f, -0.39f, 0.33f, -0.26f };

    float y[kLines], o[kLines];
    float modOff[kLines], modInc[kLines];
    for (int i = 0; i < n; ++i)
    {
        if ((i & 15) == 0)
        {
            for (int k = 0; k < kLines; ++k)
            {
                auto& mp = modPhase[(size_t) k];
                mp = wrapPhase (mp + modRate[(size_t) k] * modRateMul * 16.f / s);
                if (rng.uni() < 0.01f) randTarget[(size_t) k] = rng.bi();
                randCur[(size_t) k] += (randTarget[(size_t) k] - randCur[(size_t) k]) * 0.02f;
                float sn, cs; fastSinCos (kTwoPi * mp, sn, cs);
                const float target = modDepth * (0.65f * sn + 0.35f * randCur[(size_t) k]);
                const float cur = (i == 0 && len[(size_t) k] == 0.f) ? target : len[(size_t) k];
                modOff[k] = cur; modInc[k] = (target - cur) / 16.f;
            }
        }
        // input stage
        preL.push (L[i]); preR.push (R[i]);
        float xl = pre > 1.f ? preL.tapLinear (pre) : L[i];
        float xr = pre > 1.f ? preR.tapLinear (pre) : R[i];
        const float lvl = std::max (std::abs (L[i]), std::abs (R[i]));
        duckEnv = lvl > duckEnv ? lvl + (duckEnv - lvl) * duckA : lvl + (duckEnv - lvl) * duckR;
        xl = inHiL.process (inLoL.process (xl)); xr = inHiR.process (inLoR.process (xr));
        erL.push (xl); erR.push (xr);
        if (freeze) { xl = 0.f; xr = 0.f; }
        for (int k = 0; k < mi.numIn; ++k) { xl = inL[(size_t) k].process (xl); xr = inR[(size_t) k].process (xr); }
        // tank
        float wl = 0.f, wr = 0.f;
        for (int k = 0; k < kLines; ++k)
        {
            modOff[k] += modInc[k];
            len[(size_t) k] = modOff[k];
            float sgl = lines[(size_t) k].tapCubic (juce::jmax (2.f, baseLen[(size_t) k] + modOff[k]));
            sgl = lineAP[(size_t) k].process (sgl);
            float& lp = lpState[(size_t) k];
            lp = (1.f - lpCoef[(size_t) k]) * sgl + lpCoef[(size_t) k] * lp;
            float& lo = loState[(size_t) k];
            lo = lp + loA * (lo - lp);
            const float d = (lp + lo * (loGain[(size_t) k] - 1.f)) * gain[(size_t) k];
            o[k] = d; y[k] = d;
            wl += kSignL[k] * d; wr += kSignR[k] * d;
        }
        hadamard16 (y);
        if (shimmer > 0.001f)
        {
            // pitch-shift part of the feedback network itself: crossfading direct and shifted
            // feedback keeps the loop gain <= the line gains, so the shimmer can never run away
            float a = shimL.process ((y[0] + y[2]) * 0.7071f), b = shimR.process ((y[1] + y[3]) * 0.7071f);
            a = shimLP.lp (a); b = shimLPR.lp (b);
            a -= shimHP.lp (a); b -= shimHPR.lp (b);
            shimFbL = fastTanh (a); shimFbR = fastTanh (b);
            const float sh = shimmer * 0.85f;
            for (int k = 0; k < 4; ++k) y[k] = y[k] * (1.f - sh) + ((k & 1) ? shimFbR : shimFbL) * sh * 0.7071f;
        }
        for (int k = 0; k < kLines; ++k)
        {
            const float in = (k & 1) ? xr : xl;
            float u = y[k] + in * (((k >> 1) & 1) ? -0.5f : 0.5f);
            if (! std::isfinite (u)) u = 0.f;
            lines[(size_t) k].push (u);
        }
        juce::ignoreUnused (o);
        wl *= 0.3f; wr *= 0.3f;
        if (early > 0.001f)
        {
            float el = 0.f, er = 0.f;
            for (int t = 0; t < 8; ++t)
            {
                el += erL.tap ((int) (erT[t] * s * erScale)) * erG[t];
                er += erR.tap ((int) (erT[t] * 1.13f * s * erScale)) * erG[t];
            }
            wl += el * early * 0.5f; wr += er * early * 0.5f;
        }
        const float mid = (wl + wr) * 0.5f, side = (wl - wr) * 0.5f * width;
        const float dg = 1.f - duck * clamp01 (duckEnv * 3.f);
        L[i] = L[i] * dryG + (mid + side) * wetG * dg;
        R[i] = R[i] * dryG + (mid - side) * wetG * dg;
    }
}

//==============================================================================
// Spring reverb: dispersive stretched-allpass chirp loops (after Valimaki/Parker/Abel)
void SpringTank::prepare (double s)
{
    sr = s;
    const float det[kSprings] = { 1.f, 1.071f, 0.932f };
    const float pan[kSprings] = { -1.f, 0.15f, 1.f };          // with all three (fewer: see process)
    for (int i = 0; i < kSprings; ++i)
    {
        auto& sp = springs[(size_t) i];
        sp.ap.assign ((size_t) kMaxStages * kMaxK, 0.f);
        sp.loop.prepare ((int) (s * 0.25)); sp.loopHf.prepare ((int) (s * 0.12));
        sp.detune = det[i]; sp.pan = pan[i];
        sp.modPh = (float) i * 0.37f;
    }
    envA = 1.f - std::exp (-1.f / (0.1f * (float) s));
    gainA = 1.f - std::exp (-32.f / (0.2f * (float) s));      // updated every 32 samples
    reset();
}

void SpringTank::reset()
{
    for (auto& sp : springs)
    {
        std::fill (sp.ap.begin(), sp.ap.end(), 0.f);
        sp.hf.fill (0.f); sp.loop.clear(); sp.loopHf.clear();
        sp.lp.z = sp.lpHf.z = 0.f; sp.bp.reset();          // (the coefficients stay: configure() owns them)
        sp.env = 0.f; sp.gain = 1.f;
    }
    pos = 0; evenCount = 0;
}

void SpringTank::configure (const Settings& st) noexcept
{
    const float s = (float) sr;
    int newK = juce::jlimit (2, kMaxK, (int) std::round ((13.f - 7.f * st.tension) * s / 44100.f));
    if (newK != K) { K = newK; for (auto& sp : springs) std::fill (sp.ap.begin(), sp.ap.end(), 0.f); pos = 0; }
    count = juce::jlimit (1, kSprings, st.count);
    stages = juce::jlimit (20, kMaxStages, (int) (50.f + 70.f * st.drip));
    a = 0.52f + 0.2f * st.drip;
    length = st.length; width = st.width;
    toneHz = 1500.f * std::pow (5.3f, st.tone);
    for (int i = 0; i < count; ++i)
    {
        auto& sp = springs[(size_t) i];
        sp.lp.setLP (toneHz, s); sp.lpHf.setLP (juce::jmin (toneHz * 2.f, s * 0.45f), s);
        sp.bp.setPeak (toneHz * 0.45f, 0.8f, 3.f, s);
        const float loopSec = (0.028f + 0.055f * length) * sp.detune;
        sp.fb = std::pow (10.f, -3.f * loopSec / st.decay);
        sp.fbHf = std::pow (10.f, -3.f * loopSec * 0.5f / (st.decay * 0.6f));
    }
}

void SpringTank::process (float x, float& wl, float& wr) noexcept
{
    const float s = (float) sr;
    const float aHf = -0.62f;
    wl = wr = 0.f;
    for (int si = 0; si < count; ++si)
    {
        auto& sp = springs[(size_t) si];
        sp.modPh = wrapPhase (sp.modPh + 0.37f / s);
        const float loopSamples = (0.028f + 0.055f * length) * sp.detune * s;
        const float mod = std::sin (kTwoPi * sp.modPh) * 0.0004f * s + rng.bi() * 0.3f;
        // low frequency chirp path
        float u = x + sp.fb * sp.loop.tapCubic (juce::jmax (1.f, loopSamples + mod));     // 2.14: cubic
        float* st = sp.ap.data();
        for (int m = 0; m < stages; ++m)
        {
            float& wv = st[m * kMaxK + pos];
            const float wOld = wv;
            const float wNew = u - a * wOld;
            u = a * wNew + wOld;
            wv = wNew;
        }
        u = sp.lp.lp (u);
        if (! std::isfinite (u)) u = 0.f;
        sp.loop.push (u);
        // high frequency chirp path
        float h = x * 0.3f + sp.fbHf * sp.loopHf.tapCubic (juce::jmax (1.f, loopSamples * 0.43f));
        for (int m = 0; m < kHfStages; ++m)
        {
            const float yv = aHf * h + sp.hf[(size_t) m];
            sp.hf[(size_t) m] = h - aHf * yv;
            h = yv;
        }
        h = sp.lpHf.lp (h);
        sp.loopHf.push (h);
        const float yv = sp.bp.process (u + h * 0.22f);
        // 2.15: the springs spread evenly over the stereo field for every count: one in the middle (as a single
        // tank is mono), two left and right, three left, middle, right (before, one sat left and two leaned left)
        static const float pans[kSprings][kSprings] = { { 0.f, 0.f, 0.f }, { -1.f, 1.f, 0.f }, { -1.f, 0.f, 1.f } };
        const float p = pans[count - 1][si] * width;
        // each spring rings louder or softer with what you play (its loop's resonances against your notes): spread
        // left and right as they are, the wet would lean. Their levels are evened out, slowly, so it stays centred
        sp.env += (yv * yv - sp.env) * envA;
        const float yb = yv * sp.gain;
        wl += yb * (1.f - p) * 0.5f; wr += yb * (1.f + p) * 0.5f;
    }
    if (count > 1 && ++evenCount >= 32)
    {
        evenCount = 0;
        float mean = 0.f;
        for (int si = 0; si < count; ++si) mean += springs[(size_t) si].env;
        mean /= (float) count;
        if (mean > 1e-12f)              // (nothing ringing: leave them as they are)
            for (int si = 0; si < count; ++si)
            {
                auto& sp = springs[(size_t) si];
                const float target = juce::jlimit (0.5f, 2.f, std::sqrt (mean / (sp.env + 1e-20f)));
                sp.gain += (target - sp.gain) * gainA;
            }
    }
    pos = (pos + 1) % K;
    const float norm = 1.f / std::sqrt ((float) count);
    wl *= norm; wr *= norm;
}

void SpringFX::prepare (double s, int)
{
    sr = s;
    tank.prepare (s);
    preHP.setHP (90.f, 0.7f, (float) s);
    reset();
}

void SpringFX::reset()
{
    tank.reset();
    preHP.reset(); preLP.reset();
}

void SpringFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const float s = (float) sr;
    const float mix = v.get (SprP::Mix);
    SpringTank::Settings st;
    st.decay = v.get (SprP::Decay);
    st.tension = v.get (SprP::Tension);
    st.length = v.get (SprP::Length);
    st.count = juce::jlimit (1, SpringTank::kSprings, v.choice (SprP::Count_) + 1);
    st.tone = v.get (SprP::Tone);
    st.drip = v.get (SprP::Drip);
    st.width = v.get (SprP::Width);
    const float drive = v.get (SprP::Drive);
    tank.configure (st);
    preLP.setLP (juce::jmin (tank.toneHz * 1.4f, s * 0.45f), 0.7f, s);
    const float dg = 1.f + drive * 6.f, dc = 1.f / std::sqrt (dg);
    const float dryG = juce::jmin (1.f, 2.f * (1.f - mix)), wetG = juce::jmin (1.f, 2.f * mix) * 0.7f;
    for (int i = 0; i < n; ++i)
    {
        float x = (L[i] + R[i]) * 0.5f;
        x = preLP.process (preHP.process (x));
        x = fastTanh (x * dg) * dc;
        float wl, wr;
        tank.process (x, wl, wr);
        L[i] = L[i] * dryG + wl * wetG;
        R[i] = R[i] * dryG + wr * wetG;
    }
}

//==============================================================================
// Tape: Jiles-Atherton hysteresis (2x oversampled), record/playback EQ, head bump,
// gap loss, wow & flutter, hiss and dropouts
static inline float langevin (float q) noexcept
{
    if (std::abs (q) < 1e-3f) return q / 3.f;
    if (std::abs (q) > 30.f) return (q > 0 ? 1.f : -1.f) - 1.f / q;
    return 1.f / std::tanh (q) - 1.f / q;
}
static inline float langevinD (float q) noexcept
{
    if (std::abs (q) < 1e-3f) return 1.f / 3.f;
    if (std::abs (q) > 30.f) return 1.f / (q * q);
    const float sh = std::sinh (q);
    return 1.f / (q * q) - 1.f / (sh * sh);
}

float TapeFX::Hyst::process (float H, float Ms, float a, float alpha, float k, float c) noexcept
{
    const float dH = H - Hprev;
    auto f = [&] (float Mv, float Hv) {
        const float Q = (Hv + alpha * Mv) / a;
        const float Lq = langevin (Q), Ld = langevinD (Q);
        const float Mdiff = Ms * Lq - Mv;
        const float delta = dH >= 0.f ? 1.f : -1.f;
        const float deltaM = (delta > 0.f) == (Mdiff > 0.f) ? 1.f : 0.f;
        float den1 = (1.f - c) * delta * k - alpha * Mdiff;
        if (std::abs (den1) < 1e-6f) den1 = den1 < 0 ? -1e-6f : 1e-6f;
        const float t1 = (1.f - c) * deltaM * Mdiff / den1;
        const float t2 = c * Ms / a * Ld;
        float den2 = 1.f - c * alpha * Ms / a * Ld;
        if (std::abs (den2) < 1e-6f) den2 = 1e-6f;
        return (t1 + t2) / den2 * dH;
    };
    const float k1 = f (M, Hprev);
    const float k2 = f (M + 0.5f * k1, 0.5f * (H + Hprev));
    M += k2;
    if (! std::isfinite (M)) M = 0.f;
    M = clampf (M, -Ms * 1.2f, Ms * 1.2f);
    Hprev = H;
    return M;
}

void TapeFX::prepare (double s, int maxBlock)
{
    sr = s;
    os = std::make_unique<juce::dsp::Oversampling<float>> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
    os->initProcessing ((size_t) maxBlock);
    wowL.prepare ((int) (s * 0.05)); wowR.prepare ((int) (s * 0.05));
    tt9.prepare (s);
    reset();
}

void TapeFX::reset()
{
    if (os) os->reset();
    for (auto& h : hy) h = Hyst();
    for (auto* arr : { &preEmph, &deEmph, &bump, &loss1, &loss2, &hissF }) for (auto& b : *arr) b.reset();
    dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.f;
    wowL.clear(); wowR.clear();
    lastSpeed = -1; lastTone = -9.f; lastBump = -1.f; lastAge = -1.f;
    dropEnv = dropTarget = 1.f; dropTimer = 0;
    tt9.reset(); lastModel = -1;
}

void TapeFX::ageAndHiss (float& l, float& r, float age, float hissG) noexcept
{
    const float s = (float) sr;
    // dropouts
    if (age > 0.001f)
    {
        if (--dropTimer <= 0)
        {
            dropTimer = (int) (s * (0.2f + rng.uni() * 3.f / (0.2f + age)));
            dropTarget = rng.uni() < age * 0.7f ? 1.f - age * (0.3f + 0.5f * rng.uni()) : 1.f;
        }
        dropEnv += (dropTarget - dropEnv) * 0.002f;
        if (dropTimer < (int) (s * 0.05f)) dropTarget = 1.f;
        l *= dropEnv; r *= dropEnv;
    }
    if (hissG > 0.f) { l += hissF[0].process (rng.bi()) * hissG; r += hissF[1].process (rng.bi()) * hissG; }
}

void TapeFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const float s = (float) sr;
    const float drive = v.get (TapP::Drive);
    const float sat = v.get (TapP::Sat);
    const float bias = v.get (TapP::Bias);
    const int speed = v.choice (TapP::Speed);
    const float wow = v.get (TapP::Wow);
    const float flutter = v.get (TapP::Flutter);
    const float hiss = v.get (TapP::Hiss);
    const float age = v.get (TapP::Age);
    const float tone = v.get (TapP::Tone);
    const float bmp = v.get (TapP::Bump);
    const float mix = v.get (TapP::Mix);
    const float outG = dbToGain (v.get (TapP::Out));
    static const float bumpHz[] = { 52.f, 78.f, 115.f };
    static const float lossHz[] = { 9500.f, 14500.f, 19000.f };
    static const float emphHz[] = { 1800.f, 3000.f, 4500.f };
    if (speed != lastSpeed || tone != lastTone || bmp != lastBump || age != lastAge)
    {
        for (int c = 0; c < 2; ++c)
        {
            preEmph[(size_t) c].setHighShelf (emphHz[speed], 6.f, s);
            deEmph[(size_t) c].setHighShelf (emphHz[speed], -6.f, s);
            bump[(size_t) c].setPeak (bumpHz[speed], 1.1f, bmp * 5.f, s);
            loss1[(size_t) c].setLP (juce::jmin (s * 0.45f, lossHz[speed] * (1.f - age * 0.55f)), 0.6f, s);
            loss2[(size_t) c].setHighShelf (3500.f, tone * 6.f, s);
            hissF[(size_t) c].setHP (700.f, 0.5f, s);
        }
        lastSpeed = speed; lastTone = tone; lastBump = bmp; lastAge = age;
    }
    float dryL[2048], dryR[2048];
    std::copy (L, L + n, dryL); std::copy (R, R + n, dryR);
    const float hissG = hiss > 0.001f ? dbToGain (-78.f + hiss * 42.f) : 0.f;
    const int model = v.choice (TapP::Model);
    if (model != lastModel) { tt9.reset(); lastModel = model; }
    if (model == 1)
    {
        // 2.12: TOTAPE9, after Airwindows ToTape9
        aw::ToTape9::Knobs k;
        k.input = 0.25 + 0.5 * drive;
        k.tilt = 0.5 * (tone + 1.f);
        k.shape = v.get (TapP::Shape);
        k.flutter = flutter;
        k.flutSpd = v.get (TapP::FlutSpd);
        k.bias = bias;
        k.headBump = bmp;
        k.headFreq = v.get (TapP::HeadFrq);
        k.output = 0.5;
        tt9.process (L, R, n, k);
        const float makeup = 1.f / (float) (k.input * 2.0);      // pushed harder: more tape, a little louder
        for (int i = 0; i < n; ++i)
        {
            float l = L[i] * makeup, r = R[i] * makeup;
            ageAndHiss (l, r, age, hissG);
            L[i] = (dryL[i] + (l - dryL[i]) * mix) * outG;
            R[i] = (dryR[i] + (r - dryR[i]) * mix) * outG;
        }
        return;
    }
    const float inG = dbToGain (-4.f + drive * 20.f);
    for (int i = 0; i < n; ++i) { L[i] = preEmph[0].process (L[i] * inG); R[i] = preEmph[1].process (R[i] * inG); }
    // hysteresis at 2x
    const float Ms = 0.5f + 1.5f * (1.f - sat);
    const float a = Ms / (0.01f + 6.f * (0.25f + drive * 0.75f) * (0.3f + sat * 0.7f));
    const float alpha = 1.6e-3f, k = 0.47875f;
    const float c = clampf (std::sqrt (juce::jmax (0.f, 1.f - bias)) - 0.01f, 0.01f, 0.99f);
    // small-signal makeup (static estimate)
    const float makeup = (1.f + drive * drive * 0.8f) / juce::jmax (0.05f, (c * Ms / a / 3.f) / (1.f - c * alpha * Ms / a / 3.f)) / inG;
    {
        float* chans[2] = { L, R };
        juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
        auto up = os->processSamplesUp (block);
        for (int ch = 0; ch < 2; ++ch)
        {
            float* x = up.getChannelPointer ((size_t) ch);
            auto& h = hy[(size_t) ch];
            for (size_t i = 0; i < up.getNumSamples(); ++i) x[i] = h.process (x[i], Ms, a, alpha, k, c) * makeup;
        }
        os->processSamplesDown (block);
    }
    // 2.15: what the hysteresis leaves magnetised is no sound: a playback head only hears the flux change
    const float dcR = std::exp (-kTwoPi * 5.f / s);
    for (int i = 0; i < n; ++i)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            float& x = ch == 0 ? L[i] : R[i];
            const float y = x - dcX[ch] + dcR * dcY[ch];
            dcX[ch] = x; dcY[ch] = std::abs (y) < 1e-20f ? 0.f : y;
            x = y;
        }
        float l = deEmph[0].process (L[i]), r = deEmph[1].process (R[i]);
        l = bump[0].process (l); r = bump[1].process (r);
        l = loss2[0].process (loss1[0].process (l)); r = loss2[1].process (loss1[1].process (r));
        // wow & flutter
        wowPh = wrapPhase (wowPh + 0.55f / s);
        flPh = wrapPhase (flPh + 7.3f / s);
        flPh2 = wrapPhase (flPh2 + 11.7f / s);
        if (rng.uni() < 0.0004f) wowRandT = rng.bi();
        wowRand += (wowRandT - wowRand) * 0.0003f;
        const float wm = wow * 0.0028f * s * (0.65f * std::sin (kTwoPi * wowPh) + 0.35f * wowRand);
        const float fm = flutter * 0.00014f * s * (std::sin (kTwoPi * flPh) + 0.5f * std::sin (kTwoPi * flPh2));
        wowL.push (l); wowR.push (r);
        const float base = 0.004f * s;
        l = wowL.tapCubic (base + wm + fm);
        r = wowR.tapCubic (base + wm * 0.92f + fm * 1.07f);
        ageAndHiss (l, r, age, hissG);
        L[i] = (dryL[i] + (l - dryL[i]) * mix) * outG;
        R[i] = (dryR[i] + (r - dryR[i]) * mix) * outG;
    }
}

//==============================================================================
struct LimiterFX::Env
{
    signalsmith::envelopes::PeakHold<float> hold { 1 << 12 };
    signalsmith::envelopes::BoxStackFilter<float> smooth { 1 << 12, 3 };
};
LimiterFX::LimiterFX() : env (std::make_unique<Env>()) {}
LimiterFX::~LimiterFX() = default;

void LimiterFX::prepare (double s)
{
    look = juce::jlimit (8, (1 << 12) - 4, (int) (s * 0.0015));
    dl.prepare (look + 4); dr.prepare (look + 4);
    peakBuf.assign ((size_t) look, 0.f);
    rel = std::exp (-1.f / (0.08f * (float) s));
    gain = 1.f; held = 1.f;
    // (held 10 ms past the look-ahead: the gain does not ride the cycles of a bass note; the smoothing stays as long as
    // the look-ahead, so the gain is still down before each peak)
    env->hold.set (juce::jmin ((1 << 12) - 1, look + (int) (s * 0.01))); env->hold.reset (1.f);
    env->smooth.set (look); env->smooth.reset (1.f);
}

void LimiterFX::process (float* L, float* R, int n) noexcept
{
    const float ceiling = 0.966f;
    float minGain = 1.f;
    if (! as213)
    {
        // (in "how far over" terms, >= 1: the peak hold keeps the largest)
        for (int i = 0; i < n; ++i)
        {
            const float pk = std::max (std::abs (L[i]), std::abs (R[i]));
            const float over = std::max (1.f, pk / ceiling);
            const float h = env->hold (over);
            held = std::max (h, 1.f + (held - 1.f) * rel);                // the release: back towards no reduction
            const float sm = env->smooth (held);
            gain = 1.f / sm;
            dl.push (L[i]); dr.push (R[i]);
            // the audio as late as the look-ahead (the smoothing's whole length behind the gain)
            L[i] = clampf (dl.tap (look - 1) * gain, -1.f, 1.f);
            R[i] = clampf (dr.tap (look - 1) * gain, -1.f, 1.f);
            minGain = std::min (minGain, gain);
        }
        grDb.store (gainToDb (minGain), std::memory_order_relaxed);
        return;
    }
    for (int i = 0; i < n; ++i)
    {
        const float pk = std::max (std::abs (L[i]), std::abs (R[i]));
        peakBuf[(size_t) pbPos] = pk; pbPos = (pbPos + 1) % look;
        float mx = 0.f;
        for (float p : peakBuf) mx = std::max (mx, p);
        const float target = mx > ceiling ? ceiling / mx : 1.f;
        gain = target < gain ? gain + (target - gain) * 0.25f : target + (gain - target) * rel;
        dl.push (L[i]); dr.push (R[i]);
        L[i] = clampf (dl.tap (look - 1) * gain, -1.f, 1.f);
        R[i] = clampf (dr.tap (look - 1) * gain, -1.f, 1.f);
        minGain = std::min (minGain, gain);
    }
    grDb.store (gainToDb (minGain), std::memory_order_relaxed);
}

//==============================================================================
//==============================================================================
// Modular rack
std::unique_ptr<FXUnit> makeFX (int type)
{
    std::unique_ptr<FXUnit> u;
    switch (type)
    {
        case FXDrive:  u = std::make_unique<DriveFX>(); break;
        case FXChorus: u = std::make_unique<ChorusFX>(); break;
        case FXPhaser: u = std::make_unique<PhaserFX>(); break;
        case FXEq:     u = std::make_unique<EqFX>(); break;
        case FXComp:   u = std::make_unique<CompFX>(); break;
        case FXDelay:  u = std::make_unique<DelayFX>(); break;
        case FXReverb: u = std::make_unique<ReverbFX>(); break;
        case FXSpring: u = std::make_unique<SpringFX>(); break;
        case FXTape:   u = std::make_unique<TapeFX>(); break;
        case FXSwamp:  u = std::make_unique<SwampFX>(); break;
        case FXOver:   u = std::make_unique<OverFX>(); break;
        case FXStereo: u = std::make_unique<StereoFX>(); break;
        case FXIR:     u = std::make_unique<IRFX>(); break;
        case FXJurand: u = std::make_unique<JurandFX>(); break;
        case FXGon:    u = std::make_unique<GonFX>(); break;
        case FXKorale: u = std::make_unique<KoraleFX>(); break;
        case FXRing:   u = std::make_unique<RingFX>(); break;
        case FXWymiar: u = std::make_unique<WymiarFX>(); break;
        case FXAmbient: u = std::make_unique<AmbientFX>(); break;
        case FXLoFi: u = std::make_unique<LoFiFX>(); break;
        case FXGlitch: u = std::make_unique<GlitchShifterFX>(); break;
        case FXDistance: u = std::make_unique<DistanceFX>(); break;
        default: break;
    }
    if (u) u->type = type;
    return u;
}

namespace
{
inline void rampGain (float* l, float* r, int c, float& g, float target) noexcept
{
    if (g == target && g == 1.f) return;
    const float d = (target - g) / (float) c;
    float x = g;
    for (int i = 0; i < c; ++i) { x += d; l[i] *= x; r[i] *= x; }
    g = target;
}
}

// one effect, with the gear trims around it (2.9)
// 2.13: what leaves a slot stays within +60 dB over full scale. Nothing you can hear gets near it, but with IN and OUT
// on every effect a chain of them could multiply its way to infinity (a NaN guard reset). A NaN passes (the guard's)
static inline void ceilingOf (float* l, float* r, int c) noexcept
{
    constexpr float kCeil = 1000.f;
    for (int i = 0; i < c; ++i)
    {
        l[i] = l[i] > kCeil ? kCeil : (l[i] < -kCeil ? -kCeil : l[i]);
        r[i] = r[i] > kCeil ? kCeil : (r[i] < -kCeil ? -kCeil : r[i]);
    }
}

static inline void processTrimmed (FXUnit* u, float* l, float* r, int c, const FXParams& fp, const FXInfo& info) noexcept
{
    const int ti = gearTrimIndex (fp.type);
    if (ti < 0) { u->process (l, r, c, fp, info); ceilingOf (l, r, c); return; }
    rampGain (l, r, c, u->trimIn, dbToGain (fp.get (ti)));
    u->process (l, r, c, fp, info);
    rampGain (l, r, c, u->trimOut, dbToGain (fp.get (ti + 1)));
    ceilingOf (l, r, c);
}

void runSlot (FXUnit* u, float& w, bool& trailing, float* l, float* r, int c, FXParams fp, const FXInfo& info,
                      bool on, float* dryL, float* dryR) noexcept
{
    if (c > u->maxChunk)
    {
        // more than the unit was prepared for: in pieces
        for (int p = 0; p < c; p += u->maxChunk)
        {
            FXInfo pi = info;
            if (pi.gate != nullptr) pi.gate += p;
            runSlot (u, w, trailing, l + p, r + p, juce::jmin (u->maxChunk, c - p), fp, pi, on, dryL, dryR);
        }
        return;
    }
    if (u->trails (fp))
    {
        // buffered bypass: the effect keeps running and switches itself (its echoes ring out)
        if (on && w <= 0.f && ! trailing) u->reset();
        fp.slotOn = on;
        const int ti = gearTrimIndex (fp.type);
        if (on || ti < 0) processTrimmed (u, l, r, c, fp, info);
        else
        {
            // switched off: what passes is the dry sound, untouched; only the tails get the trims
            std::copy (l, l + c, dryL); std::copy (r, r + c, dryR);
            const float gi = dbToGain (fp.get (ti)), go = dbToGain (fp.get (ti + 1));
            u->trimIn = gi; u->trimOut = go;
            for (int i = 0; i < c; ++i) { l[i] *= gi; r[i] *= gi; }
            u->process (l, r, c, fp, info);
            for (int i = 0; i < c; ++i) { l[i] = dryL[i] + (l[i] - dryL[i] * gi) * go; r[i] = dryR[i] + (r[i] - dryR[i] * gi) * go; }
            ceilingOf (l, r, c);
        }
        w = on ? 1.f : 0.f;
        trailing = true;
        return;
    }
    trailing = false;
    if (! on && w <= 0.f) return;
    if (on && w <= 0.f) u->reset();                  // starts clean, no stale tail
    const float target = on ? 1.f : 0.f;
    if (w == target) { processTrimmed (u, l, r, c, fp, info); return; }
    // switching on / off: crossfade over ~10 ms
    std::copy (l, l + c, dryL); std::copy (r, r + c, dryR);
    processTrimmed (u, l, r, c, fp, info);
    const float step = 1.f / (0.01f * (float) info.sr);
    for (int i = 0; i < c; ++i)
    {
        w = target > w ? juce::jmin (target, w + step) : juce::jmax (target, w - step);
        l[i] = dryL[i] + (l[i] - dryL[i]) * w;
        r[i] = dryR[i] + (r[i] - dryR[i]) * w;
    }
}

} // namespace chimera
