// KORALE: Emilie Gillet's texture synthesizer DSP (third_party/mutable, MIT), run untouched at the sample rates
// the module runs its codec at for each quality (48, 32 or 24 kHz), with the hardware's control layer rebuilt
// around it: the pot laws and their 4 kHz smoothing (beads/cv_reader.h), the input gain control
// (beads/gain_control.cc), the seed and freeze buttons and the seed input with its 2.5 ms delay (beads/beads.cc,
// beads/ui.cc). Not taken over: the CV inputs (the modulation matrix moves the knobs instead), the synth the module
// turns into with nothing patched, the gate output, calibration.
#include "KoraleFX.h"
#include "FXTypes.h"

// the vendored code wants TEST (stmlib's portable code instead of ARM instructions) and brings its own macros:
// they stay in this file
#define TEST
#include "beads/dsp/processor.h"
#include "stmlib/dsp/parameter_interpolator.h"
#include "stmlib/dsp/hysteresis_filter.h"
#include "stmlib/utils/gate_flags.h"
#undef TEST

namespace chimera
{
//==============================================================================
float KoraleLaw::detune (float pot) noexcept
{
    // beads/cv_reader.h, PotChannel::LAW_DETUNE
    float detune = 2.f * clamp01 (pot) - 1.f;
    const float sign = detune < 0.f ? -1.f : 1.f;
    detune = detune * sign * 6.f;
    const int integral = juce::jlimit (0, 6, (int) detune);
    float fractional = detune - (float) integral;
    static const float intervals[8] = { 0.f, 1.f, 3.f, 4.f, 7.f, 12.f, 24.f, 24.f };
    fractional = std::max ((fractional - 0.33333333f) * 1.5f, 0.f);
    const float a = intervals[integral], b = intervals[integral + 1];
    const float sm = fractional * fractional * (3.f - 2.f * fractional);
    return (a + (b - a) * sm) * sign;
}

float KoraleLaw::manualGain (float pot) noexcept
{
    // beads/gain_control.cc: the setting is a byte, 0 = automatic
    const int setting = juce::jlimit (0, 255, (int) std::lround (clamp01 (pot) * 255.f));
    float g = (float) setting / 255.f;
    g *= g; g *= g;
    return 1.f + (40.f - 1.f) * g;
}

float KoraleLaw::sampleRate (int media) noexcept
{
    static const float sr[4] = { 24000.f, 48000.f, 32000.f, 48000.f };   // ENABLE_HARDWARE_24K
    return sr[juce::jlimit (0, 3, media)];
}

juce::String koraleValueText (int k, float v)
{
    auto pct = [] (float x) { return juce::String (juce::roundToInt (x * 100.f)) + "%"; };
    switch (k)
    {
        case KorP::Pitch:
        {
            const float st = KoraleLaw::detune (v);
            const bool whole = std::abs (st - std::round (st)) < 0.05f;
            return (st > 0.02f ? "+" : "") + juce::String (st, whole ? 0 : 1) + " st";
        }
        case KorP::TimeRnd: case KorP::SizeRnd: case KorP::ShapeRnd: case KorP::PitchRnd:
        {
            const float a = KoraleLaw::attenuverter (v);
            if (std::abs (a) < 0.005f) return "off";
            return (a > 0.f ? "+" : "-") + pct (std::abs (a));
        }
        case KorP::Size: return v >= 0.99f ? juce::String ("delay") : pct (v);
        case KorP::Density:
            if (v > 0.48f && v < 0.52f) return "none";
            return (v < 0.5f ? "regular " : "random ") + pct (std::abs (v - 0.5f) * 2.f);
        case KorP::Gain:
            if (std::lround (clamp01 (v) * 255.f) == 0) return "auto";
            return "+" + juce::String (20.f * std::log10 (KoraleLaw::manualGain (v)), 1) + " dB";
        default: return {};
    }
}

namespace
{
//==============================================================================
// a pot as the module reads it: its law, a one-pole at the 4 kHz control rate, hysteresis (beads/cv_reader.h)
struct Pot
{
    enum Law { Normal, Attenuverter, Detune };
    Law law = Normal;
    float lp = 0.f;
    stmlib::HysteresisFilter hyst;
    void init (Law l, float hysteresis) { law = l; lp = 0.f; hyst.Init (hysteresis); }
    float shape (float pos) const
    {
        if (law == Attenuverter) return KoraleLaw::attenuverter (pos);
        if (law == Detune) return KoraleLaw::detune (pos);
        return pos;
    }
    void prime (float pos) { lp = shape (pos); hyst.Process (lp, 0.f); }
    void process (float pos) { ONE_POLE (lp, shape (pos), 0.05f); hyst.Process (lp); }
    float value() const { return hyst.value(); }
};

//==============================================================================
// beads/gain_control.cc, with float input (no normalization: both inputs are always "patched" here). It also
// records the gain it applied to every sample, so that the output can be brought back to the level that came in
class GainControl
{
public:
    enum SoftClippingMode { Off, On, Dynamic };
    void init (float sampleRate, SoftClippingMode mode, bool reset)
    {
        if (reset)
        {
            stableAgcPeak = agcPeak = peak = 0.5f;
            gain = 1.f;
            softAmount = 0.f;
            manualGainS = 1.f;
        }
        softMode = mode;
        ignoreTime = (size_t) (sampleRate * kIgnoreTime);
        const bool noReadjust = ! reset && time && time >= activeTime;
        activeTime = (size_t) (sampleRate * (kIgnoreTime + kActiveTime));
        time = noReadjust ? activeTime : 0;
        oneHertz = 1.f / sampleRate;
    }
    void process (bool active, int setting, const float* inL, const float* inR, beads::FloatFrame* out, float* applied, size_t size)
    {
        const float hz = (float) size * oneHertz;
        // one change: in silence (below -60 dBFS) the automatic gain holds, instead of creeping up to x40 over the
        // next minute and a half. Here the level is brought back down after the module (the output follows the
        // input), so a gain that creeps would make a frozen texture fade away while nothing is played
        float blockPeak = 0.f;
        for (size_t i = 0; i < size; ++i) blockPeak = std::max (blockPeak, std::max (std::abs (inL[i]), std::abs (inR[i])));
        const bool quiet = blockPeak < 1e-3f;
        if (time < ignoreTime) agcPeak = 0.5f;
        else if (quiet) {}
        else if (time < activeTime)
        {
            SLOPE (agcPeak, peak, 10.f * hz, 2.f * hz);
            stableAgcPeak = agcPeak;
        }
        else SLOPE (agcPeak, peak, 5.f * hz, (peak > stableAgcPeak ? 0.5f : 0.01f) * hz);
        if (active)
        {
            if (time > ignoreTime || peak > 0.001f) time += size;
            if (time >= activeTime) time = activeTime;
        }
        const bool autoGain = setting == 0;
        float manual = (float) setting / 255.f;
        manual *= manual; manual *= manual;
        manual = kMinGain + (kMaxGain - kMinGain) * manual;
        ONE_POLE (manualGainS, manual, 0.01f);
        const float optimal = std::min (0.9f / std::min (agcPeak, 0.9f), kMaxGain);
        const float target = autoGain ? optimal : manualGainS;
        float soft;
        if (softMode == Off) soft = 0.f;
        else if (softMode == On) soft = 1.f;
        else { soft = 2.f * (manualGainS / optimal - 0.75f); CONSTRAIN (soft, 0.f, 1.f) }
        stmlib::ParameterInterpolator gainMod (&gain, target, size);
        stmlib::ParameterInterpolator softMod (&softAmount, soft, size);
        for (size_t i = 0; i < size; ++i)
        {
            float l = inL[i], r = inR[i];
            if (active)
            {
                const float pk = std::max (std::abs (l), std::abs (r));
                SLOPE (peak, pk, 0.1f, 2.f * oneHertz);
            }
            const float g = gainMod.Next();
            applied[i] = g;
            l *= g; r *= g;
            if (! autoGain)
            {
                if (softMode == Off) { CONSTRAIN (l, -1.f, 1.f) CONSTRAIN (r, -1.f, 1.f) }
                else
                {
                    const float amount = softMod.Next();
                    const float bias = 0.05f;
                    const float sl = (1.f - bias) * stmlib::SoftClip (l + bias) - bias;
                    const float sr = (1.f - bias) * stmlib::SoftClip (r + bias) - bias;
                    CONSTRAIN (l, -1.f, 1.f) CONSTRAIN (r, -1.f, 1.f)
                    l = stmlib::Crossfade (l, sl, amount);
                    r = stmlib::Crossfade (r, sr, amount);
                }
            }
            out[i].l = l; out[i].r = r;
        }
    }
    float currentGain() const { return gain; }
private:
    static constexpr float kIgnoreTime = 1.f, kActiveTime = 5.f, kMinGain = 1.f, kMaxGain = 40.f;
    float peak = 0.5f, agcPeak = 0.5f, stableAgcPeak = 0.5f, gain = 1.f, softAmount = 0.f, manualGainS = 1.f, oneHertz = 1.f / 48000.f;
    size_t time = 0, ignoreTime = 0, activeTime = 0;
    SoftClippingMode softMode = Off;
};

//==============================================================================
// between the song's sample rate and the module's: a Kaiser-windowed sinc, 24 zero crossings at the lower rate
class Resampler
{
public:
    void setup (double inRate, double outRate, int reserve)
    {
        step = inRate / outRate;
        bypass = std::abs (inRate - outRate) < 0.5;
        const double scale = std::min (1.0, outRate / inRate);
        radius = (int) std::ceil (kZeros / scale);
        const double k = scale * kCut;
        const int nTab = radius * kRes + 2;
        table.assign ((size_t) nTab, 0.f);
        const double i0b = besselI0 (kBeta);
        for (int i = 0; i < nTab; ++i)
        {
            const double x = (double) i / kRes;
            const double u = x / (kZeros / scale);
            if (u >= 1.0) continue;
            const double s = x < 1e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * k * x) / (juce::MathConstants<double>::pi * k * x);
            table[(size_t) i] = (float) (k * s * besselI0 (kBeta * std::sqrt (1.0 - u * u)) / i0b);
        }
        for (auto& h : hist) { h.clear(); h.reserve ((size_t) (reserve + radius * 2 + kCompact + 64)); }
        reset();
    }
    void reset() { for (auto& h : hist) h.assign ((size_t) radius, 0.f); t = (double) radius; }
    int latency() const noexcept { return bypass ? 0 : radius; }          // input samples
    void process (const float* l, const float* r, int n, std::vector<float>& ol, std::vector<float>& orr)
    {
        if (bypass) { ol.insert (ol.end(), l, l + n); orr.insert (orr.end(), r, r + n); return; }
        hist[0].insert (hist[0].end(), l, l + n);
        hist[1].insert (hist[1].end(), r, r + n);
        const int size = (int) hist[0].size();
        const float* h0 = hist[0].data();
        const float* h1 = hist[1].data();
        for (;;)
        {
            const int c = (int) std::floor (t);
            if (c + radius >= size) break;
            const float frac = (float) (t - (double) c);
            float sl = 0.f, sr = 0.f;
            for (int i = c - radius + 1; i <= c + radius; ++i)
            {
                const float x = std::abs (frac + (float) (c - i)) * (float) kRes;
                const int xi = (int) x;
                const float coef = table[(size_t) xi] + (table[(size_t) xi + 1] - table[(size_t) xi]) * (x - (float) xi);
                sl += h0[i] * coef;
                sr += h1[i] * coef;
            }
            ol.push_back (sl);
            orr.push_back (sr);
            t += step;
        }
        const int drop = (int) std::floor (t) - radius - 2;
        if (drop > kCompact)
        {
            for (auto& h : hist) h.erase (h.begin(), h.begin() + drop);
            t -= (double) drop;
        }
    }
private:
    static double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; if (term < 1e-12 * sum) break; }
        return sum;
    }
    static constexpr double kZeros = 24.0, kCut = 0.88, kBeta = 9.0;
    static constexpr int kRes = 256, kCompact = 8192;
    std::array<std::vector<float>, 2> hist;
    std::vector<float> table;
    double step = 1.0, t = 0.0;
    int radius = 24;
    bool bypass = true;
};
}

