// majonez tests: how good it sounds. The same key comes out equally loud each time, fm and fold stay on the note's own
// overtones (and slip between their inner rates unheard), and the factory sounds are about as loud as each other.
#include "../src/PluginProcessor.h"
#include <juce_dsp/juce_dsp.h>
#include <cstdio>

using namespace mz;

namespace
{
int bad = 0;
void expect (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok) ++bad;
}
struct Ev { double t; int note; int vel; };       // vel 0: off
juce::AudioBuffer<float> run (MajonezProcessor& p, double sr, double secs, std::vector<Ev> evs, std::function<void (double)> each = {})
{
    const int bs = 256, n = (int) (secs * sr) / bs * bs;
    juce::AudioBuffer<float> out (2, n), buf (2, bs);
    for (int pos = 0; pos < n; pos += bs)
    {
        juce::MidiBuffer m;
        for (const auto& e : evs) { const int at = (int) (e.t * sr) - pos; if (at >= 0 && at < bs) m.addEvent (e.vel > 0 ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel) : juce::MidiMessage::noteOff (1, e.note), at); }
        if (each) each ((double) pos / sr);
        buf.clear();
        p.processBlock (buf, m);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, buf, c, 0, bs);
    }
    return out;
}
// loudness between two times (BS.1770 weighting, at 48 kHz; no gate)
double loud (const juce::AudioBuffer<float>& b, double from, double to)
{
    double e = 0.0; int count = 0;
    for (int c = 0; c < 2; ++c)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, w1 = 0, w2 = 0;
        for (int i = 0; i < std::min ((int) (to * 48000.0), b.getNumSamples()); ++i)
        {
            const double x = b.getSample (c, i);
            const double y = 1.53512485958697 * x - 2.69169618940638 * x1 + 1.19839281085285 * x2 + 1.69065929318241 * y1 - 0.73248077421585 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            const double w = y - 2.0 * u1 + u2 + 1.99004745483398 * w1 - 0.99007225036621 * w2;
            u2 = u1; u1 = y; w2 = w1; w1 = w;
            if (i >= (int) (from * 48000.0)) { e += w * w; ++count; }
        }
    }
    return -0.691 + 10.0 * std::log10 (e / std::max (1, count / 2) + 1.0e-12);
}
// everything that is not on an overtone of hz, against what is (dB, 20 Hz to 18 kHz)
double offNote (const juce::AudioBuffer<float>& b, double sr, double from, double hz, int order = 15)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.f);
    for (int i = 0; i < N; ++i)
    {
        const double t = juce::MathConstants<double>::twoPi * i / N;
        d[(size_t) i] = b.getSample (0, (int) (from * sr) + i) * (float) (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t));
    }
    f.performRealOnlyForwardTransform (d.data(), true);
    double on = 1e-20, off = 1e-20;
    for (int k = 20; k < N / 2 && k * sr / N < 18000.0; ++k)
    {
        const double h = k * sr / N / hz, m = std::pow ((double) d[(size_t) (2 * k)], 2) + std::pow ((double) d[(size_t) (2 * k + 1)], 2);
        (std::round (h) >= 1 && std::abs (h - std::round (h)) * hz < 7 * sr / N ? on : off) += m;
    }
    return 10.0 * std::log10 (off / on);
}
double hzOf (int note) { return 440.0 * std::exp2 ((note - 69) / 12.0); }
std::unique_ptr<MajonezProcessor> make (double sr)
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (sr, 256);
    p->prepareToPlay (sr, 256);
    p->setCores (1);
    return p;
}
void bare (MajonezProcessor& p) { for (int s = 0; s < kNumSlots; ++s) p.clearSlot (s); p.setValue (P::Limiter, 0.f); p.engine.syncSlots(); }
std::unique_ptr<MajonezProcessor> plain (double sr, std::initializer_list<std::pair<int, float>> set)
{
    auto p = make (sr);
    p->loadPreset (0);
    p->setValue (P::Impact, 0.f); p->setValue (P::Speed, 0.f);
    for (const auto& kv : set) p->setValue (kv.first, kv.second);
    bare (*p);
    return p;
}

