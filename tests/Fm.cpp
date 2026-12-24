// majonez tests: the fm. The new one (every overtone bent alike), soft and fade, and sounds from before keeping the first.
#include "../src/PluginProcessor.h"
#include "../src/PluginEditor.h"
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
constexpr double kSr = 48000.0;
struct Ev { double t; int note; int vel; };       // vel 0: off
std::vector<float> run (MajonezProcessor& p, double secs, std::vector<Ev> evs, std::function<void (double)> each = {})
{
    const int bs = 256, n = (int) (secs * kSr) / bs * bs;
    juce::AudioBuffer<float> buf (2, bs);
    std::vector<float> out;
    for (int pos = 0; pos < n; pos += bs)
    {
        juce::MidiBuffer m;
        for (const auto& e : evs) { const int at = (int) (e.t * kSr) - pos; if (at >= 0 && at < bs) m.addEvent (e.vel > 0 ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel) : juce::MidiMessage::noteOff (1, e.note), at); }
        if (each) each ((double) pos / kSr);
        buf.clear();
        p.processBlock (buf, m);
        out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + bs);
    }
    return out;
}
double hzOf (int note) { return 440.0 * std::exp2 ((note - 69) / 12.0); }
// what a stretch of sound is made of
struct Look { double centre = 0, note = 0, high = 0, off = 0, level = 0; };      // the centre (times the note); the note itself, what is off its overtones (dB of the whole); the part above 4 kHz; dB
Look look (const std::vector<float>& x, double from, double hz, double grid, int order = 15)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.f);
    double mean = 0.0;
    const int at = (int) (from * kSr);
    for (int i = 0; i < N; ++i) mean += x[(size_t) (at + i)] / N;
    for (int i = 0; i < N; ++i)
    {
        const double t = juce::MathConstants<double>::twoPi * i / N;
        d[(size_t) i] = (float) ((x[(size_t) (at + i)] - mean) * (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t)));
    }
    f.performRealOnlyForwardTransform (d.data(), true);
    double all = 1e-20, on = 1e-20, off = 1e-20, c = 0.0, nt = 1e-20, hi = 0.0;
    const double bin = kSr / N;
    for (int k = 10; k < N / 2 && k * bin < 18000.0; ++k)
    {
        const double fr = k * bin, m = std::pow ((double) d[(size_t) (2 * k)], 2) + std::pow ((double) d[(size_t) (2 * k + 1)], 2), h = fr / grid;
        all += m; c += m * fr;
        if (std::abs (fr - hz) < 7 * bin) nt += m;
        if (fr > 4000.0) hi += m;
        (std::round (h) >= 1 && std::abs (h - std::round (h)) * grid < 7 * bin ? on : off) += m;
    }
    return { c / all / hz, 10 * std::log10 (nt / all), hi / all, 10 * std::log10 (off / on), 10 * std::log10 (all) };
}
using Set = std::vector<std::pair<int, float>>;
std::unique_ptr<MajonezProcessor> plain (const Set& set = {})
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (kSr, 256);
    p->prepareToPlay (kSr, 256);
    p->setCores (1);
    p->loadPreset (0);
    p->setValue (P::Impact, 0.f); p->setValue (P::Speed, 0.f); p->setValue (P::Limiter, 0.f); p->setValue (P::Att, 0.f); p->setValue (P::Rel, 0.1f);
    for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
    for (const auto& kv : set) p->setValue (kv.first, kv.second);
    p->engine.syncSlots();
    return p;
}
juce::String db (double v) { return juce::String (juce::roundToInt (v)); }
int presetNamed (MajonezProcessor& p, const char* name) { for (int i = 0; i < (int) p.presets.size(); ++i) if (p.presets[(size_t) i].name == name) return i; return -1; }

