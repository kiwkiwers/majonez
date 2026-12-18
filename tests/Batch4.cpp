// majonez tests: the fourth list. Snap (free, intervals, scale with custom notes), the Boundary (size, wall hits),
// rhythm lanes, one grid, the Observer's behaviour and beam, sends by place, one swarm for the whole chord.
#include "../src/PluginProcessor.h"
#include "../src/PluginEditor.h"
#include <cstdio>
#include <set>

using namespace mz;

namespace
{
int bad = 0;
void expect (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok) ++bad;
}
std::unique_ptr<MajonezProcessor> fresh()
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 256);
    p->prepareToPlay (48000.0, 256);
    p->initSound();
    for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
    p->engine.syncSlots();
    return p;
}
void play (MajonezProcessor& p, double secs, std::vector<int> notes, std::function<void (int)> each = {},
           std::function<void (int, juce::MidiBuffer&)> events = {}, juce::AudioBuffer<float>* keep = nullptr)
{
    juce::AudioBuffer<float> buf (2, 256);
    for (int k = 0, pos = 0; pos < (int) (secs * 48000.0); pos += 256, ++k)
    {
        juce::MidiBuffer m;
        if (k == 0) for (int n : notes) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        if (events) events (k, m);
        buf.clear();
        p.processBlock (buf, m);
        if (keep != nullptr) for (int c = 0; c < 2; ++c) keep->copyFrom (c, k * 256, buf, c, 0, 256);
        if (each) each (k);
    }
}
void quiet (MajonezProcessor& p)
{
    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer m;
    for (int ch = 1; ch <= 16; ++ch) m.addEvent (juce::MidiMessage::allNotesOff (ch), 0);
    p.processBlock (buf, m);
    p.engine.synth.panic();
    for (int i = 0; i < 40; ++i) { juce::MidiBuffer e; buf.clear(); p.processBlock (buf, e); }
}
SynthView look (MajonezProcessor& p) { SynthView v; p.engine.synth.view.read (v); return v; }
// every node offset seen while a note plays (rounded to a hundredth of a semitone)
std::set<int> offsets (MajonezProcessor& p, int note, double secs = 2.0)
{
    std::set<int> s;
    play (p, secs, { note }, [&] (int k) {
        if (k < 20) return;
        const auto v = look (p);
        for (const auto& vv : v.voices) if (vv.note == note) for (int i = 0; i < vv.nodes; ++i) s.insert (juce::roundToInt (vv.pitch[(size_t) i] * 100.f));
    });
    quiet (p);
    return s;
}

