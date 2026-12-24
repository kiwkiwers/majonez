// majonez tests: what each node does on its own: node length, node start and the second table; and the network's drive.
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
        buf.clear();
        p.processBlock (buf, m);
        for (int i = 0; i < bs; ++i) out.push_back (0.5f * (buf.getSample (0, i) + buf.getSample (1, i)));
        if (each) each ((double) (pos + bs) / kSr);
    }
    return out;
}
double hzOf (int note) { return 440.0 * std::exp2 ((note - 69) / 12.0); }
double level (const std::vector<float>& x, double a, double b)
{
    double e = 1e-20; int n = 0;
    for (size_t i = (size_t) (a * kSr); i < std::min (x.size(), (size_t) (b * kSr)); ++i) { e += (double) x[i] * x[i]; ++n; }
    return 10.0 * std::log10 (e / std::max (1, n));
}
double apart (const std::vector<float>& a, const std::vector<float>& b) { double d = 0.0; for (size_t i = 0; i < std::min (a.size(), b.size()); ++i) d = std::max (d, (double) std::abs (a[i] - b[i])); return d; }
// how much of a stretch is above `from` Hz (dB of the whole)
double above (const std::vector<float>& x, double at, double from, int order = 12)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.f);
    for (int i = 0; i < N; ++i) { const double t = juce::MathConstants<double>::twoPi * i / N; d[(size_t) i] = (float) (x[(size_t) (at * kSr) + (size_t) i] * (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t))); }
    f.performRealOnlyForwardTransform (d.data(), true);
    double all = 1e-20, hi = 1e-20;
    for (int k = 3; k < N / 2; ++k) { const double m = std::pow ((double) d[(size_t) (2 * k)], 2) + std::pow ((double) d[(size_t) (2 * k + 1)], 2); all += m; if (k * kSr / N > from) hi += m; }
    return 10.0 * std::log10 (hi / all);
}
// how much lies beside the note's overtones
double beside (const std::vector<float>& x, double from, double hz, int order = 15)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.f);
    for (int i = 0; i < N; ++i) { const double t = juce::MathConstants<double>::twoPi * i / N; d[(size_t) i] = (float) (x[(size_t) (from * kSr) + (size_t) i] * (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t))); }
    f.performRealOnlyForwardTransform (d.data(), true);
    double on = 1e-20, off = 1e-20;
    const double bin = kSr / N;
    for (int k = 30; k < N / 2 && k * bin < 18000.0; ++k)
    {
        const double fr = k * bin, m = std::pow ((double) d[(size_t) (2 * k)], 2) + std::pow ((double) d[(size_t) (2 * k + 1)], 2), h = std::round (fr / hz);
        (h >= 1 && std::abs (fr - h * hz) < 7 * bin ? on : off) += m;
    }
    return 10.0 * std::log10 (off / on);
}
using Set = std::vector<std::pair<int, float>>;
std::unique_ptr<MajonezProcessor> plain (const Set& set = {})
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (kSr, 256);
    p->prepareToPlay (kSr, 256);
    p->setCores (1);
    p->loadPreset (0);
    for (const auto& kv : Set { { P::Impact, 0.f }, { P::Speed, 0.f }, { P::Chaos, 0.f }, { P::Limiter, 0.f }, { P::Att, 0.f }, { P::Rel, 0.3f }, { P::Dec, 1.f }, { P::Sus, 1.f }, { P::Net, 0.f }, { P::Fold, 0.f }, { P::Fm, 0.f },
                                { P::Focus, 0.f }, { P::SeedLock, 1.f }, { P::Nodes, 8.f }, { P::VelSens, 0.f } }) p->setValue (kv.first, kv.second);
    for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
    for (const auto& kv : set) p->setValue (kv.first, kv.second);
    p->engine.syncSlots();
    return p;
}
juce::String db (double v) { return juce::String (juce::roundToInt (v)); }
juce::String db1 (double v) { return juce::String (v, 1); }
int presetNamed (MajonezProcessor& p, const char* name) { for (int i = 0; i < (int) p.presets.size(); ++i) if (p.presets[(size_t) i].name == name) return i; return -1; }
SynthView seen;
const VoiceView* newest (MajonezProcessor& p) { p.engine.synth.view.read (seen); return seen.newest >= 0 ? &seen.voices[(size_t) seen.newest] : nullptr; }