//==============================================================================
struct KoraleFX::Impl
{
    beads::Processor proc;
    std::vector<uint8_t> delayMem;
    std::vector<uint16_t> reverbMem;
    Resampler inRS, outRS;
    std::vector<float> miL, miR, roL, roR, moL, moR, hoL, hoR;      // module-rate in (waiting for a block), scratch, host-rate out
    std::vector<uint8_t> miG, hostGate;
    size_t miRead = 0, hoRead = 0;
    std::array<Pot, 12> pots;                                       // TIME SIZE SHAPE PITCH DENSITY, the 4 attenurandomizers, FB D/W RVB
    GainControl gain;
    int media = -1, block = 12, transition = 0, maxBlock = 512;
    bool mono = false, primed = false;
    double hostSr = 48000.0, modSr = 48000.0;
    std::vector<uint8_t> gateLine;                                  // the seed input, 2.5 ms late (and as late as the resampler)
    int gateW = 0;
    uint8_t modLevel = 0;                                           // the seed level in the module's time
    bool pendingHigh = false, hostRisePending = false;
    stmlib::GateFlags prevSeed = stmlib::GATE_FLAG_LOW;
    bool clockHigh = false;

    void allocate()
    {
        delayMem.assign (768 * 1024, 0);
        reverbMem.assign (32768, 0);
        uint8_t* buffers[3] = { delayMem.data(), delayMem.data() + 256 * 1024, delayMem.data() + 512 * 1024 };
        proc.Init (buffers, reverbMem.data());
    }