void knobTests()
{
    // clean, and never without its note
    double worst = -200.0, faint = 0.0, faintFirst = 0.0; juce::String where;
    for (float r : { 1.f, 2.f, 3.5f })
        for (float k : { 0.3f, 0.5f, 0.75f, 1.f })
            for (int note : { 36, 60, 84 })
            {
                auto p = plain ({ { P::Fm, k }, { P::Ratio, r } });
                const double hz = hzOf (note);
                const auto l = look (run (*p, 1.0, { { 0.0, note, 100 } }), 0.25, hz, r == 3.5f ? hz * 0.5 : hz);
                if (l.off > worst) { worst = l.off; where = juce::String (k, 2) + " at ratio " + juce::String (r, 1) + " on " + juce::String (note); }
                if (r == 1.f) faint = std::min (faint, l.note);
            }
    expect (worst < -55.0, "the fm stays on the note's overtones, all along the knob, low and high (" + db (worst) + " dB beside them at worst: " + where + ")");
    for (float k : { 0.45f, 0.5f, 0.55f }) { auto p = plain ({ { P::Fm, k }, { P::Ratio, 1.f }, { P::FmFirst, 1.f } }); faintFirst = std::min (faintFirst, look (run (*p, 1.0, { { 0.0, 60, 100 } }), 0.25, hzOf (60), hzOf (60)).note); }
    expect (faint > -16.0 && faintFirst < -20.0, "at a ratio of 1 the note itself is always there (" + db (faint) + " dB of the sound at the least; the first fm lost it, " + db (faintFirst) + ")");
    // full up it is bright, not noise
    double full[2];
    for (int first : { 0, 1 }) { auto p = plain ({ { P::Fm, 1.f }, { P::Ratio, 2.f }, { P::FmFirst, (float) first } }); full[first] = look (run (*p, 1.0, { { 0.0, 60, 100 } }), 0.25, hzOf (60), hzOf (60)).high; }
    expect (full[0] < 0.12 && full[1] > 0.2, "all the way up, " + juce::String (juce::roundToInt (full[0] * 100.0)) + "% of a saw is above 4 kHz (the first fm: " + juce::String (juce::roundToInt (full[1] * 100.0)) + "%)");
    // each step along the knob does something: on a pure tone the sound's centre keeps rising
    double last = 0.0; bool rises = true; juce::String steps;
    for (float k : { 0.f, 0.25f, 0.5f, 0.75f, 1.f })
    {
        auto p = plain ({ { P::Fm, k }, { P::Ratio, 2.f }, { P::FmSoft, 1.f } });
        const double c = look (run (*p, 1.0, { { 0.0, 60, 100 } }), 0.25, hzOf (60), hzOf (60)).centre;
        rises = rises && c > last * 1.04; last = c; steps << " " << juce::String (c, 1);
    }
    expect (rises, "the knob brightens the sound all the way (its centre, times the note:" + steps + ")");
}

void softTests()
{
    // softer and softer to a pure tone, as loud
    double last = 1e9; bool falls = true; juce::String steps; Look l0, l1;
    for (float s : { 0.f, 0.25f, 0.5f, 0.75f, 1.f })
    {
        auto p = plain ({ { P::FmSoft, s } });
        const auto l = look (run (*p, 1.0, { { 0.0, 48, 100 } }), 0.25, hzOf (48), hzOf (48));
        falls = falls && l.centre < last + 1e-6; last = l.centre; steps << " " << juce::String (l.centre, 2);
        if (s == 0.f) l0 = l;
        if (s == 1.f) l1 = l;
    }
    expect (falls && last < 1.001, "soft smooths a saw to a pure tone (its centre, times the note:" + steps + ")");
    expect (std::abs (l1.level - l0.level) < 1.5, "... as strong as it was (" + juce::String (l1.level - l0.level, 1) + " dB)");
    // any table: something always sounds (the harmonics table has frames without the note itself)
    double lowest = 0.0; juce::String which;
    for (int t = 0; t < Wavetables::get().count(); ++t)
        for (float pos : { 0.3f, 1.f })
        {
            double lv[2];
            for (int s : { 0, 1 }) { auto p = plain ({ { P::Table, (float) t }, { P::Position, 0.f }, { P::FmSoft, (float) s } }); p->setNorm (P::Position, pos); lv[s] = look (run (*p, 1.0, { { 0.0, 48, 100 } }), 0.25, hzOf (48), hzOf (48)).level; }
            if (lv[1] - lv[0] < lowest) { lowest = lv[1] - lv[0]; which = Wavetables::get()[t].name; }
        }
    expect (lowest > -4.0, "... on every table (the most it loses: " + juce::String (lowest, 1) + " dB, " + which + ")");
    // per node: one drawn pure, the other as it is
    {
        auto p = plain ({ { P::Nodes, 2.f }, { P::Spread, 0.f }, { P::SpreadDn, 0.f }, { P::Detune, 0.f }, { P::Focus, 0.f } });
        p->lanes[NT::FmSoft].offset[1] = 1.f;
        p->linksChanged();
        run (*p, 0.3, { { 0.0, 60, 100 } });
        SynthView v; p->engine.synth.view.read (v);
        expect (v.lanes[NT::FmSoft][0] < 0.01f && v.lanes[NT::FmSoft][1] > 0.99f, "soft can be drawn on the node lane");
    }
    // soft and fm drawn slowly, together: no clicks
    {
        auto p = plain ({ { P::Ratio, 2.f } });
        const auto x = run (*p, 8.0, { { 0.0, 67, 100 } }, [&] (double t) { p->setValue (P::Fm, (float) (0.5 - 0.5 * std::cos (t * juce::MathConstants<double>::twoPi / 8.0))); p->setValue (P::FmSoft, (float) (0.5 - 0.5 * std::cos (t * juce::MathConstants<double>::twoPi / 4.0))); });
        double worst = -200.0;
        for (double t = 0.2; t < 7.6; t += 0.1) worst = std::max (worst, look (x, t, hzOf (67), hzOf (67), 14).off);
        expect (worst < -38.0, "soft and fm moved together: no clicks (" + db (worst) + " dB beside the overtones at worst)");
    }
}

