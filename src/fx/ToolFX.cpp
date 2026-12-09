// Classic tools: the stereo tool and the IR loader.
#include "ToolFX.h"
#include <list>

namespace chimera
{
//==============================================================================
// Stereo tool
void StereoFX::prepare (double s, int)
{
    sr = s;
    dl.prepare ((int) (0.032 * s) + 8); dr.prepare ((int) (0.032 * s) + 8);
    reset();
}

void StereoFX::reset()
{
    for (auto& a : aph) a.reset();
    dl.clear(); dr.clear();
    sideLP1.reset(); sideLP2.reset(); midAP.reset();
    sLL = sRR = sLR = sM = sS = 0; acc = 0;
}

void StereoFX::enhance (float* L, float* R, int n, const FXParams& v) noexcept
{
    const float exMix = v.get (StrP::ExMix), bbMix = v.get (StrP::BbMix);
    if (exMix <= 0.f && bbMix <= 0.f && exMixS <= 1e-5f && bbMixS <= 1e-5f)
    {
        exMixS = bbMixS = 0.f;
        meter.bottomLed.store (0.f, std::memory_order_relaxed);
        return;
    }
    const float fs = (float) sr;
    const float exTune = v.get (StrP::ExTune), bbTune = v.get (StrP::BbTune);
    if (exTune != lastExTune)
    {
        lastExTune = exTune;
        for (auto& a : aph) { a.exHP.setHP (exTune, 0.55f, fs); a.exPost.setLP (exTune * 0.5f, fs); }
    }
    if (bbTune != lastBbTune)
    {
        lastBbTune = bbTune;
        // first-order all-pass at the tune frequency, as a biquad
        const float t = std::tan (kPi * juce::jmin (bbTune, fs * 0.45f) / fs), c = (t - 1.f) / (t + 1.f);
        for (auto& a : aph)
        {
            a.bbLP.setLP (bbTune, 0.7f, fs);
            a.bbAP.b0 = c; a.bbAP.b1 = 1.f; a.bbAP.b2 = 0.f; a.bbAP.a1 = c; a.bbAP.a2 = 0.f;
        }
    }
    const float harm = v.get (StrP::ExHarm);
    const float drive = dbToGain (v.get (StrP::BbDrive) * 36.f - 6.f);
    const float aF = 1.f - std::exp (-1.f / (0.0001f * fs)), rF = 1.f - std::exp (-1.f / (0.005f * fs));
    const float aS = 1.f - std::exp (-1.f / (0.0005f * fs)), rS = 1.f - std::exp (-1.f / (0.051f * fs));
    const float aB = 1.f - std::exp (-1.f / (0.0005f * fs)), rB = 1.f - std::exp (-1.f / (0.15f * fs));
    const float gS = 1.f - std::exp (-1.f / (0.001f * fs));
    constexpr float kThresh = 0.25f;
    const float exT = 0.75f * exMix * exMix, bbT = 0.8f * bbMix;
    const float dEx = (exT - exMixS) / (float) n, dBb = (bbT - bbMixS) / (float) n;
    float led = 0.f;
    float* io[2] = { L, R };
    for (int ch = 0; ch < 2; ++ch)
    {
        auto& a = aph[ch];
        float* x = io[ch];
        float em = exMixS, bm = bbMixS;
        for (int i = 0; i < n; ++i)
        {
            em += dEx; bm += dBb;
            const float in = x[i];
            float add = 0.f;
            if (em > 1e-6f)
            {
                const float xh = a.exHP.process (in);
                const float ah = std::abs (xh);
                a.envFast += (ah - a.envFast) * (ah > a.envFast ? aF : rF);
                a.envSlow += (ah - a.envSlow) * (ah > a.envSlow ? aS : rS);
                const float lvl = a.envSlow + 1e-5f;
                const float tr = clampf (a.envFast / lvl, 1.f, 3.f);                         // transients
                const float loud = clampf (std::sqrt (lvl * 20.f), 0.5f, 1.5f);              // louder: richer
                const float d = (1.2f + 5.f * harm * (0.6f + 0.4f * (tr - 1.f))) * loud;
                const float sh = std::tanh (d * xh / lvl);
                const float gen = (sh + (std::abs (sh) - 0.6f) * (0.15f + 0.45f * harm)) * lvl;
                add += (gen - a.exPost.lp (gen)) * em;                                      // keeps the generator's low products out
            }
            if (bm > 1e-6f)
            {
                const float xb = a.bbAP.process (a.bbLP.process (in)) * drive;
                const float ab = std::abs (xb);
                a.bbEnv += (ab - a.bbEnv) * (ab > a.bbEnv ? aB : rB);
                const float tg = a.bbEnv > kThresh ? kThresh / a.bbEnv : 1.f;
                a.bbGain += (tg - a.bbGain) * gS;
                // held at its level: whatever gets past the detector is rounded off at it (no overshoot on hits)
                add += kThresh * std::tanh (xb * a.bbGain / kThresh) * bm;
                led = std::max (led, a.bbEnv / kThresh);
            }
            x[i] = in + add;
        }
    }
    exMixS = exT; bbMixS = bbT;
    meter.bottomLed.store (bbMix > 0.f ? clampf (led - 1.f + 0.5f, 0.f, 1.f) : 0.f, std::memory_order_relaxed);
}

void StereoFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    enhance (L, R, n, v);
    const float tWidth = v.get (StrP::Width);
    const float monoHz = v.get (StrP::MonoBelow);
    const float pan = v.get (StrP::Balance);
    const float haasMs = v.get (StrP::Haas);
    const bool invL = v.on (StrP::InvL), invR = v.on (StrP::InvR), swap = v.on (StrP::Swap), mono = v.on (StrP::Mono);
    const int listen = v.choice (StrP::Listen);
    const float out = dbToGain (v.get (StrP::Out));
    if (std::abs (monoHz - lastMonoHz) > 0.01f)
    {
        lastMonoHz = monoHz;
        const float f = juce::jmax (20.f, monoHz);
        sideLP1.setHP (f, 0.7071f, (float) sr); sideLP2.setHP (f, 0.7071f, (float) sr);    // Linkwitz-Riley high-pass on the sides
        {
            // LP4 + HP4 of a Linkwitz-Riley pair is this all-pass: the middle gets it too, so the highs keep their image
            const double w = 2.0 * juce::MathConstants<double>::pi * f / sr, al = std::sin (w) / (2.0 * 0.70710678), cw = std::cos (w), a0 = 1.0 + al;
            midAP.b0 = (float) ((1.0 - al) / a0); midAP.b1 = (float) (-2.0 * cw / a0); midAP.b2 = 1.f;
            midAP.a1 = (float) (-2.0 * cw / a0); midAP.a2 = (float) ((1.0 - al) / a0);
        }
    }
    const bool bassMono = monoHz > 21.f;
    const float tgl = (pan > 0.f ? 1.f - pan : 1.f) * out, tgr = (pan < 0.f ? 1.f + pan : 1.f) * out;
    const float tHaas = haasMs * 0.001f * (float) sr;
    const float k = 1.f / (float) juce::jmax (1, n);
    const float dW = (tWidth - width) * k, dGl = (tgl - gl) * k, dGr = (tgr - gr) * k, dH = (tHaas - haas) * k;
    for (int i = 0; i < n; ++i)
    {
        width += dW; gl += dGl; gr += dGr; haas += dH;
        float l = L[i], r = R[i];
        if (swap) std::swap (l, r);
        if (invL) l = -l;
        if (invR) r = -r;
        dl.push (l); dr.push (r);
        if (haas > 0.01f) r = dr.tapLinear (haas);          // right comes later
        else if (haas < -0.01f) l = dl.tapLinear (-haas);
        float m = 0.5f * (l + r), s = 0.5f * (l - r);
        if (bassMono) { s = sideLP2.process (sideLP1.process (s)); m = midAP.process (m); }
        s *= mono ? 0.f : width;
        if (listen == 1) { l = r = m; }
        else if (listen == 2) { l = s; r = -s; }
        else { l = m + s; r = m - s; }
        l *= gl; r *= gr;
        L[i] = l; R[i] = r;
        sLL += (double) l * l; sRR += (double) r * r; sLR += (double) l * r;
        const double mm = 0.5 * (l + r), ss = 0.5 * (l - r);
        sM += mm * mm; sS += ss * ss;
        if (++decim >= 4)
        {
            decim = 0;
            const int w = meter.write.load (std::memory_order_relaxed);
            meter.side[(size_t) w].store ((l - r) * 0.70710678f, std::memory_order_relaxed);
            meter.mid[(size_t) w].store ((l + r) * 0.70710678f, std::memory_order_relaxed);
            meter.write.store ((w + 1) % StereoMeter::kPoints, std::memory_order_relaxed);
        }
    }
    acc += n;
    if (acc > (int) (sr * 0.05))
    {
        const double den = std::sqrt (sLL * sRR);
        const float corr = den > 1e-12 ? (float) (sLR / den) : 1.f;
        meter.correlation.store (meter.correlation.load() * 0.6f + corr * 0.4f);
        const double tot = sLL + sRR;
        meter.balance.store (tot > 1e-12 ? (float) ((sRR - sLL) / tot) : 0.f);
        meter.width.store (sM + sS > 1e-12 ? (float) (sS / (sM + sS)) : 0.f);
        sLL = sRR = sLR = sM = sS = 0; acc = 0;
    }
}