    // a new quality (or mono): what the module does when you press the button - a new codec rate, the recording
    // cleared, a quarter of a second of silence
    void configure (int newMedia, bool newMono, bool transitionSilence)
    {
        const bool monoChanged = newMono != mono || media < 0;
        media = newMedia; mono = newMono;
        proc.Configure ((beads::Processor::Media) media, mono);
        modSr = proc.sample_rate();
        block = juce::jmax (2, (int) std::lround (modSr / 4000.0));
        const int reserveIn = (int) ((double) maxBlock * modSr / hostSr) + 64;
        inRS.setup (hostSr, modSr, maxBlock + 64);
        outRS.setup (modSr, hostSr, reserveIn + block);
        gain.init ((float) modSr, media == beads::Processor::MEDIA_DIRTY_TAPE ? GainControl::On
                                  : (media == beads::Processor::MEDIA_CLEAN_TAPE ? GainControl::Dynamic : GainControl::Off), monoChanged);
        for (auto* v : { &miL, &miR, &moL, &moR, &roL, &roR, &hoL, &hoR }) { v->clear(); v->reserve ((size_t) (reserveIn * 3 + maxBlock * 3 + 16384)); }
        miG.clear(); miG.reserve (miL.capacity());
        miRead = hoRead = 0;
        // host-rate output primed with what one block and the resampler's step can hold back
        const int prime = (int) std::ceil ((double) block * hostSr / modSr) + 4;
        hoL.assign ((size_t) prime, 0.f); hoR.assign ((size_t) prime, 0.f);
        // the seed input arrives 2.5 ms late (beads.cc), plus the input resampler's delay
        const int gd = (int) std::lround (0.0025 * modSr) + (int) std::lround ((double) inRS.latency() * modSr / hostSr);
        gateLine.assign ((size_t) gd + 1, 0); gateW = 0;
        transition = transitionSilence ? 1000 : 0;                 // kBlockRate / 4 blocks
        uiDelay = false;
    }
    bool uiDelay = false;
};