// ---------------------------------------------------------------- snap
void snapTests()
{
    auto p = fresh();
    p->setValue (P::Nodes, 24); p->setValue (P::Spread, 1.f); p->setValue (P::SpreadDn, 1.f); p->setValue (P::Focus, 0.f); p->setValue (P::Reach, 1.f);
    p->setValue (P::Snap, 1.f);
    auto s = offsets (*p, 60);
    bool ok = s.size() > 1;
    for (int o : s) ok = ok && (o == 0 || std::abs (o) == 1200 || std::abs (o) == 1902 || std::abs (o) == 2400);
    expect (ok, "intervals start as harmonic: octaves and the fifth over the octave (as before), " + juce::String ((int) s.size()) + " places seen");
    p->setIntervals ((1u << 7));
    s = offsets (*p, 60);
    ok = s.size() > 1;
    for (int o : s) ok = ok && (o == 0 || std::abs (o) == 700);
    expect (ok, "intervals: only the fifth picked, the nodes land on it, up or down, or on the note");
    // a custom scale: C E G
    p->setValue (P::Snap, 2.f); p->setValue (P::ScaleType, (float) kCustomScale); p->setValue (P::Root, 0.f);
    p->setCustomScale ((uint16_t) ((1u << 0) | (1u << 4) | (1u << 7)));
    s = offsets (*p, 62);
    ok = s.size() > 1;
    for (int o : s) { const int pc = (((62 * 100 + o) / 100) % 12 + 12) % 12; ok = ok && (o == 0 || (o % 100 == 0 && (pc == 0 || pc == 4 || pc == 7))); }
    expect (ok, "a custom scale (C, E, G): the nodes of a D land only on C, E or G (the D itself stays)");
    // kept with the sound; a sound from before has harmonic and major
    auto t = p->captureSound (false);
    p->setIntervals (0); p->setCustomScale (0);
    p->applySound (t);
    expect (p->intervalsNow() == (1u << 7) && p->customScaleNow() == ((1u << 0) | (1u << 4) | (1u << 7)), "the picked notes are kept with the sound");
    t.removeProperty ("intervals", nullptr); t.removeProperty ("customScale", nullptr);
    p->applySound (t);
    expect (p->intervalsNow() == kHarmonicIntervals && p->customScaleNow() == kMajorMask, "a sound from before: harmonic intervals, the custom scale major");
}
// ---------------------------------------------------------------- the Boundary
// hits started (a node's hit rising past half) over a stretch
int hitsIn (MajonezProcessor& p, double secs)
{
    int n = 0;
    std::array<float, kMaxNodes> prev {};
    play (p, secs, { 60 }, [&] (int k) {
        const auto v = look (p);
        for (const auto& vv : v.voices)
            if (vv.note == 60)
                for (int i = 0; i < vv.nodes; ++i) { if (k > 10 && vv.hit[(size_t) i] > 0.5f && prev[(size_t) i] <= 0.5f) ++n; prev[(size_t) i] = vv.hit[(size_t) i]; }
    });
    quiet (p);
    return n;
}
void boundaryTests()
{
    expect (synthParam (P::Scale).name == "size" && ! synthParam (P::Warp).automatable && synthParam (P::Trig).name == "hits"
            && synthParam (P::Trig).choices.size() == 4, "the Boundary's scale is size; warp is gone; the trigger is hits: off, ring, walls, lanes");
    auto p = fresh();
    p->setValue (P::Nodes, 24); p->setValue (P::Speed, 0.6f); p->setValue (P::Chaos, 0.5f);
    p->setValue (P::Trig, 2.f);
    p->setValue (P::Shape, 0.f); p->setValue (P::Spin, 0.f);
    const int still = hitsIn (*p, 4.0);
    p->setValue (P::Shape, 3.f); p->setValue (P::Spin, 0.8f);
    const int star = hitsIn (*p, 4.0);
    expect (star > 0 && star > still, "wall hits: a spinning star knocks the swarm more than a still circle (" + juce::String (star) + " hits against " + juce::String (still) + ")");
    p->setValue (P::Trig, 1.f);
    const int ring = hitsIn (*p, 4.0);
    expect (ring > 0, "ring hits still work (" + juce::String (ring) + ")");
    // an old sound with the trigger on: hits from the ring
    auto t = p->captureSound (false);
    t.getChildWithName ("params").setProperty (paramId (P::Trig), 1.0f, nullptr);
    p->applySound (t);
    expect ((int) p->value (P::Trig) == 1, "a sound from before with the trigger on: hits from the ring");
}
// ---------------------------------------------------------------- rhythm lanes
// how many times node i is struck (its hit rising past a third), and its highest hit, over a stretch
struct Strikes { int n = 0; float top = 0.f; };
std::array<Strikes, kMaxNodes> strikes (MajonezProcessor& p, double secs)
{
    std::array<Strikes, kMaxNodes> s {};
    std::array<float, kMaxNodes> prev {};
    play (p, secs, { 60 }, [&] (int k) {
        const auto v = look (p);
        for (const auto& vv : v.voices)
            if (vv.note == 60)
                for (int i = 0; i < vv.nodes; ++i)
                {
                    const float h = vv.hit[(size_t) i];
                    if (k > 4 && h > 0.33f && prev[(size_t) i] <= 0.33f) ++s[(size_t) i].n;
                    s[(size_t) i].top = std::max (s[(size_t) i].top, h);
                    prev[(size_t) i] = h;
                }
    });
    quiet (p);
    return s;
}
void laneTests()
{
    expect (euclidHit (0, 8, 3, 0) && ! euclidHit (1, 8, 3, 0) && [] { int n = 0; for (int i = 0; i < 16; ++i) n += euclidHit (i, 16, 5, 3) ? 1 : 0; return n; }() == 5,
            "Euclidean: 5 hits over 16 steps, as evenly as they go");
    const auto t = RhythmLanes().toTree();
    const auto back = RhythmLanes::fromTree (t);
    expect (back.lane[0].on && back.lane[0].at (0) == 2 && back.lane[0].at (4) == 1 && back.lane[3].steps == 12 && back.lane[2].euclid, "the lanes keep with the sound (and start on the quarters, an accent on the one)");
    auto p = fresh();
    p->setValue (P::Nodes, 16); p->setValue (P::Trig, 3.f); p->setValue (P::Dec, 0.15f);
    // lane 1 alone: quarters at 120 (two a second) on every node
    auto s = strikes (*p, 4.0);
    expect (s[0].n >= 7 && s[0].n <= 9 && s[5].n == s[0].n && s[0].top > 0.85f, "lane 1: quarter notes on every node (" + juce::String (s[0].n) + ", " + juce::String (s[5].n) + " in 4 s), the one accented (top " + juce::String (s[0].top, 2) + ")");
    // a lane on the nearest quarter of the swarm only
    RhythmLanes r;
    r.lane[0].on = false;
    r.lane[1].on = true; r.lane[1].euclid = false; r.lane[1].band = 1; r.lane[1].rate = 10;      // eighths
    for (int i = 0; i < 16; ++i) r.lane[1].step[(size_t) i] = 1;
    p->engine.setRhythm (r);
    s = strikes (*p, 3.0);
    int struck = 0, never = 0;
    for (int i = 0; i < 16; ++i) { if (s[(size_t) i].n > 0) ++struck; else ++never; }
    expect (struck >= 3 && never >= 6, "a lane on the nearest quarter strikes only some of the swarm (" + juce::String (struck) + " of 16 nodes)");
    // chance 0: nothing; ratchet 2: twice as many
    r.lane[1].band = 0;
    r.lane[1].chance.fill (0);
    p->engine.setRhythm (r);
    s = strikes (*p, 2.0);
    expect (s[0].n == 0, "a chance of 0: no hits");
    r.lane[1].chance.fill (100); r.lane[1].rate = 7;            // quarters
    p->engine.setRhythm (r);
    const int plain = strikes (*p, 3.0)[0].n;
    r.lane[1].ratchet.fill (2);
    p->engine.setRhythm (r);
    const int doubled = strikes (*p, 3.0)[0].n;
    expect (doubled >= plain * 2 - 1, "a ratchet of 2: twice the hits (" + juce::String (plain) + " -> " + juce::String (doubled) + ")");
    // kept with the sound
    auto snd = p->captureSound (false);
    p->engine.setRhythm (RhythmLanes());
    p->applySound (snd);
    expect (p->engine.rhythmNow().lane[1].ratchet[3] == 2 && ! p->engine.rhythmNow().lane[0].on, "the lanes come back with the sound");
}
// ---------------------------------------------------------------- one grid
// the samples where node `node` is struck (a block's end: within 256 samples)
std::vector<int> strikeTimes (MajonezProcessor& p, double secs, int node = -1)
{
    std::vector<int> t;
    std::array<float, kMaxNodes> prev {};
    play (p, secs, { 60 }, [&] (int k) {
        const auto v = look (p);
        for (const auto& vv : v.voices)
            if (vv.note == 60)
                for (int i = 0; i < vv.nodes; ++i)
                {
                    const float h = vv.hit[(size_t) i];
                    if (k > 4 && h > 0.33f && prev[(size_t) i] <= 0.33f && (node < 0 || i == node)) t.push_back ((k + 1) * 256);
                    prev[(size_t) i] = h;
                }
    });
    quiet (p);
    return t;
}
// how many times an lfo's saw starts over in a stretch
int sawWraps (MajonezProcessor& p, int lfo, double secs)
{
    int n = 0;
    float prev = 0.f;
    play (p, secs, { 60 }, [&] (int k) {
        const float v = p.engine.synth.globalSources()[(size_t) (Src::Lfo1 + lfo)];
        if (k > 2 && v < prev - 0.8f) ++n;
        prev = v;
    });
    quiet (p);
    return n;
}
juce::ValueTree oldSound (MajonezProcessor& p, std::initializer_list<std::pair<const char*, float>> vals)
{
    auto t = p.captureSound (false);
    auto ps = t.getChildWithName ("params");
    for (int i = P::InTime; i <= P::HitsFree; ++i) ps.removeProperty (paramId (i), nullptr);
    for (const auto& kv : vals) ps.setProperty (kv.first, kv.second, nullptr);
    return t;
}
void gridTests()
{
    // the LFOs: in time, one cycle a step of the grid
    {
        auto p = fresh();
        p->setValue (P::Nodes, 1); p->setValue (P::L1Shape, 2.f);
        p->setValue (P::InTime, 1.f); p->setValue (P::L1Grid, 5.f);           // quarters at 120: two a second
        const int quarters = sawWraps (*p, 0, 4.0);
        p->setValue (P::Feel, 1.f);
        const int triplets = sawWraps (*p, 0, 4.0);
        p->setValue (P::Feel, 0.f); p->setValue (P::L1Free, 1.f); p->setValue (P::L1Rate, 0.f);
        const int free = sawWraps (*p, 0, 4.0);
        expect (std::abs (quarters - 8) <= 1 && std::abs (triplets - 12) <= 1 && free <= 2,
                "in time: an lfo on 1/4 cycles 8 times in 4 s, on 1/4T 12 times; kept free it takes its own (slow) rate (" + juce::String (quarters) + ", "
                + juce::String (triplets) + ", " + juce::String (free) + ")");
    }
    // spin: once round a bar, either way
    {
        auto p = fresh();
        p->setValue (P::Nodes, 2); p->setValue (P::InTime, 1.f);
        p->setValue (P::SpinGrid, (float) (kSpinGridStill + 1 + 3));     // +1 bar
        float a0 = 0.f, a1 = 0.f;
        play (*p, 2.5, { 60 }, [&] (int k) { if (k == 20) a0 = p->engine.synth.spinAngle(); if (k == 20 + 375) a1 = p->engine.synth.spinAngle(); });
        quiet (*p);
        const float fwd = (a1 - a0) / juce::MathConstants<float>::twoPi;
        p->setValue (P::SpinGrid, (float) (kSpinGridStill - 1 - 3));     // -1 bar
        play (*p, 2.5, { 60 }, [&] (int k) { if (k == 20) a0 = p->engine.synth.spinAngle(); if (k == 20 + 375) a1 = p->engine.synth.spinAngle(); });
        quiet (*p);
        const float back = (a1 - a0) / juce::MathConstants<float>::twoPi;
        expect (std::abs (fwd - 1.f) < 0.05f && std::abs (back + 1.f) < 0.05f,
                "in time: spin +1 bar turns the Boundary once round in a bar, -1 bar the other way (" + juce::String (fwd, 2) + ", " + juce::String (back, 2) + " turns)");
    }
    // hits wait for the grid; kept free they do not
    {
        auto p = fresh();
        p->setValue (P::Nodes, 16); p->setValue (P::Speed, 0.75f); p->setValue (P::Chaos, 0.4f);
        p->setValue (P::Trig, 1.f); p->setValue (P::Sus, 0.f); p->setValue (P::Att, 0.f); p->setValue (P::Dec, 0.05f);
        auto onGrid = [&] (int step) {
            const auto t = strikeTimes (*p, 4.0);
            int near = 0;
            for (int x : t) { const int r = x % step; if (r <= 600) ++near; }
            return std::make_pair (near, (int) t.size());
        };
        p->setValue (P::InTime, 1.f); p->setValue (P::HitsGrid, 6.f);          // eighths: 12000 samples
        const auto a = onGrid (12000);
        p->setValue (P::HitsFree, 1.f);
        const auto b = onGrid (12000);
        expect (a.second >= 6 && a.first >= a.second * 9 / 10 && b.second >= 6 && b.first < b.second * 6 / 10,
                "in time: hits land on the eighths (" + juce::String (a.first) + " of " + juce::String (a.second) + "); kept free, anywhere ("
                + juce::String (b.first) + " of " + juce::String (b.second) + ")");
    }
    // swing: the lanes' sixteenths go long, short, long, short
    {
        auto p = fresh();
        p->setValue (P::Nodes, 4); p->setValue (P::Trig, 3.f); p->setValue (P::Att, 0.f); p->setValue (P::Dec, 0.45f); p->setValue (P::Sus, 0.f);   // (a hit falls in ~25 ms: the view sees each)
        RhythmLanes r;
        r.lane[0].euclid = false; r.lane[0].rate = 13;
        for (int i = 0; i < 16; ++i) r.lane[0].step[(size_t) i] = 1;
        p->engine.setRhythm (r);
        auto gaps = [&] {
            const auto t = strikeTimes (*p, 3.0, 0);
            std::vector<int> g;
            for (size_t i = 1; i < t.size(); ++i) g.push_back (t[i] - t[i - 1]);
            return g;
        };
        const auto even = gaps();
        p->setValue (P::Swing, 1.f);                       // 75%: 9000 then 3000 samples
        const auto swung = gaps();
        int evenOk = 0, longs = 0, shorts = 0;
        for (int g : even) if (std::abs (g - 6000) <= 512) ++evenOk;
        for (int g : swung) { if (std::abs (g - 9000) <= 512) ++longs; if (std::abs (g - 3000) <= 512) ++shorts; }
        expect (even.size() >= 10 && evenOk >= (int) even.size() - 1, "no swing: the sixteenths are even (" + juce::String (evenOk) + " of " + juce::String ((int) even.size()) + ")");
        expect (swung.size() >= 10 && longs >= 4 && shorts >= 4 && longs + shorts >= (int) swung.size() - 1,
                "swing 75%: long, short, long, short (" + juce::String (longs) + " long, " + juce::String (shorts) + " short of " + juce::String ((int) swung.size()) + ")");
    }
    // sounds from before: their syncs become in time
    {
        auto p = fresh();
        p->setValue (P::Trig, 1.f);
        p->applySound (oldSound (*p, { { "trigSync", 14.f }, { "speedSync", 9.f } }));     // hits 1/16, speed 1/4T
        expect (p->value (P::InTime) > 0.5f && (int) p->value (P::Feel) == 0 && (int) p->value (P::HitsGrid) == 7 && p->value (P::HitsFree) < 0.5f
                && p->value (P::SpeedFree) < 0.5f && (int) p->value (P::SpeedGrid) == 6 && p->value (P::SpinFree) > 0.5f && p->value (P::L1Free) > 0.5f,
                "a sound from before with hits on 1/16 and speed on 1/4T: in time, straight, hits on 1/16, speed on the nearest (1/8), the rest kept free");
        p->initSound();
        p->applySound (oldSound (*p, { { "l1sync", 1.f }, { "l1div", 8.f } }));                 // lfo 1 on 1/4T
        expect (p->value (P::InTime) > 0.5f && (int) p->value (P::Feel) == 1 && (int) p->value (P::L1Grid) == 5 && p->value (P::L1Free) < 0.5f
                && p->value (P::L2Free) > 0.5f && p->value (P::HitsFree) > 0.5f, "a sound from before with lfo 1 on 1/4T: in time, triplets, lfo 1 on 1/4, the rest free");
        p->initSound();
        p->applySound (oldSound (*p, { { "seqSync", 1.f } }));
        expect (p->value (P::InTime) < 0.5f, "a sound from before with nothing synced (the sequencer unused): not in time");
        int chain = -1;
        for (int i = 0; i < (int) p->presets.size(); ++i) if (p->presets[(size_t) i].name == "chain link") chain = i;
        p->loadPreset (chain);
        expect (chain >= 0 && p->value (P::InTime) > 0.5f && (int) p->value (P::Feel) == 1 && (int) p->value (P::HitsGrid) == 6,
                "chain link (hits on 1/8T): in time, triplets, hits on 1/8");
        auto t = p->captureSound (false);
        p->initSound();
        p->applySound (t);
        expect (p->value (P::InTime) > 0.5f && (int) p->value (P::Feel) == 1 && p->value (P::SpeedFree) > 0.5f, "in time, the feel and what is kept free come back with the sound");
    }
    {
        // the factory sounds that had a sync of their own are in time now (the rest are not)
        auto q = fresh();
        juce::StringArray inTime;
        int factory = 0;
        for (int i = 0; i < (int) q->presets.size(); ++i)
        {
            if (q->presets[(size_t) i].factoryIndex < 0) continue;
            ++factory;
            q->loadPreset (i);
            if (q->value (P::InTime) > 0.5f) inTime.add (q->presets[(size_t) i].name);
        }
        expect (inTime.size() >= 13 && inTime.size() < factory, juce::String (inTime.size()) + " of " + juce::String (factory) + " factory sounds are in time: " + inTime.joinIntoString (", "));
    }
    expect (gridName (5, 1) == "1/4T" && gridName (2, 2) == "2 bars dotted" && spinGridName (kSpinGridStill - 1, 0) == "-8 bars"
            && spinGridName (kSpinGridStill + kGridSize, 0) == "+1/32", "the grid's names: 1/4T, 2 bars dotted, -8 bars, +1/32");
}
// ---------------------------------------------------------------- the Observer
// the swarm's middle and the Observer (field units) as a note plays, block by block
struct ObsLook { float ox, oy, cx, cy, heard; };
std::vector<ObsLook> watchObserver (MajonezProcessor& p, double secs, int note = 60, int vel = 100)
{
    std::vector<ObsLook> out;
    juce::AudioBuffer<float> buf (2, 256);
    for (int k = 0, pos = 0; pos < (int) (secs * 48000.0); pos += 256, ++k)
    {
        juce::MidiBuffer m;
        if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), 0);
        buf.clear();
        p.processBlock (buf, m);
        const auto v = look (p);
        float cx = 0.f, cy = 0.f, heard = 0.f;
        int n = 0;
        for (const auto& vv : v.voices)
            if (vv.note == note) for (int i = 0; i < vv.nodes; ++i) { cx += vv.x[(size_t) i]; cy += vv.y[(size_t) i]; heard += vv.w[(size_t) i] > 0.05f ? 1.f : 0.f; ++n; }
        if (n == 0) continue;
        const float ox = (p.norm (P::ObsX) + p.engine.synth.uiObsDX.load() - 0.5f) * kFieldW, oy = (p.norm (P::ObsY) + p.engine.synth.uiObsDY.load() - 0.5f) * kFieldH;
        out.push_back ({ ox, oy, cx / (float) n, cy / (float) n, heard / (float) n });
    }
    quiet (p);
    return out;
}
void observerTests()
{
    auto p = fresh();
    p->setValue (P::Nodes, 24); p->setValue (P::Reach, 0.6f); p->setValue (P::Focus, 0.f);
    p->setValue (P::ObsX, 0.3f); p->setValue (P::ObsY, 0.5f);
    // still: where the knobs say
    auto w = watchObserver (*p, 1.0);
    expect (std::abs (p->engine.synth.uiObsDX.load()) < 1e-6f && std::abs (p->engine.synth.uiObsDY.load()) < 1e-6f, "still: the Observer stays where you put it");
    // orbit, in time on 1 bar: once round in 2 s, round where the knobs put it
    p->setValue (P::ObsMove, 2.f); p->setValue (P::InTime, 1.f); p->setValue (P::ObsGrid, 3.f);
    float lo = 1.f, hi = -1.f, turned = 0.f, lastA = 0.f;
    bool first = true;
    play (*p, 3.0, { 60 }, [&] (int k) {
        if (k < 94) return;                       // (after it has caught up with its path)
        const float dx = p->engine.synth.uiObsDX.load() * kFieldW, dy = p->engine.synth.uiObsDY.load() * kFieldH;
        lo = std::min (lo, dx); hi = std::max (hi, dx);
        const float a = std::atan2 (dy, dx);
        if (! first) { float d = a - lastA; d -= juce::MathConstants<float>::twoPi * std::floor ((d + juce::MathConstants<float>::pi) / juce::MathConstants<float>::twoPi); turned += d; }
        lastA = a; first = false;
    });
    quiet (*p);
    const float turns = turned / juce::MathConstants<float>::twoPi;
    expect (hi - lo > 1.0f && std::abs (turns - 1.25f) < 0.1f, "orbit, in time on 1 bar: round where you put it, once in 2 s (" + juce::String (turns, 2) + " turns in 2.5 s, "
            + juce::String (hi - lo, 2) + " across)");
    p->setValue (P::InTime, 0.f);
    // follow the swarm / keep away: nearer to its middle, farther from it
    auto distAtEnd = [&] (int mode) {
        p->setValue (P::ObsMove, (float) mode); p->setValue (P::ObsPace, 0.8f);
        const auto ww = watchObserver (*p, 3.0);
        double d = 0.0; int n = 0;
        for (size_t i = ww.size() * 2 / 3; i < ww.size(); ++i) { d += std::hypot (ww[i].ox - ww[i].cx, ww[i].oy - ww[i].cy); ++n; }
        return (float) (d / std::max (1, n));
    };
    const float still = distAtEnd (0), follow = distAtEnd (3), away = distAtEnd (4);
    expect (follow < still * 0.5f && away > still + 0.4f, "follow the swarm goes to its middle, keep away flees it (" + juce::String (follow, 2) + ", "
            + juce::String (still, 2) + " still, " + juce::String (away, 2) + " away)");
    // follow your playing: right for high notes, left for low ones; up for hard ones
    p->setValue (P::ObsMove, 5.f); p->setValue (P::ObsPace, 0.8f); p->setValue (P::ObsX, 0.5f);
    auto where = [&] (int note, int vel, float& x, float& y) {
        juce::AudioBuffer<float> buf (2, 256);
        for (int k = 0; k < 280; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), 0);
            buf.clear(); p->processBlock (buf, m);
        }
        x = p->engine.synth.uiObsDX.load(); y = p->engine.synth.uiObsDY.load();
        quiet (*p);
    };
    float hiX, hardY, loX, softY;
    where (84, 120, hiX, hardY);
    where (36, 30, loX, softY);
    expect (hiX > 0.15f && loX < -0.15f && hardY < softY, "follow your playing: right for a high note, left for a low one, higher for a hard one ("
            + juce::String (hiX, 2) + ", " + juce::String (loX, 2) + ")");
    // hunt: it catches up with nodes, one after another
    {
        p->setValue (P::ObsMove, 6.f); p->setValue (P::ObsPace, 0.7f); p->setValue (P::ObsX, 0.3f);
        int close = 0, frames = 0;
        float prevX = 0.f, prevY = 0.f, path = 0.f;
        play (*p, 4.0, { 60 }, [&] (int k) {
            const auto v = look (*p);
            const float ox = (p->norm (P::ObsX) + p->engine.synth.uiObsDX.load() - 0.5f) * kFieldW, oy = (p->norm (P::ObsY) + p->engine.synth.uiObsDY.load() - 0.5f) * kFieldH;
            if (k > 0) path += std::hypot (ox - prevX, oy - prevY);
            prevX = ox; prevY = oy;
            float nearest = 9.f;
            for (const auto& vv : v.voices) if (vv.note == 60) for (int i = 0; i < vv.nodes; ++i) nearest = std::min (nearest, std::hypot (vv.x[(size_t) i] - ox, vv.y[(size_t) i] - oy));
            if (k > 40) { ++frames; if (nearest < 0.12f) ++close; }
        });
        quiet (*p);
        expect (close > frames / 3 && path > 2.f, "hunt: it is on a node much of the time, and keeps moving on (" + juce::String (close) + " of " + juce::String (frames)
                + " frames, " + juce::String (path, 1) + " travelled)");
    }
    // the beam: fewer nodes heard; turning in time
    {
        p->setValue (P::ObsMove, 0.f); p->setValue (P::ObsX, 0.5f); p->setValue (P::ObsY, 0.5f); p->setValue (P::Reach, 1.f);
        auto heard = [&] { const auto ww = watchObserver (*p, 1.5); double h = 0.0; int n = 0; for (size_t i = ww.size() / 2; i < ww.size(); ++i) { h += ww[i].heard; ++n; } return h / std::max (1, n); };
        const double round = heard();
        p->setValue (P::Beam, 1.f); p->setValue (P::BeamSweep, 4.f);           // a narrow beam turning once a bar
        const double narrow = heard();
        expect (round > 0.6 && narrow < round * 0.45, "a narrow beam hears a slice of the swarm (" + juce::String (narrow, 2) + " of the nodes, round " + juce::String (round, 2) + ")");
        float d0 = 0.f, d1 = 0.f;
        play (*p, 1.0, { 60 }, [&] (int k) { if (k == 10) d0 = p->engine.synth.uiBeamDir.load(); if (k == 10 + 47) d1 = p->engine.synth.uiBeamDir.load(); });
        quiet (*p);
        float turned = d1 - d0;
        turned -= juce::MathConstants<float>::twoPi * std::floor (turned / juce::MathConstants<float>::twoPi);
        expect (std::abs (turned - juce::MathConstants<float>::twoPi * (47.f * 256.f / 48000.f) / 2.f) < 0.05f, "sweep 1 bar: the beam turns a quarter round in half a second at 120 ("
                + juce::String (turned, 3) + " rad)");
        p->setValue (P::Beam, 0.f); p->setValue (P::BeamSweep, 0.f);
    }
    expect (freeParamOf (P::ObsPace) == P::ObsFree && gridParamOf (P::ObsPace) == P::ObsGrid, "the Observer's pace keeps to the grid in time (or free)");
}
// ---------------------------------------------------------------- sends by place
void placeTests()
{
    auto p = fresh();
    p->setValue (P::Nodes, 24); p->setValue (P::Speed, 0.f); p->setValue (P::Chaos, 0.f); p->setValue (P::Scatter, 1.f);
    p->setSlotType (chainFirstSlot (1), chimera::FXStereo);
    p->engine.syncSlots();
    // how loud send A's bus is, against the whole sound, over a stretch
    auto ratio = [&] () {
        double bus = 0.0, all = 0.0;
        juce::AudioBuffer<float> buf (2, 256);
        for (int k = 0; k < 200; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            buf.clear(); p->processBlock (buf, m);
            if (k < 60) continue;
            for (int i = 0; i < 256; ++i)
            {
                bus += (double) p->engine.placeBuf[0][(size_t) i] * p->engine.placeBuf[0][(size_t) i] + (double) p->engine.placeBuf[1][(size_t) i] * p->engine.placeBuf[1][(size_t) i];
                all += (double) buf.getSample (0, i) * buf.getSample (0, i) + (double) buf.getSample (1, i) * buf.getSample (1, i);
            }
        }
        quiet (*p);
        return std::sqrt (bus / std::max (1e-12, all));
    };
    p->setValue (P::PlaceA, 1.f);
    // the marker over the swarm, then far off in a corner
    p->setValue (P::MarkAX, 0.5f); p->setValue (P::MarkAY, 0.5f);
    const double over = ratio();
    p->setValue (P::MarkAX, 0.02f); p->setValue (P::MarkAY, 0.02f);
    const double corner = ratio();
    expect (over > 0.3 && corner < over * 0.15, "by place: the marker over the swarm hears it, one in an empty corner hardly (" + juce::String (over, 2) + " against "
            + juce::String (corner, 3) + " of the sound)");
    // half the field: the nodes on one side
    p->setValue (P::MarkAX, 0.3f); p->setValue (P::MarkAY, 0.5f);
    const double left = ratio();
    expect (left > corner * 2.0 && left < over, "by place: a marker to one side hears that side of the swarm (" + juce::String (left, 2) + ")");
    auto t = p->captureSound (false);
    p->initSound();
    p->applySound (t);
    expect (p->value (P::PlaceA) > 0.5f && std::abs (p->value (P::MarkAX) - 0.3f) < 1e-4f && p->value (P::PlaceB) < 0.5f, "by place and the marker come back with the sound");
}
// ---------------------------------------------------------------- one swarm for the whole chord
// how far apart two notes' swarms are (mean node distance, field units)
float apart (const SynthView& v, int a, int b)
{
    const VoiceView* va = nullptr; const VoiceView* vb = nullptr;
    for (const auto& vv : v.voices) { if (vv.note == a) va = &vv; if (vv.note == b) vb = &vv; }
    if (va == nullptr || vb == nullptr) return -1.f;
    float d = 0.f;
    const int n = std::min (va->nodes, vb->nodes);
    for (int i = 0; i < n; ++i) d += std::hypot (va->x[(size_t) i] - vb->x[(size_t) i], va->y[(size_t) i] - vb->y[(size_t) i]);
    return d / (float) std::max (1, n);
}
void sharedTests()
{
    auto p = fresh();
    p->setValue (P::Nodes, 16); p->setValue (P::Speed, 0.6f); p->setValue (P::Chaos, 0.5f);
    auto chord = [&] (float& together, float& joined) {
        together = joined = -1.f;
        play (*p, 2.0, { 60, 64 }, [&] (int k) {
            if (k == 150) together = apart (look (*p), 60, 64);
        }, [&] (int k, juce::MidiBuffer& m) { if (k == 200) m.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0); });
        // (play's last view: the late note has been sounding a while)
        joined = apart (look (*p), 60, 67);
        quiet (*p);
    };
    float ownT, ownJ, shT, shJ;
    chord (ownT, ownJ);
    p->setValue (P::SwarmMode, 1.f);
    chord (shT, shJ);
    expect (ownT > 0.2f && shT >= 0.f && shT < 0.02f, "shared: the notes of a chord are one swarm (" + juce::String (shT, 3) + " apart; per note " + juce::String (ownT, 2) + ")");
    expect (shJ >= 0.f && shJ < 0.02f && ownJ > 0.2f, "shared: a later note joins the swarm where it is (" + juce::String (shJ, 3) + " apart; per note " + juce::String (ownJ, 2) + ")");
}
} // namespace

bool batch4Tests()
{
    bad = 0;
    snapTests();
    boundaryTests();
    laneTests();
    gridTests();
    observerTests();
    placeTests();
    sharedTests();
    std::printf ("%s\n", bad == 0 ? "batch 4: all ok" : "batch 4: FAILED");
    return bad == 0;
}