//==============================================================================
// IR loader: a background worker shapes IRs for every loader that asks
namespace
{
class IRWorker : public juce::Thread
{
public:
    static IRWorker& get() { static IRWorker w; return w; }
    void add (IRFX* u) { const juce::ScopedLock sl (lock); units.push_back (u); if (! isThreadRunning()) startThread (juce::Thread::Priority::low); notify(); }
    void remove (IRFX* u) { const juce::ScopedLock sl (lock); units.remove (u); }
    void poke() { notify(); }
    ~IRWorker() override { stopThread (4000); }
    void run() override
    {
        while (! threadShouldExit())
        {
            bool any = false;
            {
                const juce::ScopedLock sl (lock);         // a loader can't go away while it is being served
                for (auto* u : units) any |= u->workerStep();
            }
            wait (any ? 5 : 40);
        }
    }
    juce::CriticalSection lock;
private:
    IRWorker() : juce::Thread ("IR loader") {}
    std::list<IRFX*> units;
};

juce::dsp::ConvolutionMessageQueue& convQueue()
{
    static juce::dsp::ConvolutionMessageQueue q (256);
    return q;
}
} // namespace

IRFX::IRFX() : conv (juce::dsp::Convolution::NonUniform { 2048 }, convQueue())
{
    IRWorker::get().add (this);
}