KoraleFX::KoraleFX() : impl (std::make_unique<Impl>()) { type = FXKorale; }
KoraleFX::~KoraleFX() = default;

void KoraleFX::prepare (double s, int maxBlock)
{
    sr = s;
    impl->hostSr = s;
    impl->maxBlock = juce::jmax (64, maxBlock);
    impl->hostGate.assign ((size_t) impl->maxBlock + 8, 0);
    impl->allocate();
    impl->media = -1;
    impl->configure (beads::Processor::MEDIA_DIGITAL, false, false);
    impl->primed = false;
}

void KoraleFX::reset()
{
    auto& m = *impl;
    std::fill (m.delayMem.begin(), m.delayMem.end(), (uint8_t) 0);
    std::fill (m.reverbMem.begin(), m.reverbMem.end(), (uint16_t) 0);
    uint8_t* buffers[3] = { m.delayMem.data(), m.delayMem.data() + 256 * 1024, m.delayMem.data() + 512 * 1024 };
    m.proc.Init (buffers, m.reverbMem.data());
    const int media = m.media < 0 ? 3 : m.media;
    m.media = -1;
    m.configure (media, m.mono, false);
    m.primed = false;
    m.modLevel = 0; m.pendingHigh = m.hostRisePending = false; m.prevSeed = stmlib::GATE_FLAG_LOW;
    m.clockHigh = false;
}

void KoraleFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept
{
    auto& m = *impl;
    // ---- the quality button (and mono)
    const int q = juce::jlimit (0, 7, v.choice (KorP::Quality));
    const int media = q % 4;
    const bool mono = q >= 4;
    if (media != m.media || mono != m.mono) m.configure (media, mono, m.primed);

    // ---- the seed input, at the song's rate: bit 0 = high, bit 1 = a new note starts here
    const int seedIn = v.choice (KorP::SeedIn);
    uint8_t* hg = m.hostGate.data();
    const int nG = juce::jmin (n, (int) m.hostGate.size());
    if (seedIn == 1)
    {
        if (info.gate != nullptr) std::copy (info.gate, info.gate + nG, hg);
        else std::fill (hg, hg + nG, (uint8_t) 0);
    }
    else if (seedIn >= 2)
    {
        static const double div[5] = { 1.0, 0.5, 0.25, 1.0 / 3.0, 1.0 / 6.0 };
        const double len = div[juce::jlimit (0, 4, seedIn - 2)];
        const double perSample = (double) info.bpm / 60.0 / info.sr;
        for (int i = 0; i < nG; ++i)
        {
            uint8_t lv = 0;
            if (info.playing)
            {
                const double beats = info.ppq + (double) i * perSample;
                const double ph = beats / len - std::floor (beats / len);
                lv = ph < 0.5 ? 1 : 0;
            }
            hg[i] = (uint8_t) (lv | (lv && ! m.clockHigh ? 2 : 0));
            m.clockHigh = lv != 0;
        }
    }

    // ---- into the module's sample rate
    m.roL.clear(); m.roR.clear();
    if (mono)
    {
        // the module in mono takes one input: here, both channels summed
        for (int i = 0; i < n; ++i) { const float s = 0.5f * (L[i] + R[i]); L[i] = s; R[i] = s; }
    }
    m.inRS.process (L, R, n, m.roL, m.roR);
    const int got = (int) m.roL.size();
    // compact the waiting input
    if (m.miRead > 4096)
    {
        m.miL.erase (m.miL.begin(), m.miL.begin() + (long) m.miRead);
        m.miR.erase (m.miR.begin(), m.miR.begin() + (long) m.miRead);
        m.miG.erase (m.miG.begin(), m.miG.begin() + (long) m.miRead);
        m.miRead = 0;
    }
    m.miL.insert (m.miL.end(), m.roL.begin(), m.roL.end());
    m.miR.insert (m.miR.end(), m.roR.begin(), m.roR.end());
    // the seed level for each new module sample (a note starting while another is held: one low sample first)
    {
        int hPrev = -1;
        for (int j = 0; j < got; ++j)
        {
            const int h = seedIn > 0 && nG > 0 ? juce::jlimit (0, nG - 1, (int) (((long long) (j + 1) * nG) / got) - 1) : -1;
            bool rise = m.hostRisePending, held = false;
            if (h >= 0)
            {
                for (int x = hPrev + 1; x <= h; ++x) rise |= (hg[x] & 2) != 0;
                held = (hg[h] & 1) != 0 || rise;
                hPrev = h;
            }
            m.hostRisePending = false;
            uint8_t lv;
            if (m.pendingHigh) { lv = 1; m.pendingHigh = false; }
            else if (rise && m.modLevel) { lv = 0; m.pendingHigh = true; }
            else lv = held ? 1 : 0;
            m.modLevel = lv;
            m.miG.push_back (lv);
        }
        if (got == 0 && seedIn > 0) for (int x = 0; x < nG; ++x) m.hostRisePending |= (hg[x] & 2) != 0;
    }

    // ---- the knobs (pot positions)
    float pos[12];
    static const int kPotParam[12] = { KorP::Time, KorP::Size, KorP::Shape, KorP::Pitch, KorP::Density,
                                       KorP::TimeRnd, KorP::SizeRnd, KorP::ShapeRnd, KorP::PitchRnd, KorP::Feedback, KorP::DryWet, KorP::Reverb };
    for (int i = 0; i < 12; ++i) pos[i] = v.get (kPotParam[i]);
    if (! m.primed)
    {
        for (int i = 0; i < 12; ++i)
        {
            m.pots[(size_t) i].init (i == 3 ? Pot::Detune : ((i >= 5 && i <= 8) ? Pot::Attenuverter : Pot::Normal), i == 0 ? 0.001f : 0.f);
            m.pots[(size_t) i].prime (pos[i]);
        }
        m.primed = true;
    }
    const bool freeze = v.on (KorP::Freeze);
    const bool seedBtn = v.on (KorP::Seed);
    const bool latch = v.on (KorP::Latch);
    const int gainSetting = juce::jlimit (0, 255, (int) std::lround (clamp01 (v.get (KorP::Gain)) * 255.f));
    const beads::SeedButtonState seedState = seedBtn ? beads::SEED_BUTTON_STATE_ON
                                                     : (latch ? beads::SEED_BUTTON_STATE_LOCKED : beads::SEED_BUTTON_STATE_OFF);

    // ---- whole module blocks (4000 a second, as on the module)
    const int B = m.block;
    m.moL.clear(); m.moR.clear();
    float peakIn = 0.f, peakOut = 0.f;
    bool seedSeen = false;
    while ((int) (m.miL.size() - m.miRead) >= B)
    {
        const float* inL = m.miL.data() + m.miRead;
        const float* inR = m.miR.data() + m.miRead;
        const uint8_t* g = m.miG.data() + m.miRead;
        m.miRead += (size_t) B;
        for (int i = 0; i < 12; ++i) m.pots[(size_t) i].process (pos[i]);

        beads::FloatFrame fin[16], fout[16];
        float applied[16];
        const bool active = m.transition == 0;
        m.gain.process (active, gainSetting, inL, inR, fin, applied, (size_t) B);
        // the seed input, late
        stmlib::GateFlags seed[16];
        for (int i = 0; i < B; ++i)
        {
            const uint8_t delayed = m.gateLine[(size_t) m.gateW];
            m.gateLine[(size_t) m.gateW] = g[i];
            m.gateW = (m.gateW + 1) % (int) m.gateLine.size();
            m.prevSeed = seed[i] = stmlib::ExtractGateFlags (m.prevSeed, delayed != 0);
            seedSeen |= delayed != 0;
        }
        if (m.transition > 0)
        {
            --m.transition;
            for (int i = 0; i < B; ++i) { m.moL.push_back (0.f); m.moR.push_back (0.f); }
            continue;
        }
        beads::Parameters p;
        auto rp = [&] (beads::RandomizedParameter& r, int base, int att) {
            r.base = m.pots[(size_t) base].value(); r.attenuverter = m.pots[(size_t) att].value(); r.cv = 0.f; r.has_cv = false;
        };
        rp (p.time, 0, 5); rp (p.size, 1, 6); rp (p.shape, 2, 7); rp (p.pitch, 3, 8);
        p.monophonic_mode = false;
        beads::ModulatedParameter d;
        d.base = m.pots[4].value(); d.cv = 0.f;
        beads::Processor::MixParameters mp;
        auto mix = [&] (int i) { float x = m.pots[(size_t) i].value() * 1.005f; CONSTRAIN (x, 0.f, 1.f); return x; };
        mp.feedback = mix (9); mp.dry_wet = mix (10); mp.reverb_amount = mix (11); mp.output_gate = false;
        bool fr[16];
        std::fill (fr, fr + B, freeze);
        m.proc.Process (seedState, seedIn > 0 ? seed : nullptr, fr, d, p, mp, fin, fout, (size_t) B);
        for (int i = 0; i < B; ++i)
        {
            peakIn = std::max (peakIn, std::max (std::abs (fin[i].l), std::abs (fin[i].r)));
            float l = fout[i].l, r = fout[i].r;
            CONSTRAIN (l, -1.f, 0.999999f);
            CONSTRAIN (r, -1.f, 0.999999f);
            peakOut = std::max (peakOut, std::max (std::abs (l), std::abs (r)));
            // back to the level that came in: the gain this sample went in with, undone (what is dry is exactly as it was)
            m.moL.push_back (l / applied[i]);
            m.moR.push_back (r / applied[i]);
        }
        m.uiDelay = m.pots[1].value() > 0.99f;
    }

    // ---- back to the song's sample rate
    if (m.hoRead > 4096)
    {
        m.hoL.erase (m.hoL.begin(), m.hoL.begin() + (long) m.hoRead);
        m.hoR.erase (m.hoR.begin(), m.hoR.begin() + (long) m.hoRead);
        m.hoRead = 0;
    }
    m.outRS.process (m.moL.data(), m.moR.data(), (int) m.moL.size(), m.hoL, m.hoR);
    const int avail = (int) (m.hoL.size() - m.hoRead);
    const int take = juce::jmin (n, avail);
    std::copy (m.hoL.begin() + (long) m.hoRead, m.hoL.begin() + (long) m.hoRead + take, L);
    std::copy (m.hoR.begin() + (long) m.hoRead, m.hoR.begin() + (long) m.hoRead + take, R);
    for (int i = take; i < n; ++i) { L[i] = 0.f; R[i] = 0.f; }        // (never: the output is primed)
    m.hoRead += (size_t) take;

    uiTriggers.store (m.proc.num_triggers(), std::memory_order_relaxed);
    uiReserve.store (m.proc.overwrite_reserve(), std::memory_order_relaxed);
    uiGain.store (m.gain.currentGain(), std::memory_order_relaxed);
    uiIn.store (peakIn, std::memory_order_relaxed);
    uiOut.store (peakOut, std::memory_order_relaxed);
    uiDelayMode.store (m.uiDelay, std::memory_order_relaxed);
    uiSeedGate.store (seedSeen || seedBtn, std::memory_order_relaxed);
    uiFrozen.store (freeze, std::memory_order_relaxed);
    uiMedia.store (media, std::memory_order_relaxed);
    uiModuleRate.store ((float) m.modSr, std::memory_order_relaxed);
}
}