void fadeTests()
{
    auto centre = [] (const std::vector<float>& x, double t) { return look (x, t, hzOf (48), hzOf (48), 12).centre; };
    const Set base { { P::Fm, 0.7f }, { P::Ratio, 2.f }, { P::FmSoft, 1.f }, { P::Dec, 1.f }, { P::Sus, 1.f } };
    auto with = [&] (float fade) { auto s = base; s.push_back ({ P::FmFade, fade }); return plain (s); };
    auto at = [] (float secs, bool in) { return in ? -std::log (secs / 0.04f) / std::log (300.f) : std::log (secs / 12.f) / -std::log (300.f); };
    const float down = at (0.6f, false), up = at (0.6f, true);
    {
        auto p = with (0.f);
        const auto x = run (*p, 2.0, { { 0.0, 48, 100 } });
        expect (std::abs (centre (x, 0.05) - centre (x, 1.6)) < 0.25, "no fade: the fm holds (" + juce::String (centre (x, 0.05), 1) + ", then " + juce::String (centre (x, 1.6), 1) + " times the note)");
    }
    {
        auto p = with (down);
        const auto x = run (*p, 4.0, { { 0.0, 48, 100 }, { 1.8, 48, 0 }, { 2.4, 48, 100 } });
        const double a = centre (x, 0.0), b = centre (x, 0.25), c = centre (x, 1.2), again = centre (x, 2.4);
        expect (a > b && b > c && a > c * 1.6 && again > c * 1.5, "right: a note starts with all its fm and settles, each note afresh (" + juce::String (a, 1) + ", " + juce::String (b, 1) + ", " + juce::String (c, 1) + "; the next note " + juce::String (again, 1) + ")");
    }
    {
        auto p = with (up);
        const auto x = run (*p, 2.0, { { 0.0, 48, 100 } });
        const double a = centre (x, 0.0), c = centre (x, 1.4);
        expect (c > a * 1.6 && a < 1.5, "left: the fm comes in (" + juce::String (a, 1) + ", then " + juce::String (c, 1) + ")");
    }
    {
        // legato: carried on; mono: started again
        double v[2];
        for (int mode : { 1, 2 }) { auto s = base; s.push_back ({ P::FmFade, down }); s.push_back ({ P::Mode, (float) mode }); auto p = plain (s); const auto x = run (*p, 2.4, { { 0.0, 48, 100 }, { 1.5, 60, 100 } }); v[mode - 1] = look (x, 1.52, hzOf (60), hzOf (60), 12).centre; }
        expect (v[0] > v[1] * 1.4, "a legato note carries the fade on, a mono one starts it again (" + juce::String (v[1], 1) + " and " + juce::String (v[0], 1) + ")");
    }
    {
        // hits: each starts its own
        auto s = base; s.push_back ({ P::FmFade, down }); s.push_back ({ P::Trig, 2.f }); s.push_back ({ P::Focus, 0.f });
        auto p = plain (s);
        double hiV = 0.0, loV = 1e9;
        run (*p, 3.0, { { 0.0, 48, 100 } }, [&] (double t) { if (t < 0.3) return; SynthView v; p->engine.synth.view.read (v); if (v.newest >= 0) { const double z = v.voices[(size_t) v.newest].fmFade; hiV = std::max (hiV, z); loV = std::min (loV, z); } });
        expect (hiV > 0.9 && loV < 0.8, "with hits, each one starts the fade again (" + juce::String (loV, 2) + " to " + juce::String (hiV, 2) + ")");
    }
}