void driveTests()
{
    auto with = [] (std::initializer_list<std::pair<int, float>> more) { auto p = plain ({ { P::NetMode, 2.f }, { P::Spread, 0.f }, { P::SpreadDn, 0.f }, { P::Cutoff, 1.f }, { P::Detune, 0.3f }, { P::Speed, 0.3f } }); for (const auto& m : more) p->setValue (m.first, m.second); return p; };
    // as loud all along the knob, on more than one wave
    double most = 0.0; juce::String steps;
    for (float table : { 0.f, 7.f })
    {
        const double dry = level (run (*with ({ { P::Table, table } }), 2.5, { { 0.0, 60, 100 } }), 0.25, 2.5);
        for (float k : { 0.05f, 0.25f, 0.5f, 0.75f, 0.9f, 1.f }) { const double l = level (run (*with ({ { P::Net, k }, { P::Table, table } }), 2.5, { { 0.0, 60, 100 } }), 0.25, 2.5) - dry; most = std::max (most, std::abs (l)); steps << " " << db1 (l); }
        steps << (table == 0.f ? " /" : "");
    }
    double old[2]; int n = 0;
    for (float k : { 0.f, 1.f }) old[n++] = level (run (*with ({ { P::Net, k }, { P::DriveFirst, 1.f }, { P::Cutoff, 0.64f }, { P::Speed, 0.34f }, { P::Chaos, 0.26f } }), 1.2, { { 0.0, 60, 100 } }), 0.2, 1.2);
    expect (most < 3.0 && old[1] < old[0] - 7.0, "drive is about as loud all along the knob (" + steps.trim() + " dB; the first drive, all the way up: " + db (old[1] - old[0]) + ")");
    // it does more the further it goes
    double last = -200.0; bool rises = true; steps = {};
    for (float k : { 0.f, 0.25f, 0.5f, 0.75f, 1.f }) { const double h = above (run (*with ({ { P::Net, k }, { P::FmSoft, 1.f }, { P::Detune, 0.f } }), 1.0, { { 0.0, 60, 100 } }), 0.5, 600.0, 14); rises = rises && h > last + 0.5; last = h; steps << " " << db (h); }
    expect (rises, "... and rougher the further it goes (overtones of a pure tone:" + steps + " dB)");
    // on one pitch it stays a note, low and high
    double worst = -200.0;
    for (int note : { 36, 60, 84 }) worst = std::max (worst, beside (run (*with ({ { P::Net, 1.f }, { P::Detune, 0.f }, { P::Speed, 0.f } }), 1.3, { { 0.0, note, 100 } }), 0.5, hzOf (note)));
    expect (worst < -40.0, "... on one pitch it stays on the note's overtones (" + db (worst) + " dB beside them)");
    // nodes swap neighbours, the knob moves: no clicks
    {
        auto p = with ({ { P::Net, 0.1f }, { P::FmSoft, 1.f }, { P::Speed, 0.8f }, { P::Chaos, 0.6f } });
        const auto x = run (*p, 4.0, { { 0.0, 48, 100 } }, [&] (double t) { p->setValue (P::Net, (float) (0.5 + 0.5 * std::sin (t * 9.0))); });
        double w = -200.0;
        for (double t = 0.2; t < 3.8; t += 0.05) w = std::max (w, above (x, t, 12000.0));
        expect (w < -60.0, "... and moves without a click (" + db (w) + " dB above 12 kHz)");
    }
    // kept in sounds from before (and from the day before this)
    for (bool day : { false, true })
    {
        auto a = with ({ { P::Net, 0.7f }, { P::DriveFirst, 1.f } }), b = plain();
        auto t = a->captureSound (true).createCopy();
        auto q = t.getChildWithName ("params");
        for (int i : { (int) P::DriveFirst, (int) P::Table2, (int) P::Lean, (int) P::NodeLen, (int) P::NodeStart, (int) P::StartBy }) q.removeProperty (paramId (i), nullptr);
        if (! day) for (int i : { (int) P::NetFirst, (int) P::RingFirst }) q.removeProperty (paramId (i), nullptr);
        b->applySound (t);
        a->prepareToPlay (kSr, 256); b->prepareToPlay (kSr, 256);
        const double e = apart (run (*a, 1.0, { { 0.0, 55, 100 } }), run (*b, 1.0, { { 0.0, 55, 100 } }));
        expect (b->value (P::DriveFirst) > 0.5f && b->value (P::RingFirst) < 0.5f && e < 1e-6, day ? "a sound saved yesterday keeps the first drive too" : "a sound from before keeps its drive, to the sample");
    }
    auto f = plain();
    f->loadPreset (presetNamed (*f, "drift choir"));
    const bool none = f->value (P::DriveFirst) < 0.5f;
    int driven = 0, kept = 0;
    for (int i = 1; i < (int) f->presets.size(); ++i) { if (f->presets[(size_t) i].factoryIndex < 0) continue; f->loadPreset (i); if ((int) f->value (P::NetMode) == 2 && f->value (P::Net) > 0.f) { ++driven; kept += f->value (P::DriveFirst) > 0.5f ? 1 : 0; } }
    f->loadPreset (0);
    expect (none && driven > 0 && kept == driven && f->value (P::DriveFirst) < 0.5f, "factory sounds that drive (" + juce::String (driven) + ") keep theirs; the others, and init, have the new one");
}