IRFX::~IRFX()
{
    IRWorker::get().remove (this);
    delete ready.exchange (nullptr);
    delete spent.exchange (nullptr);
}

void IRFX::prepare (double s, int maxBlock)
{
    sr = s;
    conv.prepare ({ s, (juce::uint32) juce::jmax (32, maxBlock), 2 });
    preL.prepare ((int) (0.31 * s) + 8); preR.prepare ((int) (0.31 * s) + 8);
    wetL.assign ((size_t) juce::jmax (32, maxBlock), 0.f); wetR.assign ((size_t) juce::jmax (32, maxBlock), 0.f);
    {
        const juce::SpinLock::ScopedLockType sl (shapeLock);
        builtSeq = -1;                                // the convolution starts empty: load the IR again
    }
    hasIR = false;
    loadedId.store (-1);
    lastTone = { -1, -1, -999, -999 };
    IRWorker::get().poke();
}

void IRFX::reset()
{
    conv.reset();
    preL.clear(); preR.clear();
    for (auto* b : { &lowCut, &highCut, &bass, &treble }) for (auto& q : *b) q.reset();
}

std::unique_ptr<juce::AudioBuffer<float>> IRFX::shapeIR (const Shape& s, double& srOut)
{
    auto a = IRLibrary::get().audio (s.id);
    if (a == nullptr || a->buffer.getNumSamples() < 2) return nullptr;
    const auto& src = a->buffer;
    const double fs = a->sampleRate;
    const int N = src.getNumSamples();
    const int start = juce::jlimit (0, N - 2, (int) (s.startMs * 0.001 * fs));
    const int keep = juce::jmax (2, (int) ((N - start) * juce::jlimit (0.02f, 1.f, s.length)));
    const float size = juce::jlimit (0.5f, 2.f, s.size);
    const int outN = juce::jmax (2, (int) (keep * size));
    auto b = std::make_unique<juce::AudioBuffer<float>> (2, outN);
    for (int c = 0; c < 2; ++c)
    {
        const float* x = src.getReadPointer (juce::jmin (c, src.getNumChannels() - 1)) + start;
        float* y = b->getWritePointer (c);
        for (int i = 0; i < outN; ++i)
        {
            // stretched: read the original more slowly (bigger, darker) or faster (smaller, brighter)
            const float pos = (float) i / size;
            const int i0 = (int) pos; const float f = pos - (float) i0;
            const float x0 = x[juce::jmin (i0, keep - 1)], x1 = x[juce::jmin (i0 + 1, keep - 1)];
            y[i] = x0 + (x1 - x0) * f;
        }
        if (s.length < 0.999f)
        {
            // 2.12: FADE OUT sets how much of what is kept fades (it was always a fifth), and the fade falls the way a
            // tail does, evenly in dB to -60, rather than holding up and dropping at the end
            const int fade = juce::jlimit (8, outN, (int) ((float) outN * juce::jlimit (0.f, 1.f, s.fade)));
            for (int i = 0; i < fade; ++i) y[outN - fade + i] *= fadeGain ((float) (i + 1) / (float) fade);
        }
        if (s.reverse) std::reverse (y, y + outN);
    }
    // the same loudness from every IR: white noise comes out as loud as it went in
    double e = 0;
    for (int c = 0; c < 2; ++c) { const float* y = b->getReadPointer (c); for (int i = 0; i < outN; ++i) e += (double) y[i] * y[i]; }
    e *= 0.5;
    if (e > 1e-12) b->applyGain ((float) (1.0 / std::sqrt (e)));
    srOut = fs;
    return b;
}