void networkTests()
{
    // eight nodes on one pitch, bending each other: what is not on the note's overtones is noise
    const Set eight { { P::Nodes, 8.f }, { P::Spread, 0.f }, { P::SpreadDn, 0.f }, { P::Detune, 0.f }, { P::Focus, 0.f }, { P::Chaos, 0.f }, { P::SeedLock, 1.f } };
    auto with = [&] (std::initializer_list<std::pair<int, float>> more) { auto s = eight; for (const auto& m : more) { bool there = false; for (auto& q : s) if (q.first == m.first) { q.second = m.second; there = true; } if (! there) s.push_back (m); } return plain (s); };
    for (float k : { 0.4f, 1.f })
    {
        double off[2];
        for (int first : { 0, 1 }) { auto p = with ({ { P::Net, k }, { P::NetFirst, (float) first } }); off[first] = look (run (*p, 1.2, { { 0.0, 60, 100 } }), 0.4, hzOf (60), hzOf (60)).off; }
        expect (off[0] < -30.0 && off[0] < off[1] - 25.0, "fm between neighbours at " + pctText (k) + " stays a note (" + db (off[0]) + " dB of noise; the first: " + db (off[1]) + ")");
    }
    // moving fast, swapping neighbours all the time: no clicks (pure tones, so nothing but a click reaches the top)
    {
        auto p = with ({ { P::Net, 0.35f }, { P::FmSoft, 1.f }, { P::Speed, 0.8f }, { P::Chaos, 0.6f }, { P::Detune, 0.3f } });
        const auto x = run (*p, 4.0, { { 0.0, 48, 100 } });
        double worst = 0.0;
        for (double t = 0.2; t < 3.8; t += 0.05) worst = std::max (worst, look (x, t, hzOf (48), hzOf (48), 12).high);
        expect (worst < 1.0e-5, "... and nodes swap neighbours without a click (" + db (10.0 * std::log10 (worst + 1e-12)) + " dB at the top)");
    }
    // pull: a detuned swarm falls into tune, all of it when it is all the way up; and lets go
    auto near = [&] (float k, float mode) {
        auto p = with ({ { P::NetMode, mode }, { P::Net, k }, { P::Nodes, 12.f }, { P::Detune, 0.5f }, { P::Speed, 0.4f }, { P::Chaos, 0.3f } });
        const auto x = run (*p, 4.0, { { 0.0, 57, 100 } });
        const int order = 17, N = 1 << order;
        juce::dsp::FFT f (order);
        std::vector<float> d ((size_t) (2 * N), 0.f);
        for (int i = 0; i < N; ++i) d[(size_t) i] = x[(size_t) (24000 + i)] * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / N));
        f.performRealOnlyForwardTransform (d.data(), true);
        double in = 0.0, all = 1e-12;
        for (int q = (int) (212.0 * N / kSr); q < (int) (228.0 * N / kSr); ++q) { const double m = std::pow ((double) d[(size_t) (2 * q)], 2) + std::pow ((double) d[(size_t) (2 * q + 1)], 2); all += m; if (std::abs (q * kSr / N - 220.0) < 1.0) in += m; }
        return in / all;
    };
    const double loose = near (0.f, 3.f), some = near (0.3f, 3.f), tight = near (1.f, 3.f);
    expect (loose < 0.4 && some > loose + 0.05 && tight > 0.95, "pull brings a detuned swarm onto the note (" + juce::String (juce::roundToInt (loose * 100)) + "% of it there without, " + juce::String (juce::roundToInt (some * 100)) + "% at 30%, " + juce::String (juce::roundToInt (tight * 100)) + "% all the way up)");
    // ... and a free spread onto clean intervals; put back, everyone goes back to their own pitch
    {
        auto p = with ({ { P::NetMode, 3.f }, { P::Net, 1.f }, { P::Nodes, 16.f }, { P::Snap, 0.f }, { P::Spread, 0.5f }, { P::Speed, 0.3f }, { P::Focus, 0.3f } });
        double worst = 0.0; int seen = 0;
        SynthView v;
        run (*p, 3.0, { { 0.0, 57, 100 } }, [&] (double t) {
            if (t < 0.3) return;
            p->engine.synth.view.read (v);
            if (v.newest < 0) return;
            for (int i = 0; i < 16; ++i) { const float s = v.voices[(size_t) v.newest].pitch[(size_t) i]; worst = std::max (worst, (double) std::abs (s - pureInterval (s, false))); ++seen; }
        });
        expect (seen > 1000 && worst < 0.12, "pull lands a free spread on clean intervals (" + juce::String (worst, 2) + " semitones off at most)");
        p->setValue (P::NetMode, 0.f); p->setValue (P::Net, 0.f);
        double off = 0.0;
        run (*p, 1.0, {}, [&] (double t) { if (t < 0.5) return; p->engine.synth.view.read (v); if (v.newest < 0) return; for (int i = 0; i < 16; ++i) { const float s = v.voices[(size_t) v.newest].pitch[(size_t) i]; off = std::max (off, (double) std::abs (s - pureInterval (s, false))); } });
        expect (off > 0.2, "... and lets them go");
    }
    // about as loud, in tune or not
    {
        double lv[2]; int n = 0;
        for (float k : { 0.f, 1.f }) { auto p = with ({ { P::NetMode, 3.f }, { P::Net, k }, { P::Nodes, 16.f }, { P::Detune, 0.4f }, { P::Speed, 0.3f } }); double e = 0.0; const auto x = run (*p, 3.0, { { 0.0, 57, 100 } }); for (size_t i = 24000; i < x.size(); ++i) e += (double) x[i] * x[i]; lv[n++] = 10.0 * std::log10 (e); }
        expect (std::abs (lv[1] - lv[0]) < 4.0, "in tune it is about as loud as out of it (" + juce::String (lv[1] - lv[0], 1) + " dB)");
    }
    // ring: as loud all the way up (the first one faded to nothing), clear, no clicks as neighbours change; alone, nothing
    {
        auto level = [] (const std::vector<float>& x) { double e = 1e-20; for (size_t i = 12000; i < x.size(); ++i) e += (double) x[i] * x[i]; return 10.0 * std::log10 (e / (double) (x.size() - 12000)); };
        auto at = [&] (float k, float first) { auto p = with ({ { P::NetMode, 1.f }, { P::RingFirst, first }, { P::Net, k }, { P::Detune, 0.3f }, { P::Speed, 0.3f } }); return level (run (*p, 2.5, { { 0.0, 60, 100 } })); };
        const double dry = at (0.f, 0.f);
        double most = 0.0; juce::String steps;
        for (float k : { 0.25f, 0.5f, 0.75f, 1.f }) { const double l = at (k, 0.f) - dry; most = std::max (most, std::abs (l)); steps << " " << juce::String (l, 1); }
        const double old = at (1.f, 1.f) - dry;
        expect (most < 4.0 && old < -60.0, "ring is about as loud all the way up (" + steps.trim() + " dB; the first ring, all the way up: " + db (old) + ")");
        auto q = with ({ { P::NetMode, 1.f }, { P::Net, 1.f } });
        const double off = look (run (*q, 1.2, { { 0.0, 60, 100 } }), 0.4, hzOf (60), hzOf (60)).off;
        expect (off < -40.0, "... on one pitch it stays on the note's overtones (" + db (off) + " dB beside them)");
        auto r = with ({ { P::NetMode, 1.f }, { P::Net, 0.8f }, { P::FmSoft, 1.f }, { P::Speed, 0.8f }, { P::Chaos, 0.6f }, { P::Detune, 0.3f } });
        const auto x = run (*r, 4.0, { { 0.0, 48, 100 } });
        double worst = 0.0;
        for (double t = 0.2; t < 3.8; t += 0.05) worst = std::max (worst, look (x, t, hzOf (48), hzOf (48), 12).high);
        expect (worst < 1.0e-5, "... and nodes swap neighbours without a click (" + db (10.0 * std::log10 (worst + 1e-12)) + " dB at the top)");
        auto one = plain ({ { P::NetMode, 1.f }, { P::Net, 1.f }, { P::SeedLock, 1.f } }), none = plain ({ { P::NetMode, 1.f }, { P::Net, 0.f }, { P::SeedLock, 1.f } });
        const auto xa = run (*one, 0.5, { { 0.0, 60, 100 } }), xb = run (*none, 0.5, { { 0.0, 60, 100 } });
        double d = 0.0; for (size_t i = 0; i < xa.size(); ++i) d = std::max (d, (double) std::abs (xa[i] - xb[i]));
        expect (d < 1e-6, "... a node alone is left as it is");
        // kept in sounds from before (and from the day the network fm changed, which know of that but not of this)
        for (bool day : { false, true })
        {
            auto a = with ({ { P::Net, 0.6f }, { P::NetMode, 1.f }, { P::RingFirst, 1.f }, { P::Detune, 0.2f } }), b = plain();
            auto t = a->captureSound (true).createCopy();
            t.getChildWithName ("params").removeProperty (paramId (P::RingFirst), nullptr);
            if (! day) t.getChildWithName ("params").removeProperty (paramId (P::NetFirst), nullptr);
            b->applySound (t);
            a->prepareToPlay (kSr, 256); b->prepareToPlay (kSr, 256);
            const auto ya = run (*a, 1.0, { { 0.0, 55, 100 } }), yb = run (*b, 1.0, { { 0.0, 55, 100 } });
            double e = 0.0; for (size_t i = 0; i < ya.size(); ++i) e = std::max (e, (double) std::abs (ya[i] - yb[i]));
            expect (b->value (P::RingFirst) > 0.5f && b->value (P::NetFirst) < 0.5f && e < 1e-6, day ? "a sound saved yesterday keeps the first ring too" : "a sound from before keeps its ring, to the sample");
        }
        auto f = plain();
        f->loadPreset (presetNamed (*f, "federal static"));
        const bool kept = f->value (P::RingFirst) > 0.5f;
        f->loadPreset (presetNamed (*f, "drift choir"));
        expect (kept && f->value (P::RingFirst) < 0.5f, "factory sounds that ring keep theirs; the others have the new one waiting");
    }
    // sounds from before
    {
        auto before = [] (MajonezProcessor& p) { auto t = p.captureSound (true).createCopy(); t.getChildWithName ("params").removeProperty (paramId (P::NetFirst), nullptr); return t; };
        auto a = with ({ { P::Net, 0.4f }, { P::NetFirst, 1.f }, { P::Detune, 0.2f } }), b = plain();
        b->applySound (before (*a));
        a->prepareToPlay (kSr, 256); b->prepareToPlay (kSr, 256);
        const auto xa = run (*a, 1.0, { { 0.0, 55, 100 } }), xb = run (*b, 1.0, { { 0.0, 55, 100 } });
        double d = 0.0; for (size_t i = 0; i < xa.size(); ++i) d = std::max (d, (double) std::abs (xa[i] - xb[i]));
        const bool kept = b->value (P::NetFirst) > 0.5f && d < 1e-6;
        a->setValue (P::Net, 0.f); b->applySound (before (*a));
        expect (kept && b->value (P::NetFirst) < 0.5f, "a sound from before keeps its network fm, to the sample; one without any has the new one waiting");
        a->loadPreset (presetNamed (*a, "drift choir"));
        const bool l1 = a->value (P::NetFirst) > 0.5f && std::abs (a->value (P::Net) - 0.22f) < 0.2f;
        a->loadPreset (0);
        expect (l1 && a->value (P::NetFirst) < 0.5f, "factory sounds keep theirs, init has the new one");
    }
}