void lengthTests()
{
    // held: nothing changes
    {
        auto a = plain(), b = plain ({ { P::NodeLen, 0.3f } });
        const auto xa = run (*a, 1.0, { { 0.0, 60, 100 } }), xb = run (*b, 1.0, { { 0.0, 60, 100 } });
        expect (std::abs (level (xa, 0.1, 0.2) - level (xa, 0.8, 1.0)) < 2.0 && level (xb, 0.0, 0.02) - level (xa, 0.0, 0.02) > -3.0, "held, a note stays; with a length it still starts as loud");
    }
    // each in its own time, the high ones sooner, down to nothing; the anchor stays
    {
        auto p = plain ({ { P::NodeLen, vNodeLen (1.f) }, { P::Snap, 0.f }, { P::Spread, 1.f }, { P::SpreadDn, 1.f }, { P::Nodes, 24.f }, { P::Reach, 1.f }, { P::Speed, 0.f } });
        std::vector<std::pair<float, float>> at;       // pitch, how much is left after 0.4 s
        float leftLate = 1.f;
        const auto x = run (*p, 4.0, { { 0.0, 60, 100 } }, [&] (double t) {
            const auto* v = newest (*p); if (v == nullptr) return;
            if (t > 0.4 && at.empty()) for (int i = 0; i < v->nodes; ++i) at.push_back ({ v->pitch[(size_t) i], v->alive[(size_t) i] });
            if (t > 3.9) leftLate = *std::max_element (v->alive.begin(), v->alive.begin() + v->nodes);
        });
        float lo = 1.f, hi = 0.f; double sx = 0, sy = 0, sxy = 0, sxx = 0, syy = 0; const double n = (double) at.size();
        for (auto& a : at) { lo = std::min (lo, a.second); hi = std::max (hi, a.second); const double y = std::log (std::max (1e-5f, a.second)); sx += a.first; sy += y; sxy += a.first * y; sxx += a.first * a.first; syy += y * y; }
        const double r = (n * sxy - sx * sy) / std::sqrt ((n * sxx - sx * sx) * (n * syy - sy * sy));
        expect (hi > lo * 2.f && r < -0.4 && leftLate < 0.02f && level (x, 3.5, 4.0) < level (x, 0.0, 0.2) - 30.0,
                "node length: the nodes die away one by one (" + pctText (lo) + " to " + pctText (hi) + " left after 0.4 s), the high ones sooner (" + juce::String (r, 2) + "), to silence");
        auto q = plain ({ { P::NodeLen, 0.f }, { P::Anchor, 0.8f } });
        const auto y = run (*q, 2.0, { { 0.0, 48, 100 } });
        expect (level (y, 1.5, 2.0) > level (y, 0.0, 0.05) - 20.0, "... under them the anchor stays (" + db (level (y, 1.5, 2.0) - level (y, 0.0, 0.05)) + " dB)");
    }
    // drawn: one node short, the rest held
    {
        auto p = plain(); p->lanes[NT::Len].offset[2] = -0.9f; p->linksChanged();
        float two = 1.f, rest = 0.f;
        run (*p, 1.5, { { 0.0, 60, 100 } }, [&] (double t) { if (t < 1.4) return; const auto* v = newest (*p); if (v == nullptr) return; two = v->alive[2]; rest = v->alive[3]; });
        expect (two < 0.01f && rest > 0.99f, "node length can be drawn: one node plucks, the others hold");
    }
    // the next note has them all back: in poly, mono (each note starts over), legato after a rest; not a legato note
    {
        juce::String s; bool ok = true;
        for (int mode : { 0, 1, 2 })
        {
            auto p = plain ({ { P::NodeLen, vNodeLen (0.4f) }, { P::Mode, (float) mode }, { P::Rel, 0.6f } });
            const auto x = run (*p, 4.0, { { 0.0, 60, 100 }, { 1.5, 62, 100 }, { 1.52, 60, 0 }, { 2.6, 62, 0 }, { 2.7, 60, 100 } });
            const double first = level (x, 0.0, 0.08), second = level (x, 1.5, 1.58) - first, third = level (x, 2.7, 2.78) - first;
            s << (mode == 0 ? "" : ", ") << db (second) << " / " << db (third);
            ok = ok && (mode == 2 ? second < -20.0 : second > -4.0) && third > -4.0;
        }
        expect (ok, "a new note has all its nodes again, in poly and mono, and in legato after a rest; a legato note goes on dying away (" + s + " dB)");
    }
    // hits: each starts it over
    {
        auto p = plain ({ { P::NodeLen, vNodeLen (0.3f) }, { P::Trig, 2.f }, { P::Sus, 0.4f }, { P::NodeRel, vNodeRel (0.3f) }, { P::NodeAtt, 0.f } });
        int up = 0; float was = 0.f, low = 1.f;
        run (*p, 4.0, { { 0.0, 60, 100 } }, [&] (double t) { const auto* v = newest (*p); if (v == nullptr || t < 0.1) return; const float a = v->alive[0]; low = std::min (low, a); if (a > 0.9f && was <= 0.9f) ++up; was = a; });
        expect (up >= 4 && low < 0.8f, "with hits, each hit starts a node over (" + juce::String (up) + " times, down to " + pctText (low) + " between)");
    }
    // no clicks: pure tones, played over and over
    {
        auto p = plain ({ { P::NodeLen, vNodeLen (0.25f) }, { P::FmSoft, 1.f }, { P::Mode, 1.f }, { P::Att, 0.35f } });
        const auto x = run (*p, 4.0, { { 0.0, 48, 100 }, { 0.6, 50, 100 }, { 1.1, 52, 100 }, { 1.6, 48, 100 }, { 2.2, 55, 100 }, { 3.0, 50, 100 } });
        double w = -200.0; for (double t = 0.0; t < 3.8; t += 0.04) w = std::max (w, above (x, t, 8000.0) + std::min (0.0, level (x, t, t + 0.085) + 30.0));
        expect (w < -55.0, "... no clicks as they come back (" + db (w) + " dB above 8 kHz)");
    }
}