void evenTests()
{
    auto load = [] (MajonezProcessor& p, const char* name) { for (int i = 0; i < (int) p.presets.size(); ++i) if (p.presets[(size_t) i].name == name) { p.loadPreset (i); return; } };
    // the same key again and again: how far apart, and how far its first moments
    for (const char* name : { "drift choir", "home again", "mist garden", "diode bass" })
    {
        auto p = make (48000.0);
        load (*p, name); bare (*p);
        const int key = juce::String (name) == "diode bass" ? 43 : 60, K = 10;
        double s1 = 0, s2 = 0, a1 = 0, a2 = 0;
        for (int k = 0; k < K; ++k)
        {
            p->prepareToPlay (48000.0, 256);
            const auto x = run (*p, 48000.0, 1.02, { { 0.0, key, 100 } });
            const double l = loud (x, 0.0, 1.0), a = loud (x, 0.0, 0.15);
            s1 += l; s2 += l * l; a1 += a; a2 += a * a;
        }
        const double all = std::sqrt (std::max (0.0, s2 / K - s1 * s1 / K / K)), start = std::sqrt (std::max (0.0, a2 / K - a1 * a1 / K / K));
        expect (all < 1.4 && start < 1.7, juce::String (name) + ": the same key ten times comes out alike (" + juce::String (all, 1) + " dB apart, its start " + juce::String (start, 1) + ")");
    }
    // ... but two nodes a few cents apart still beat: it is the luck that goes, not the movement
    {
        auto p = plain (48000.0, { { P::Nodes, 2.f }, { P::Detune, 0.12f }, { P::Position, 0.f }, { P::Focus, 0.f }, { P::Spread, 0.f }, { P::SpreadDn, 0.f } });
        double lo = 1e9, hi = -1e9;
        const auto x = run (*p, 48000.0, 6.0, { { 0.0, 72, 100 } });
        for (double t = 0.5; t < 5.8; t += 0.05) { const double l = loud (x, t, t + 0.05); lo = std::min (lo, l); hi = std::max (hi, l); }
        expect (hi - lo > 6.0, "two nodes a little apart still beat (" + juce::String (hi - lo, 1) + " dB up and down)");
    }
    // one node has nothing to even out: as loud as its wave says, from the first moment to the last
    {
        auto p = plain (48000.0, { { P::Position, 0.f }, { P::Att, 0.f }, { P::VelSens, 0.f } });
        const auto x = run (*p, 48000.0, 2.1, { { 0.0, 69, 100 } });
        const double a = loud (x, 0.2, 0.6), b = loud (x, 1.6, 2.0);
        expect (std::abs (a - b) < 0.02, "one node alone is left exactly as it is (" + juce::String (a, 2) + ", " + juce::String (b, 2) + " LUFS)");
    }
}