void oldTests()
{
    // a sound saved before: no word of soft, fade or which fm
    auto before = [] (MajonezProcessor& p) {
        auto t = p.captureSound (true).createCopy();
        auto q = t.getChildWithName ("params");
        for (int i : { (int) P::FmFirst, (int) P::FmSoft, (int) P::FmFade }) q.removeProperty (paramId (i), nullptr);
        return t;
    };
    auto a = plain ({ { P::Fm, 0.4f }, { P::Ratio, 3.f }, { P::FmFirst, 1.f }, { P::SeedLock, 1.f }, { P::Nodes, 6.f } });
    auto b = plain ();
    b->applySound (before (*a));
    a->prepareToPlay (kSr, 256); b->prepareToPlay (kSr, 256);
    const auto xa = run (*a, 1.0, { { 0.0, 55, 100 } }), xb = run (*b, 1.0, { { 0.0, 55, 100 } });
    double d = 0.0; for (size_t i = 0; i < xa.size(); ++i) d = std::max (d, (double) std::abs (xa[i] - xb[i]));
    expect (b->value (P::FmFirst) > 0.5f && d < 1e-6, "a sound from before with fm in it keeps the first fm, to the sample");
    auto c = plain ({ { P::Fm, 0.f } });
    b->applySound (before (*c));
    expect (b->value (P::FmFirst) < 0.5f, "... one with none has the new fm waiting");
    c->addLink (Src::Wheel, P::Fm);
    b->applySound (before (*c));
    expect (b->value (P::FmFirst) > 0.5f, "... one whose fm is only moved by a link keeps the first");
    // the switch: as deep as it was, and back
    auto e = plain ({ { P::Fm, 0.4f }, { P::FmFirst, 1.f }, { P::Ratio, 3.f } });
    e->setFmFirst (false);
    const float k = e->value (P::Fm);
    const bool there = std::abs (fmDepth (k, 3.f, 200.f) - 0.4f * 0.4f * 1.2f * juce::MathConstants<float>::twoPi) < 0.01f;
    e->setFmFirst (true);
    expect (there && std::abs (e->value (P::Fm) - 0.4f) < 0.002f, "switching a sound to the new fm keeps how deep it goes (40% becomes " + pctText (k) + "), and back");
    // the factory: made of fm, the first; a touch of it, the new one
    a->loadPreset (presetNamed (*a, "first light"));
    const bool l1 = a->value (P::FmFirst) > 0.5f && std::abs (a->value (P::Fm) - 0.34f) < 0.001f;
    a->loadPreset (presetNamed (*a, "mayo cloud"));
    const bool l2 = a->value (P::FmFirst) < 0.5f && a->value (P::Fm) > 0.05f && a->value (P::Fm) < 0.15f;
    a->loadPreset (0);
    expect (l1 && l2 && a->value (P::FmFirst) < 0.5f, "factory sounds made of fm keep the first; the rest, and init, have the new one");
    // kept with the sound
    auto s = plain ({ { P::Fm, 0.5f }, { P::FmSoft, 0.7f }, { P::FmFade, -0.4f } });
    juce::MemoryBlock mb; s->getStateInformation (mb);
    auto q = plain (); q->setStateInformation (mb.getData(), (int) mb.getSize());
    expect (std::abs (q->value (P::FmSoft) - 0.7f) < 0.001f && std::abs (q->value (P::FmFade) + 0.4f) < 0.001f && q->value (P::FmFirst) < 0.5f, "soft and fade are kept with the project");
}
}