void startTests()
{
    // together: to the sample as it was before there was a start (the lane flat, any order chosen)
    {
        auto a = plain(), b = plain ({ { P::StartBy, 3.f } });
        expect (apart (run (*a, 1.0, { { 0.0, 60, 100 } }), run (*b, 1.0, { { 0.0, 60, 100 } })) < 1e-9, "node start: together, the order means nothing");
    }
    // the orders
    const char* names[] = { "low", "high", "near", "far", "chance", "drawn" };
    const Set wide { { P::NodeStart, vNodeStart (1.f) }, { P::Snap, 0.f }, { P::Spread, 1.f }, { P::SpreadDn, 1.f }, { P::Nodes, 12.f }, { P::Reach, 1.f } };
    for (int by = 0; by < 6; ++by)
    {
        auto s = wide; s.push_back ({ P::StartBy, (float) by });
        auto p = plain (s);
        if (by == 5) { p->setValue (P::NodeStart, 0.f); for (int i = 0; i < 12; ++i) p->lanes[NT::Start].offset[(size_t) i] = vNodeStart (0.08f * (float) (12 - i)); p->linksChanged(); }
        std::array<double, kMaxNodes> in {}; std::array<float, kMaxNodes> pitch {}, w {};
        in.fill (-1.0);
        run (*p, 1.6, { { 0.0, 60, 100 } }, [&] (double t) { const auto* v = newest (*p); if (v == nullptr) return; for (int i = 0; i < v->nodes; ++i) if (in[(size_t) i] < 0.0 && v->alive[(size_t) i] > 0.f) { in[(size_t) i] = t; pitch[(size_t) i] = v->pitch[(size_t) i]; w[(size_t) i] = v->w[(size_t) i]; } });
        double first = 9.0, last = 0.0; int wrong = 0, missing = 0;
        for (int i = 0; i < 12; ++i)
        {
            if (in[(size_t) i] < 0.0) { ++missing; continue; }
            first = std::min (first, in[(size_t) i]); last = std::max (last, in[(size_t) i]);
            for (int j = 0; j < 12; ++j)
            {
                if (in[(size_t) i] >= in[(size_t) j]) continue;             // (i came in before j)
                if (by == 0) wrong += pitch[(size_t) i] > pitch[(size_t) j] + 0.6f; else if (by == 1) wrong += pitch[(size_t) i] < pitch[(size_t) j] - 0.6f;
                else if (by == 2) wrong += w[(size_t) i] < w[(size_t) j] - 0.05f; else if (by == 3) wrong += w[(size_t) i] > w[(size_t) j] + 0.05f;
                else if (by == 5) wrong += i < j;
            }
        }
        expect (wrong == 0 && missing == 0 && (by == 5 ? first > 0.05 : first < 0.02) && std::abs (last - (by == 5 ? 0.96 : 1.0)) < 0.03,
                juce::String ("first in: ") + names[by] + " (from " + juce::String (juce::roundToInt (first * 1000)) + " to " + juce::String (juce::roundToInt (last * 1000)) + " ms)");
    }
    // each with the note's own envelope: a short pluck, strummed slowly, still plucks at the end
    {
        const Set pluck { { P::Dec, 0.4f }, { P::Sus, 0.f }, { P::Rel, 0.2f }, { P::Spread, 0.f }, { P::SpreadDn, 0.f }, { P::Nodes, 6.f } };
        auto a = plain (pluck), b = plain (pluck);
        b->setValue (P::NodeStart, vNodeStart (1.5f));
        const auto xa = run (*a, 2.0, { { 0.0, 55, 100 } }), xb = run (*b, 2.0, { { 0.0, 55, 100 } });
        double lo = 200.0, hi = -200.0;
        for (int k = 0; k < 6; ++k) { const double l = level (xb, 0.3 * k, 0.3 * k + 0.05); lo = std::min (lo, l); hi = std::max (hi, l); }
        expect (level (xa, 1.5, 1.55) < level (xa, 0.0, 0.05) - 40.0 && hi - lo < 6.0 && level (xb, 0.27, 0.3) < lo - 6.0, "each node starts with the note's own attack and decay (six plucks, " + db1 (hi - lo) + " dB apart)");
        // the filter's envelope with it
        auto c = plain (pluck);
        c->setValue (P::NodeStart, vNodeStart (1.5f)); c->setValue (P::Cutoff, 0.25f); c->setValue (P::FEnvAmt, 0.5f); c->setValue (P::FEnvD, 0.5f); c->setValue (P::FEnvS, 0.f); c->setValue (P::Sus, 1.f); c->setValue (P::Dec, 1.f); c->setValue (P::Table, 5.f); c->setNorm (P::Position, 1.f);
        const auto xc = run (*c, 2.0, { { 0.0, 43, 100 } });
        const double open = above (xc, 0.905, 800.0, 11), shut = above (xc, 1.12, 800.0, 11);
        expect (open > shut + 10.0, "... and its own filter envelope (" + db (open) + " dB of brightness as the fourth comes in, " + db (shut) + " later)");
    }
    // all in, it is as it was
    {
        auto a = plain ({ { P::Detune, 0.2f } }), b = plain ({ { P::Detune, 0.2f }, { P::NodeStart, vNodeStart (0.3f) } });
        const double la = level (run (*a, 3.0, { { 0.0, 60, 100 } }), 1.0, 3.0), lb = level (run (*b, 3.0, { { 0.0, 60, 100 } }), 1.0, 3.0);
        expect (std::abs (la - lb) < 1.5, "once all are in, the note is as loud as ever (" + db1 (lb - la) + " dB)");
    }
    // let go early: those that haven't come in don't, the rest fade, and the voice is free again
    {
        juce::String s; bool ok = true;
        for (float sus : { 1.f, 0.f })
        {
            auto p = plain ({ { P::NodeStart, vNodeStart (2.f) }, { P::Rel, 0.45f }, { P::Sus, sus }, { P::Dec, 0.6f } });
            int inAtEnd = 0; double ended = 9.0; int before = 0;
            const auto x = run (*p, 3.0, { { 0.0, 60, 100 }, { 1.0, 60, 0 } }, [&] (double t) {
                const auto* v = newest (*p);
                if (v == nullptr) { if (t > 0.1) ended = std::min (ended, t); return; }
                int k = 0; for (int i = 0; i < v->nodes; ++i) k += v->alive[(size_t) i] > 0.f ? 1 : 0;
                if (t < 1.0) before = k; else inAtEnd = std::max (inAtEnd, k);
            });
            const double off = tRel (0.45f) + 1.0;
            ok = ok && before >= 3 && before <= 5 && inAtEnd <= before && ended > 1.05 && ended < off + 0.4 && level (x, 1.0, 1.02) - level (x, 0.98, 1.0) > -3.0;
            s << (s.isEmpty() ? "" : ", ") << before << " in, over at " << juce::String (ended, 2) << " s";
        }
        expect (ok, "let go early, the rest never come in and the voice ends (" + s + ")");
    }
    // fewer nodes in the middle of it: no voice left hanging
    {
        auto p = plain ({ { P::NodeStart, vNodeStart (0.2f) }, { P::Nodes, 24.f }, { P::Rel, 0.2f } });
        bool gone = false;
        run (*p, 2.0, { { 0.0, 60, 100 }, { 1.0, 60, 0 } }, [&] (double t) { if (t > 0.5 && t < 0.51) p->setValue (P::Nodes, 5.f); if (t > 1.8) gone = newest (*p) == nullptr; });
        expect (gone, "fewer nodes in the middle of a note leave nothing hanging");
    }
    // no clicks: pure tones, strummed over one another in one voice, and stolen
    for (int mode : { 0, 1 })
    {
        auto p = plain ({ { P::NodeStart, vNodeStart (0.15f) }, { P::FmSoft, 1.f }, { P::Mode, (float) mode }, { P::Voices, 1.f }, { P::Att, 0.35f }, { P::Rel, 0.5f } });
        std::vector<Ev> evs; for (int k = 0; k < 20; ++k) { evs.push_back ({ 0.19 * k, 48 + (k * 5) % 12, 100 }); if (k > 0) evs.push_back ({ 0.19 * k + 0.05, 48 + ((k - 1) * 5) % 12, 0 }); }
        const auto x = run (*p, 4.0, evs);
        double w = -200.0; for (double t = 0.0; t < 3.8; t += 0.04) w = std::max (w, above (x, t, 8000.0));
        expect (w < -50.0, juce::String (mode == 0 ? "a strum over a stolen voice" : "... and in mono") + ": no clicks (" + db (w) + " dB above 8 kHz)");
    }
    // poly legato: the note that takes over carries on from where the swarm was
    {
        auto p = plain ({ { P::NodeStart, vNodeStart (2.f) }, { P::Mode, 3.f } });
        int before = 0, after = 0, later = 0;
        const auto x = run (*p, 2.6, { { 0.0, 60, 100 }, { 1.0, 64, 100 }, { 1.01, 60, 0 } }, [&] (double t) {
            const auto* v = newest (*p); if (v == nullptr) return;
            int k = 0; for (int i = 0; i < v->nodes; ++i) k += v->alive[(size_t) i] > 0.f ? 1 : 0;
            if (t < 1.0) before = k; else if (t < 1.2) after = k; else later = k;
        });
        expect (before >= 3 && std::abs (after - before) <= 1 && later == 8, "poly legato carries the entrance on (" + juce::String (before) + " in, " + juce::String (after) + " after the change, then all " + juce::String (later) + ")");
        // mono: a new note starts it over; legato: it doesn't
        juce::String s; int got[2];
        for (int mode : { 1, 2 })
        {
            auto q = plain ({ { P::NodeStart, vNodeStart (0.5f) }, { P::Mode, (float) mode } });
            int k1 = 0;
            run (*q, 1.2, { { 0.0, 60, 100 }, { 1.0, 64, 100 } }, [&] (double t) { const auto* v = newest (*q); if (v == nullptr || t < 1.1) return; int k = 0; for (int i = 0; i < v->nodes; ++i) k += v->alive[(size_t) i] > 0.05f ? 1 : 0; if (k1 == 0) k1 = k; });
            got[mode - 1] = k1;
        }
        expect (got[0] <= 3 && got[1] == 8, "a mono note starts it over, a legato one doesn't (" + juce::String (got[0]) + " and " + juce::String (got[1]) + " in, a tenth of a second on)");
    }
    // a link from where they are: the ones on the left first
    {
        auto p = plain ({ { P::StartBy, 5.f } });
        p->links.clear(); const int l = p->addLink (Src::Field, P::NodeStart); p->links[(size_t) l].lo = 0.f; p->links[(size_t) l].hi = vNodeStart (0.6f); p->linksChanged();
        double early = 9.0, late = 0.0;
        std::array<bool, kMaxNodes> in {};
        run (*p, 1.2, { { 0.0, 60, 100 } }, [&] (double t) { const auto* v = newest (*p); if (v == nullptr) return; for (int i = 0; i < v->nodes; ++i) if (! in[(size_t) i] && v->alive[(size_t) i] > 0.f) { in[(size_t) i] = true; early = std::min (early, t); late = std::max (late, t); } });
        expect (late > early + 0.02, "node start can be linked to where the nodes are (" + juce::String (juce::roundToInt (early * 1000)) + " to " + juce::String (juce::roundToInt (late * 1000)) + " ms)");
    }
    // length counts from when each comes in
    {
        auto p = plain ({ { P::NodeStart, vNodeStart (1.f) }, { P::NodeLen, vNodeLen (0.3f) }, { P::Spread, 0.f }, { P::SpreadDn, 0.f } });
        const auto x = run (*p, 2.4, { { 0.0, 60, 100 } });
        expect (level (x, 1.0, 1.05) > level (x, 0.0, 0.05) - 4.0 && level (x, 2.1, 2.4) < level (x, 0.0, 0.05) - 30.0, "with a length too, each lasts from when it comes in");
    }
}