void cleanTests()
{
    struct T { const char* what; std::vector<std::pair<int, float>> set; double most; };
    const std::vector<T> ts { { "fold 25%", { { P::Fold, 0.25f } }, -46 }, { "fold 50%", { { P::Fold, 0.5f } }, -45 }, { "fold 100%", { { P::Fold, 1.f } }, -45 },
        { "fm 30%, ratio 2", { { P::Fm, 0.3f }, { P::Ratio, 2.f } }, -48 }, { "fm 50%, ratio 2", { { P::Fm, 0.5f }, { P::Ratio, 2.f } }, -55 },
        { "fm 40%, ratio 5", { { P::Fm, 0.4f }, { P::Ratio, 5.f } }, -55 }, { "fm 100%, ratio 1", { { P::Fm, 1.f }, { P::Ratio, 1.f } }, -55 }, { "fm 100%, ratio 3", { { P::Fm, 1.f }, { P::Ratio, 3.f } }, -40 } };
    for (double sr : { 48000.0, 44100.0, 96000.0 })
        for (const auto& t : ts)
        {
            if (sr != 48000.0 && t.set.size() == 2 && t.set[0].second != 0.5f) continue;
            double worst = -200.0; juce::String each;
            for (int note : { 48, 72, 96 })
            {
                auto p = plain (sr, {});
                for (const auto& kv : t.set) p->setValue (kv.first, kv.second);
                const double d = offNote (run (*p, sr, 0.3 + 33000.0 / sr, { { 0.0, note, 100 } }), sr, 0.25, hzOf (note));
                worst = std::max (worst, d); each << " " << juce::roundToInt (d);
            }
            expect (worst < t.most, juce::String (t.what) + " stays on the note's overtones at C3, C5 and C7, " + juce::String (sr / 1000.0, 1) + " kHz (" + each.trim() + " dB beside them)");
        }
    // fm and fold moved slowly all the way: the inner rate changes on the way, and a click would show in every band
    for (int which : { (int) P::Fm, (int) P::Fold })
    {
        auto p = plain (48000.0, { { P::Ratio, 2.f } });
        const auto x = run (*p, 48000.0, 8.0, { { 0.0, 79, 100 } }, [&] (double t) { p->setValue (which, (float) (0.35 - 0.35 * std::cos (t * juce::MathConstants<double>::twoPi / 8.0))); });
        double worst = -200.0;
        for (double t = 0.2; t < 7.6; t += 0.1) { const double d = offNote (x, 48000.0, t, hzOf (79), 14); if (getenv ("QV")) std::printf ("%.1f:%.0f ", t, d); worst = std::max (worst, d); }
        expect (worst < (which == P::Fm ? -38.0 : -33.0), juce::String (which == P::Fm ? "fm" : "fold") + " drawn slowly up and down: no click where the inner rate changes (" + juce::String (juce::roundToInt (worst)) + " dB at worst)");
    }
}

void levelTests()
{
    // every factory sound where it is played (a chord; a bass, low notes): its loudest second, and what the limiter would get
    auto p = make (48000.0);
    double lo = 1e9, hi = -1e9, top = 0.0; juce::String quiet, noisy, spiky;
    int near = 0, n = 0;
    for (int i = 0; i < (int) p->presets.size(); ++i)
    {
        const auto pi = p->presets[(size_t) i];
        if (pi.factoryIndex < 0) continue;
        p->loadPreset (i); p->setValue (P::Limiter, 0.f); p->engine.syncSlots(); p->prepareToPlay (48000.0, 256);
        const bool bass = pi.category == "bass";
        const auto x = bass ? run (*p, 48000.0, 3.0, { { 0.0, 36, 100 }, { 0.95, 36, 0 }, { 1.0, 31, 100 }, { 1.95, 31, 0 }, { 2.0, 43, 100 } })
                            : run (*p, 48000.0, 3.0, { { 0.0, 48, 100 }, { 0.0, 55, 100 }, { 0.0, 60, 100 }, { 0.0, 63, 100 } });
        double l = -200.0;
        if (bass) l = loud (x, 0.0, 3.0); else for (double t = 0.0; t <= 2.0; t += 0.5) l = std::max (l, loud (x, t, t + 1.0));
        const double pk = x.getMagnitude (0, x.getNumSamples());
        if (l < lo) { lo = l; quiet = pi.name; }
        if (l > hi) { hi = l; noisy = pi.name; }
        if (pk > top) { top = pk; spiky = pi.name; }
        near += std::abs (l + 15.0) < 3.0; ++n;
    }
    expect (n >= 56 && lo > -23.5 && hi < -11.5 && near >= n - 6,
            "the factory sounds are about as loud as each other (" + juce::String (near) + " of " + juce::String (n) + " within 3 dB; the quietest " + quiet + " at " + juce::String (lo, 1) + ", the loudest " + noisy + " at " + juce::String (hi, 1) + " LUFS)");
    expect (top < 1.8, "... and none leans on the limiter (the highest peak " + juce::String (20.0 * std::log10 (top), 1) + " dB, " + spiky + ")");
}
}

bool qualityTests()
{
    std::printf ("\n-- how good it sounds\n");
    bad = 0;
    evenTests(); cleanTests(); levelTests();
    if (bad > 0) std::printf ("quality: FAILED\n");
    return bad == 0;
}