float IRFX::fadeGain (float t) noexcept
{
    t = juce::jlimit (0.f, 1.f, t);
    constexpr float k = 6.9077553f, end = 0.001f;     // ln (1000): -60 dB at the end
    return juce::jmax (0.f, (std::exp (-k * t) - end) / (1.f - end));
}

bool IRFX::workerStep()
{
    if (ready.load() != nullptr) return false;                  // the last one hasn't been picked up yet
    delete spent.exchange (nullptr);                            // its empty shell (set before ready was cleared)
    Shape s; int seq;
    {
        const juce::SpinLock::ScopedLockType sl (shapeLock);
        if (! needed.load() || wantSeq == builtSeq) return false;
        // wait until the knobs have been still for a moment (no rebuild for every step of a turn)
        if (juce::Time::getMillisecondCounter() - lastChange < 60) return false;
        s = want; seq = wantSeq;
    }
    double fs = 48000.0;
    auto b = s.id > 0 ? shapeIR (s, fs) : nullptr;
    {
        const juce::SpinLock::ScopedLockType sl (shapeLock);
        builtSeq = seq; built = s;
    }
    if (b == nullptr) { b = std::make_unique<juce::AudioBuffer<float>> (2, 1); b->clear(); }  // no IR: silence
    readySR.store (fs);
    readyId.store (s.id);
    ready.store (b.release());
    return true;
}

void IRFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    // what the knobs ask for
    Shape s;
    s.id = (int) std::round (v.get (IrP::Ir));
    s.startMs = std::round (v.get (IrP::Start));
    s.length = std::round (v.get (IrP::Length) * 200.f) / 200.f;
    s.size = std::round (v.get (IrP::Size) * 100.f) / 100.f;
    s.reverse = v.on (IrP::Reverse);
    s.fade = std::round (v.get (IrP::Fade) * 100.f) / 100.f;
    if (shapeLock.tryEnter())
    {
        if (! (s == want) || ! needed.load())
        {
            want = s; ++wantSeq; needed.store (true);
            lastChange = juce::Time::getMillisecondCounter();
        }
        shapeLock.exit();
    }
    if (auto* b = ready.load())
    {
        conv.loadImpulseResponse (std::move (*b), readySR.load(), juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
        loadedId.store (readyId.load());
        hasIR = readyId.load() > 0;
        spent.store (b);              // the worker frees the empty shell (it only builds again once ready is clear)
        ready.store (nullptr);
    }

    const float mixT = v.get (IrP::Mix);
    const float lvlT = dbToGain (v.get (IrP::Level));
    const float pre = v.get (IrP::Predelay) * 0.001f * (float) sr;
    const float lc = v.get (IrP::LowCut), hc = v.get (IrP::HighCut), bs = v.get (IrP::Bass), tr = v.get (IrP::Treble);
    if (lc != lastTone[0] || hc != lastTone[1] || bs != lastTone[2] || tr != lastTone[3])
    {
        lastTone = { lc, hc, bs, tr };
        for (int c = 0; c < 2; ++c)
        {
            lowCut[(size_t) c].setHP (lc, 0.7071f, (float) sr);
            highCut[(size_t) c].setLP (juce::jmin (hc, (float) sr * 0.45f), 0.7071f, (float) sr);
            bass[(size_t) c].setLowShelf (250.f, bs, (float) sr);
            treble[(size_t) c].setHighShelf (4000.f, tr, (float) sr);
        }
    }
    const float width = v.get (IrP::Width);
    for (int off = 0; off < n; off += (int) wetL.size())
        processChunk (L + off, R + off, juce::jmin (n - off, (int) wetL.size()), mixT, lvlT, pre, lc, hc, bs, tr, width);
}

void IRFX::processChunk (float* L, float* R, int m, float mixT, float lvlT, float pre, float lc, float hc, float bs, float tr, float width) noexcept
{
    for (int i = 0; i < m; ++i)
    {
        preL.push (L[i]); preR.push (R[i]);
        wetL[(size_t) i] = pre > 0.5f ? preL.tapLinear (pre - 1.f) : L[i];
        wetR[(size_t) i] = pre > 0.5f ? preR.tapLinear (pre - 1.f) : R[i];
    }
    {
        float* ch[2] = { wetL.data(), wetR.data() };
        juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) m);
        conv.process (juce::dsp::ProcessContextReplacing<float> (blk));
    }
    const float k = 1.f / (float) juce::jmax (1, m);
    const float dMix = (mixT - mixS) * k, dLvl = (lvlT - lvlS) * k;
    const bool lcOn = lc > 21.f, hcOn = hc < 19900.f, bsOn = std::abs (bs) > 0.05f, trOn = std::abs (tr) > 0.05f;
    for (int i = 0; i < m; ++i)
    {
        mixS += dMix; lvlS += dLvl;
        float wl = wetL[(size_t) i], wr = wetR[(size_t) i];
        if (lcOn) { wl = lowCut[0].process (wl); wr = lowCut[1].process (wr); }
        if (hcOn) { wl = highCut[0].process (wl); wr = highCut[1].process (wr); }
        if (bsOn) { wl = bass[0].process (wl); wr = bass[1].process (wr); }
        if (trOn) { wl = treble[0].process (wl); wr = treble[1].process (wr); }
        const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * width;
        wl = (mid + side) * lvlS; wr = (mid - side) * lvlS;
        const float dryG = std::cos (mixS * kPi * 0.5f), wetG = std::sin (mixS * kPi * 0.5f);
        L[i] = L[i] * dryG + (hasIR ? wl * wetG : 0.f);
        R[i] = R[i] * dryG + (hasIR ? wr * wetG : 0.f);
    }
}
} // namespace chimera