void secondTests()
{
    // all of it: the second table alone, as if it were the first
    for (float soft : { 0.f, 0.6f })
    {
        auto a = plain ({ { P::Table, 10.f }, { P::FmSoft, soft } }), b = plain ({ { P::Table, 0.f }, { P::Table2, 10.f }, { P::Lean, 1.f }, { P::FmSoft, soft } });
        const auto xa = run (*a, 0.6, { { 0.0, 57, 100 } }), xb = run (*b, 0.6, { { 0.0, 57, 100 } });
        expect (apart (xa, xb) < 1e-4 && level (xa, 0.1, 0.5) > -60.0, juce::String (soft == 0.f ? "all the nodes on the second table: as that table alone" : "... softened too") + " (" + juce::String (apart (xa, xb), 6) + " apart)");
    }
    {
        auto a = plain(), b = plain ({ { P::Table2, 4.f } }), c = plain ({ { P::Table2, 0.f }, { P::Lean, 0.6f } });
        const auto xa = run (*a, 0.6, { { 0.0, 57, 100 } });
        expect (apart (xa, run (*b, 0.6, { { 0.0, 57, 100 } })) < 1e-9 && apart (xa, run (*c, 0.6, { { 0.0, 57, 100 } })) < 1e-9, "none of them, or the same table twice: nothing changes");
    }
    // as loud in between, with fm and without
    {
        juce::String s; double most = 0.0;
        for (float fm : { 0.f, 0.5f })
            for (float t2 : { 1.f, 4.f, 10.f })
            {
                double l[5]; int k = 0;
                for (float lean : { 0.f, 0.25f, 0.5f, 0.75f, 1.f }) { auto p = plain ({ { P::Table2, t2 }, { P::Lean, lean }, { P::Nodes, 24.f }, { P::Detune, 0.2f }, { P::Fm, fm } }); l[k++] = level (run (*p, 2.0, { { 0.0, 53, 100 } }), 0.3, 2.0); }
                for (int i = 1; i < 4; ++i) { const double line = 10.0 * std::log10 (std::pow (10.0, l[0] / 10) * (1 - i / 4.0) + std::pow (10.0, l[4] / 10) * i / 4.0); if (std::abs (l[i] - line) > std::abs (most)) most = l[i] - line; }
            }
        expect (std::abs (most) < 2.5, "between the two it is as loud as they are (" + db1 (most) + " dB off at most)");
    }
    // half way some read one, some the other
    {
        int one = 0, two = 0, both = 0;
        for (int i = 0; i < 1000; ++i) { const float l = leanOf (0.5f, (float) i / 999.f); if (l < 0.1f) ++one; else if (l > 0.9f) ++two; else ++both; }
        auto p = plain ({ { P::Table, 0.f }, { P::Position, 0.f }, { P::Table2, 5.f }, { P::Lean, 0.5f }, { P::Nodes, 48.f }, { P::Cutoff, 1.f } });
        const double h = above (run (*p, 0.8, { { 0.0, 57, 100 } }), 0.4, 300.0, 14);
        double ends[2]; int k = 0; for (float l : { 0.f, 1.f }) { p->setValue (P::Lean, l); ends[k++] = above (run (*p, 0.8, { { 0.0, 57, 100 } }), 0.4, 300.0, 14); }
        expect (one > 150 && two > 150 && one + two + both == 1000 && h > std::min (ends[0], ends[1]) && h < std::max (ends[0], ends[1]), "half way, some nodes read one table, some the other (" + db (ends[0]) + ", " + db (h) + ", " + db (ends[1]) + " dB of brightness)");
    }
    // drawn: one node on the second table
    {
        auto p = plain ({ { P::Nodes, 2.f }, { P::Table2, 10.f } }), q = plain ({ { P::Nodes, 2.f }, { P::Table2, 10.f } });
        p->lanes[NT::Lean].offset[1] = 1.f; p->linksChanged();
        const auto x = run (*p, 0.5, { { 0.0, 60, 100 } }), y = run (*q, 0.5, { { 0.0, 60, 100 } });
        expect (apart (x, y) > 0.005, "it can be drawn across the nodes");
    }
    // moved by hand, with everything on: no clicks
    for (float fold : { 0.f, 0.5f })
    {
        auto p = plain ({ { P::Table, 7.f }, { P::Table2, 1.f }, { P::Position, 0.f }, { P::Fold, fold }, { P::Nodes, 12.f } });
        const auto x = run (*p, 4.0, { { 0.0, 36, 100 } }, [&] (double t) { p->setValue (P::Lean, (float) (0.5 - 0.5 * std::cos (t * 7.0))); });
        auto still = plain ({ { P::Table, 7.f }, { P::Table2, 1.f }, { P::Position, 0.f }, { P::Fold, fold }, { P::Nodes, 12.f }, { P::Lean, 0.5f } });
        const auto y = run (*still, 4.0, { { 0.0, 36, 100 } });
        double w = -200.0, w0 = -200.0; for (double t = 0.2; t < 3.8; t += 0.04) { w = std::max (w, above (x, t, 16000.0)); w0 = std::max (w0, above (y, t, 16000.0)); }
        expect (w < std::max (-60.0, w0 + 6.0), "moved back and forth it doesn't click" + juce::String (fold > 0.f ? ", folded too" : "") + " (" + db (w) + " dB at the top; still, " + db (w0) + ")");
    }
    // one of your own in the second place, beside another in the first: kept with the sound, undone, let go
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("majonez-two"); dir.createDirectory();
        auto file = [&] (const char* name, int harm) {
            const auto f = dir.getChildFile (name); f.deleteFile();
            juce::AudioBuffer<float> b (1, 2048); for (int i = 0; i < 2048; ++i) b.setSample (0, i, (float) (0.7 * std::sin (juce::MathConstants<double>::twoPi * i * harm / 2048.0) + 0.2 * std::sin (juce::MathConstants<double>::twoPi * i / 2048.0)));
            juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (f);
            if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (24))) w->writeFromAudioSampleBuffer (b, 0, 2048);
            return f;
        };
        auto p = plain(); juce::String err;
        const bool in1 = p->loadTable (file ("majonez-one.wav", 3), err), in2 = p->loadTable (file ("majonez-two.wav", 7), err, 1);
        p->hearSecond();
        expect (in1 && in2 && p->tableNow().name == "majonez-one" && p->tableNow (1).name == "majonez-two" && (int) p->value (P::Table2) == Wavetables::userIndex() && std::abs (p->value (P::Lean) - 0.5f) < 1e-4f,
                "a table of your own in each place; choosing a second one lets it be heard" + (err.isEmpty() ? juce::String() : " (" + err + ")"));
        const auto xa = run (*p, 0.5, { { 0.0, 57, 100 } });
        juce::MemoryBlock mb; p->getStateInformation (mb);
        dir.deleteRecursively();
        auto q = plain(); q->setStateInformation (mb.getData(), (int) mb.getSize());
        q->prepareToPlay (kSr, 256); p->prepareToPlay (kSr, 256);
        const double d = apart (run (*p, 0.5, { { 0.0, 57, 100 } }), run (*q, 0.5, { { 0.0, 57, 100 } }));
        expect (q->tableNow().name == "majonez-one" && q->tableNow (1).name == "majonez-two" && d < 2e-3 && level (xa, 0.1, 0.5) > -60.0, "both come back with the project, the files gone (" + juce::String (d, 5) + " apart)");
        const auto two = p->captureSound();
        p->loadPreset (0);
        const bool clean = p->userTables[0] == nullptr && p->userTables[1] == nullptr && p->value (P::Lean) < 0.001f;
        p->applySound (two);
        expect (clean && p->tableNow (1).name == "majonez-two" && p->tableNow().name == "majonez-one", "... and with undo; a new sound has neither");
        // swapped while they play, thrown away in between
        run (*p, 2.0, { { 0.0, 57, 100 } }, [&] (double t) { const int k = (int) (t * 187.5); if (k % 9 == 0) { auto a = p->userTables[0]; auto b = p->userTables[1]; p->setUserTable (b, {}, 0); p->setUserTable (a, {}, 1); } if (k % 40 == 0) { p->clearTableCacheForTests(); p->setUserTable (nullptr, {}, 1); } p->freeRetired(); });
        expect (true, "tables swapped under a playing note");
    }
}