bool fmTests()
{
    std::printf ("\n-- fm\n");
    bad = 0;
    knobTests(); softTests(); fadeTests(); networkTests(); oldTests();
    if (bad > 0) std::printf ("fm: FAILED\n");
    return bad == 0;
}

void fmShots (const juce::File& dir)
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (kSr, 256);
    p->prepareToPlay (kSr, 256);
    p->loadPreset (0);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    auto* e = dynamic_cast<MajonezEditor*> (ed.get());
    if (e == nullptr) return;
    e->setScale (1.f);
    dir.createDirectory();
    auto go = [&] (const char* name, bool on) {
        juce::AudioBuffer<float> buf (2, 400);
        for (int f = 0; f < 50; ++f)
        {
            for (int k = 0; k < 2; ++k) { juce::MidiBuffer m; if (f == 0 && k == 0 && on) for (int n : { 48, 60, 67 }) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0); buf.clear(); p->processBlock (buf, m); }
            e->tickForTests();
        }
        auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.f);
        const auto file = dir.getChildFile (name);
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };
    e->openSectionForTests (ui::STimbre);
    go ("fm 1 none.png", false);
    p->setValue (P::Fm, 0.55f); p->setValue (P::FmFade, 0.35f);
    go ("fm 2 on a saw.png", true);
    p->setValue (P::FmSoft, 0.8f); p->setValue (P::FmFade, -0.3f); p->setValue (P::Nodes, 12.f);
    go ("fm 3 soft.png", true);
    p->loadPreset (presetNamed (*p, "first light"));
    go ("fm 4 the first.png", true);
    p->loadPreset (0);
    for (auto kv : std::initializer_list<std::pair<int, float>> { { P::Nodes, 14.f }, { P::Snap, 0.f }, { P::Spread, 0.5f }, { P::SpreadDn, 0.3f }, { P::Detune, 0.3f }, { P::NetMode, 3.f }, { P::Net, 0.55f }, { P::Focus, 0.4f }, { P::Reach, 0.8f } }) p->setValue (kv.first, kv.second);
    go ("fm 5 pull.png", true);
}