void allTests()
{
    // everything of this at once, changing: finite, and no voice left over
    auto p = plain ({ { P::Nodes, 32.f }, { P::Voices, 6.f }, { P::Speed, 0.5f }, { P::Chaos, 0.5f } });
    juce::Random r (77);
    bool finite = true; double top = 0.0;
    std::vector<Ev> evs; for (int k = 0; k < 90; ++k) { const double t = 0.1 * k; const int n = 36 + r.nextInt (48); evs.push_back ({ t, n, 30 + r.nextInt (97) }); evs.push_back ({ t + 0.02 + 0.5 * r.nextDouble(), n, 0 }); }
    bool none = false;
    const auto x = run (*p, 16.0, evs, [&] (double t) {
        if (t > 15.9) none = newest (*p) == nullptr;
        if (t > 9.0) { p->setValue (P::Rel, 0.2f); return; }
        const int ps[] = { P::NodeLen, P::NodeStart, P::StartBy, P::Lean, P::Table2, P::Table, P::Net, P::NetMode, P::Fold, P::Fm, P::FmSoft, P::Position, P::Trig, P::Mode, P::Nodes, P::Att, P::Rel, P::Sus, P::FEnvAmt, P::FMode };
        if (r.nextInt (6) == 0) { const int q = ps[r.nextInt (juce::numElementsInArray (ps))]; p->setValue (q, synthParam (q).fromNorm (r.nextFloat())); }
    });
    for (float v : x) { finite = finite && std::isfinite (v); top = std::max (top, (double) std::abs (v)); }
    expect (finite && top < 12.0 && none, "all of it thrown about under many notes: it holds, and every voice ends (peak " + juce::String (top, 2) + ")");
}
}

bool nodeTests()
{
    std::printf ("\n-- node length, node start, second table, drive\n");
    bad = 0;
    driveTests(); lengthTests(); startTests(); secondTests(); allTests();
    if (bad > 0) std::printf ("nodes: FAILED\n");
    return bad == 0;
}

void nodeShots (const juce::File& dir)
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
    auto go = [&] (const char* name, int frames) {
        juce::AudioBuffer<float> buf (2, 400);
        for (int f = 0; f < frames; ++f)
        {
            for (int k = 0; k < 2; ++k) { juce::MidiBuffer m; if (f == 0 && k == 0) for (int n : { 48, 60, 67 }) { m.addEvent (juce::MidiMessage::noteOff (1, n), 0); m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 1); } buf.clear(); p->processBlock (buf, m); }
            e->tickForTests();
        }
        auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.f);
        const auto file = dir.getChildFile (name);
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };
    e->openSectionForTests (ui::SEnvelope);
    go ("nodes 1 envelope.png", 40);
    p->setValue (P::NodeStart, vNodeStart (1.6f)); p->setValue (P::NodeLen, vNodeLen (2.f)); p->setValue (P::Nodes, 24.f);
    go ("nodes 2 coming in.png", 45);
    e->openSectionForTests (ui::STimbre);
    p->setValue (P::NodeStart, 0.f); p->setValue (P::NodeLen, 1.f);
    go ("nodes 3 timbre.png", 40);
    p->setValue (P::Lean, 0.5f); p->setValue (P::NetMode, 2.f); p->setValue (P::Net, 0.6f); p->setValue (P::DriveFirst, 1.f);
    go ("nodes 4 second table.png", 40);
    for (int i = 0; i < 24; ++i) p->lanes[NT::Len].offset[(size_t) i] = -0.7f * (float) ((i * 7) % 24) / 24.f;
    p->linksChanged();
    e->setLaneForTests (NT::Len);
    e->openTableBrowser (1);
    go ("nodes 5 browser.png", 20);
    e->openTableBrowser (1);
    p->setValue (P::StartBy, 4.f); p->setValue (P::NodeStart, vNodeStart (0.4f)); p->setValue (P::FmSoft, 1.f); p->setValue (P::Fm, 0.4f);
    go ("nodes 6 fm.png", 20);
    e->openSectionForTests (ui::SEnvelope);
    go ("nodes 7 lane.png", 40);
}
