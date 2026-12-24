// majonez tests: the third list. Spread up and down, the plain init (and yours), lane precision and steps, poly
// legato, sala, rytmikon, the table library.
#include "../src/PluginProcessor.h"
#include "../src/PluginEditor.h"
#include "../src/UserSettings.h"
#include "../src/LegatoPresets.h"
#include "../src/fx/FXPresets.h"
#include "../src/TableLibrary.h"
#include <cstdio>
#include <map>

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
// plays for secs with notes held from the start (or the events given); calls each (block) after every block
struct Played { float peak = 0.f; bool finite = true; };
Played play (MajonezProcessor& p, double secs, std::vector<int> notes = { 60 }, std::function<void (int)> each = {},
             std::function<void (int, juce::MidiBuffer&)> events = {})
{
    juce::AudioBuffer<float> buf (2, 256);
    Played r;
    int k = 0;
    for (int pos = 0; pos < (int) (secs * 48000.0); pos += 256, ++k)
    {
        juce::MidiBuffer m;
        if (pos == 0) for (int n : notes) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        if (events) events (k, m);
        buf.clear();
        p.processBlock (buf, m);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 256; ++i)
            {
                const float v = buf.getSample (c, i);
                if (! std::isfinite (v)) r.finite = false;
                else r.peak = std::max (r.peak, std::abs (v));
            }
        if (each) each (k);
    }
    return r;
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

// ---------------------------------------------------------------- 1: spread up and down
void spreadTests()
{
    auto p = fresh();
    p->setValue (P::Nodes, 24); p->setValue (P::Snap, 0); p->setValue (P::Focus, 0.f); p->setValue (P::Reach, 1.f);
    auto range = [&] (float up, float down) {
        p->setValue (P::Spread, up); p->setValue (P::SpreadDn, down);
        float lo = 0.f, hi = 0.f;
        play (*p, 1.5, { 60 }, [&] (int k) {
            if (k < 20) return;
            const auto v = look (*p);
            for (const auto& vv : v.voices)
                if (vv.note >= 0) for (int i = 0; i < vv.nodes; ++i) { lo = std::min (lo, vv.pitch[(size_t) i]); hi = std::max (hi, vv.pitch[(size_t) i]); }
        });
        quiet (*p);
        return std::make_pair (lo, hi);
    };
    auto r = range (1.f, 0.f);
    expect (r.first > -0.01f && r.second > 1.f, "spread up only: the nodes rise (to +" + juce::String (r.second, 1) + " st) and none go below the note (" + juce::String (r.first, 2) + ")");
    r = range (0.f, 1.f);
    expect (r.second < 0.01f && r.first < -1.f, "spread down only: the nodes fall (to " + juce::String (r.first, 1) + " st) and none go above");
    r = range (0.5f, 0.5f);
    expect (r.first < -0.5f && r.second > 0.5f, "spread both ways: " + juce::String (r.first, 1) + " to +" + juce::String (r.second, 1) + " st");
    p->setValue (P::Snap, 1);
    r = range (1.f, 0.f);
    expect (r.first > -0.01f, "harmonic snap, spread up only: nothing below the note");

    // a sound from before: down takes up's value; a factory preset's spread sets both
    p->setValue (P::Spread, 0.7f); p->setValue (P::SpreadDn, 0.1f);
    auto t = p->captureSound (false);
    auto prm = t.getChildWithName ("params");
    prm.removeProperty (paramId (P::SpreadDn), nullptr);
    p->setValue (P::SpreadDn, 0.f);
    p->applySound (t);
    expect (std::abs (p->value (P::SpreadDn) - 0.7f) < 0.01f, "a sound saved before: spread down = spread up (" + juce::String (p->value (P::SpreadDn), 2) + ")");
    int withSpread = 0, same = 0;
    for (int i = 1; i < (int) p->presets.size(); ++i)
    {
        if (p->presets[(size_t) i].factoryIndex < 0) continue;
        p->loadPreset (i);
        if (p->value (P::Spread) > 0.01f) ++withSpread;
        if (std::abs (p->value (P::Spread) - p->value (P::SpreadDn)) < 0.001f) ++same;
    }
    expect (same == (int) std::count_if (p->presets.begin(), p->presets.end(), [] (auto& x) { return x.factoryIndex >= 1; }),
            "every factory preset spreads both ways alike, as before (" + juce::String (withSpread) + " of them spread)");
}
// ---------------------------------------------------------------- 2: the plain init, and yours
// a harmonic's level in a mono render (Goertzel)
float harmonic (const std::vector<float>& x, double hz)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * hz / 48000.0, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (float v : x) { const double s0 = v + c * s1 - s2; s2 = s1; s1 = s0; }
    return (float) std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) / (float) x.size();
}
void initTests()
{
    MajonezProcessor::clearUserInit();
    auto p = fresh();
    p->loadPreset (0);
    expect (p->presetName == "init" && (int) p->value (P::Nodes) == 1 && p->value (P::Spread) == 0.f && p->value (P::SpreadDn) == 0.f
            && p->value (P::Fm) == 0.f && p->value (P::Net) == 0.f && p->value (P::Fold) == 0.f && p->value (P::Detune) == 0.f
            && p->value (P::Sus) == 1.f && p->value (P::Cutoff) == 1.f, "init is plain: one node, no spread, fm, network, fold or detune, open filter, full sustain");
    bool fx = false;
    for (int s = 0; s < kNumSlots; ++s) fx = fx || p->slotType (s) != 0;
    expect (! fx && p->links.empty(), "init has no effects and no modulation");
    // it plays a plain saw: harmonic 2 about half of 1, 3 about a third
    std::vector<float> x;
    play (*p, 1.0, { 57 }, [&] (int) {}, {});
    quiet (*p);
    {
        juce::AudioBuffer<float> buf (2, 256);
        for (int k = 0; k < 160; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0);
            buf.clear(); p->processBlock (buf, m);
            if (k > 40) for (int i = 0; i < 256; ++i) x.push_back (buf.getSample (0, i));
        }
    }
    const double f0 = 220.0;
    const float h1 = harmonic (x, f0), h2 = harmonic (x, 2 * f0), h3 = harmonic (x, 3 * f0);
    expect (h1 > 0.01f && std::abs (h2 / h1 - 0.5f) < 0.08f && std::abs (h3 / h1 - 0.333f) < 0.07f,
            "init plays a plain saw: harmonics 1 : " + juce::String (h2 / h1, 2) + " : " + juce::String (h3 / h1, 2));
    quiet (*p);
    // yours
    p->setValue (P::Cutoff, 0.3f); p->setValue (P::Nodes, 7);
    expect (p->saveAsInit() && MajonezProcessor::hasUserInit(), "save as init");
    p->loadPreset (3);
    p->loadPreset (0);
    expect (std::abs (p->value (P::Cutoff) - 0.3f) < 0.01f && (int) p->value (P::Nodes) == 7 && p->presetName == "init", "init loads yours");
    {
        auto q = std::make_unique<MajonezProcessor>();
        expect (std::abs (q->value (P::Cutoff) - 0.3f) < 0.01f && q->presetName == "init", "a new majonez starts with your init");
    }
    MajonezProcessor::clearUserInit();
    p->loadPreset (0);
    expect (! MajonezProcessor::hasUserInit() && p->value (P::Cutoff) == 1.f && (int) p->value (P::Nodes) == 1, "plain init again once yours is gone");
    {
        auto q = std::make_unique<MajonezProcessor>();
        expect (q->presetName != "init", "a new majonez starts with mayo cloud again");
    }
}
// ---------------------------------------------------------------- 3: steps
// how much of a mono render lies on the harmonics of f0 (within a few hertz)
float harmonicShare (const std::vector<float>& x, double f0)
{
    double on = 0, all = 0;
    for (double f = 50.0; f < 6000.0; f += 5.0)
    {
        const float a = harmonic (x, f);
        const double h = f / f0, near = std::abs (h - std::round (h)) * f0;
        all += a * a;
        if (near < 12.0) on += a * a;
    }
    return (float) (on / std::max (1e-12, all));
}
void stepsTests()
{
    expect (stepRatio (2.2f) == 2.f && stepRatio (1.3f) == 1.5f && stepRatio (7.6f) == 8.f && stepRatio (0.6f) == 0.5f, "ratio steps: 2.2 -> 2, 1.3 -> 1.5, 7.6 -> 8, 0.6 -> 0.5");
    expect (std::abs (stepPos (0.49f, 32) - 15.f / 31.f) < 1e-5f && stepPos (0.7f, 1) == 0.f, "position steps land on whole frames");
    auto p = fresh();
    p->loadPreset (0);
    p->setValue (P::Position, 0.f);           // a sine
    p->setValue (P::Fm, 0.6f); p->setValue (P::Ratio, 2.23f);
    auto render = [&] {
        std::vector<float> x;
        juce::AudioBuffer<float> buf (2, 256);
        for (int k = 0; k < 150; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0);
            buf.clear(); p->processBlock (buf, m);
            if (k > 30) for (int i = 0; i < 256; ++i) x.push_back (buf.getSample (0, i));
        }
        quiet (*p);
        return x;
    };
    const float free = harmonicShare (render(), 220.0);
    p->setValue (P::RatioSteps, 1.f);
    const float stepped = harmonicShare (render(), 220.0);
    expect (stepped > 0.97f && free < 0.8f, "fm ratio 2.23: " + juce::String (juce::roundToInt (free * 100.f)) + "% on the harmonics; with steps (2) "
            + juce::String (juce::roundToInt (stepped * 100.f)) + "%");
    p->setValue (P::Fm, 0.f); p->setValue (P::RatioSteps, 0.f);
    p->setValue (P::Snap, 0); p->setValue (P::Tune, 0.4f);
    float off = 0.f;
    play (*p, 0.4, { 60 }, [&] (int k) { if (k > 10) { const auto v = look (*p); for (auto& vv : v.voices) if (vv.note >= 0) off = vv.pitch[0]; } });
    quiet (*p);
    p->setValue (P::TuneSteps, 1.f);
    float offS = 1.f;
    play (*p, 0.4, { 60 }, [&] (int k) { if (k > 10) { const auto v = look (*p); for (auto& vv : v.voices) if (vv.note >= 0) offS = vv.pitch[0]; } });
    quiet (*p);
    expect (std::abs (off - 0.4f) < 0.01f && std::abs (offS) < 0.001f, "tune 0.4 st: " + juce::String (off, 2) + "; with steps " + juce::String (offS, 2));
}
// ---------------------------------------------------------------- 4: poly legato, fingered glide
struct Rec { float pitch = -1.f, level = 0.f; };
// the voice playing a note (-1 none)
Rec voiceOf (MajonezProcessor& p, int note)
{
    for (int i = 0; i < kMaxVoices; ++i)
        if (p.engine.synth.voiceNote (i) == note) return { p.engine.synth.voicePitch (i), p.engine.synth.voiceLevel (i) };
    return {};
}
void legatoTests()
{
    expect (legatoPresets().size() == 24, "24 poly legato presets (6 of majonez's, 18 from the SIPS script)");
    bool inRange = true;
    for (const auto& lp : legatoPresets())
        for (const auto& kv : lp.values) { const auto& d = synthParam (kv.first); inRange = inRange && kv.second >= d.min - 1e-4f && kv.second <= d.max + 1e-4f; }
    expect (inRange, "every legato preset's values are in their controls' ranges");

    auto p = fresh();
    p->loadPreset (0);
    p->setValue (P::Mode, 3.f); p->setValue (P::Att, 0.9f); p->setValue (P::Rel, 0.9f);      // a 1.8 s attack, a 5 s release
    p->setValue (P::LegStyle, 0.f); p->setValue (P::LegTime, 0.2f); p->setValue (P::LegXfade, 0.05f); p->setValue (P::LegWindow, 0.06f);
    const int at = 56;                                     // 0.3 s
    // a line: 60 held, 64 comes, 60 let go at once: 64 takes over from 60's pitch, without the long attack; 60 is gone
    Rec early, later, oldAfter;
    float oldLevelAfter = 1.f;
    play (*p, 0.9, { 60 }, [&] (int k) {
        if (k == at + 1) early = voiceOf (*p, 64);
        if (k == at + 30) { oldAfter = voiceOf (*p, 60); oldLevelAfter = oldAfter.level; }
        if (k == at + 70) later = voiceOf (*p, 64);
    }, [&] (int k, juce::MidiBuffer& m) {
        if (k == at) m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
        if (k == at + 2) m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    });
    quiet (*p);
    expect (early.pitch > 59.f && early.pitch < 61.5f, "glide style: the new note starts at the old one's pitch (" + juce::String (early.pitch, 2) + ")");
    expect (later.pitch > 63.8f, "... and slides to its own (" + juce::String (later.pitch, 2) + " after 0.37 s)");
    expect (later.level > 0.6f, "no attack of its own: at " + juce::String (later.level, 2) + " after 0.37 s (its attack is 1.8 s)");
    expect (oldAfter.pitch < 0.f || oldLevelAfter < 0.01f, "the old note is gone after the crossfade (not its 5 s release)");

    // a chord: 60 held, 64 comes, both held past the window: both sound
    float l60 = 0.f, l64 = 0.f;
    play (*p, 1.2, { 60 }, [&] (int k) { if (k == at + 120) { l60 = voiceOf (*p, 60).level; l64 = voiceOf (*p, 64).level; } },
          [&] (int k, juce::MidiBuffer& m) { if (k == at) m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0); });
    quiet (*p);
    expect (l60 > 0.5f && l64 > 0.5f, "held past the window, the old note stays: a chord (" + juce::String (l60, 2) + ", " + juce::String (l64, 2) + ")");

    // bend style: the new note starts near its own pitch, the old one bends toward it
    p->setValue (P::LegStyle, 1.f); p->setValue (P::LegBend, 50.f); p->setValue (P::LegSlope, 1.f); p->setValue (P::LegTime, 0.1f); p->setValue (P::LegXfade, 0.2f);
    Rec bNew, bOld;
    play (*p, 0.6, { 60 }, [&] (int k) { if (k == at + 1) bNew = voiceOf (*p, 64); if (k == at + 9) bOld = voiceOf (*p, 60); },
          [&] (int k, juce::MidiBuffer& m) {
              if (k == at) m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
              if (k == at + 2) m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);          // a line: let go within the window
          });
    quiet (*p);
    expect (bNew.pitch > 63.3f && bNew.pitch < 63.8f, "bend style: the new note starts half a semitone under its own (" + juce::String (bNew.pitch, 2) + ")");
    expect (bOld.pitch > 60.25f && bOld.pitch < 60.55f, "... while the old one bends half a semitone toward it (" + juce::String (bOld.pitch, 2) + ")");

    // the swarm carries over: the new note's nodes are where the old one's were
    p->setValue (P::LegStyle, 0.f); p->setValue (P::Nodes, 8); p->setValue (P::LegXfade, 0.2f);
    float gap = 9.f;
    play (*p, 0.5, { 60 }, [&] (int k) {
        if (k != at + 1) return;
        const auto v = look (*p);
        const VoiceView* a = nullptr; const VoiceView* b = nullptr;
        for (const auto& vv : v.voices) { if (vv.note == 60) a = &vv; if (vv.note == 64) b = &vv; }
        if (a != nullptr && b != nullptr)
        {
            gap = 0.f;
            for (int i = 0; i < 8; ++i) gap = std::max (gap, std::abs (a->x[(size_t) i] - b->x[(size_t) i]) + std::abs (a->y[(size_t) i] - b->y[(size_t) i]));
        }
    }, [&] (int k, juce::MidiBuffer& m) { if (k == at) m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0); });
    quiet (*p);
    expect (gap < 0.05f, "the swarm carries over: the new note's nodes start where the old one's are (farthest apart " + juce::String (gap, 3) + ")");
    p->setValue (P::Nodes, 1);

    // past the range: a note of its own (with its own attack)
    p->setValue (P::LegRange, 5.f);
    Rec far;
    play (*p, 0.6, { 60 }, [&] (int k) { if (k == at + 30) far = voiceOf (*p, 72); },
          [&] (int k, juce::MidiBuffer& m) { if (k == at) m.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100), 0); });
    quiet (*p);
    expect (far.level < 0.2f && std::abs (far.pitch - 72.f) < 0.01f, "an octave away with a range of 5: a new note, from its own pitch, with its own attack");

    // fingered glide (poly): a note on its own starts clean; one played over a held note glides
    p->setValue (P::Mode, 0.f); p->setValue (P::Att, 0.05f); p->setValue (P::Rel, 0.2f); p->setValue (P::Glide, 0.5f); p->setValue (P::GlideFinger, 1.f);
    play (*p, 0.3, { 60 });
    quiet (*p);
    Rec alone, over;
    play (*p, 0.4, { 67 }, [&] (int k) { if (k == 2) alone = voiceOf (*p, 67); });
    play (*p, 0.6, {}, [&] (int k) { if (k == at + 2) over = voiceOf (*p, 72); },
          [&] (int k, juce::MidiBuffer& m) { if (k == at) m.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100), 0); });
    quiet (*p);
    expect (std::abs (alone.pitch - 67.f) < 0.01f, "glide when overlapping: a note on its own starts on its pitch (" + juce::String (alone.pitch, 2) + ")");
    expect (over.pitch > 66.f && over.pitch < 71.f, "... one played over a held note glides to it (" + juce::String (over.pitch, 2) + ")");
}
// ---------------------------------------------------------------- 5: sala
int salaK (const char* id)
{
    const auto& d = chimera::fxTypeParams (chimera::FXSala);
    for (int k = 0; k < (int) d.size(); ++k) if (d[(size_t) k].def.id == id) return k;
    return -1;
}
void salaTests()
{
    expect (chimera::factoryFXPresets (chimera::FXSala).size() == 6, "sala has 6 presets");
    auto p = fresh();
    p->loadPreset (0);
    p->setValue (P::Nodes, 16); p->setValue (P::Reach, 0.3f); p->setValue (P::Speed, 0.f); p->setValue (P::Chaos, 0.f);
    p->setSlotType (0, chimera::FXSala);
    const auto& d = chimera::fxTypeParams (chimera::FXSala);
    auto set = [&] (const char* id, float v) { const int k = salaK (id); p->setNorm (pSlotP (0, k), d[(size_t) k].toNorm (v)); };
    set ("mix", 0.f); set ("bloom", 0.f);
    // depth: the far nodes leave the front (with the room off, what is left is the near nodes and the far ones' direct path)
    auto energy = [&] (float depth) {
        set ("depth", depth);
        double e = 0.0;
        juce::AudioBuffer<float> buf (2, 256);
        for (int k = 0; k < 200; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            buf.clear(); p->processBlock (buf, m);
            if (k == 120)
            {
                // the hub's far side this block
                double f = 0.0;
                for (int i = 0; i < 256; ++i) f += p->engine.sala.fL[(size_t) i] * p->engine.sala.fL[(size_t) i];
                e = f;
            }
        }
        quiet (*p);
        return e;
    };
    const double none = energy (0.f), deep = energy (1.f);
    expect (none == 0.0 && deep > 1e-4, "depth: the voices send the far nodes to the back (far side " + juce::String (deep, 4) + "; none at depth 0)");
    // bloom: a quick note hardly reaches the room, a held one does
    set ("depth", 0.f); set ("bloom", 1.f); set ("bloomtime", 1.f); set ("mix", 1.f);
    auto bloomAt = [&] (double secs) {
        double e = 0.0;
        juce::AudioBuffer<float> buf (2, 256);
        const int at = (int) (secs * 48000.0 / 256.0);
        for (int k = 0; k <= at; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            buf.clear(); p->processBlock (buf, m);
            if (k == at) for (int i = 0; i < 256; ++i) e += p->engine.sala.bL[(size_t) i] * p->engine.sala.bL[(size_t) i];
        }
        quiet (*p);
        return e;
    };
    const double early = bloomAt (0.1), late = bloomAt (1.5);
    expect (late > early * 20.0, "bloom: a note held 1.5 s sends " + juce::String (late / std::max (1e-12, early), 0) + "x what it did after 0.1 s");
    // it plays, finite, from every preset
    bool ok = true;
    for (const auto& pr : chimera::factoryFXPresets (chimera::FXSala))
    {
        p->applyFXPreset (0, pr);
        const auto r = play (*p, 1.0, { 48, 55, 60 });
        ok = ok && r.finite && r.peak > 0.01f && r.peak < 4.f;
        quiet (*p);
    }
    expect (ok, "every sala preset plays, finite and in level");
    p->clearSlot (0);
}
// ---------------------------------------------------------------- 6: rytmikon
// the times (beats) each note's pulse starts, over a stretch of the song
std::map<int, std::vector<double>> pulses (MajonezProcessor& p, std::vector<int> notes, double secs)
{
    std::map<int, std::vector<double>> on;
    std::map<int, float> prev;
    juce::AudioBuffer<float> buf (2, 256);
    const int blocks = (int) (secs * 48000.0 / 256.0);
    for (int k = 0; k < blocks; ++k)
    {
        juce::MidiBuffer m;
        if (k == 0) for (int n : notes) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        buf.clear(); p.processBlock (buf, m);
        for (int i = 0; i < kMaxVoices; ++i)
        {
            const int n = p.engine.synth.voiceNote (i);
            if (n < 0) continue;
            const float g = p.engine.synth.voicePulse (i);
            if (g > 0.5f && prev[n] <= 0.5f) on[n].push_back ((double) k * 256.0 / 48000.0 * 2.0);    // 120 bpm: 2 beats a second
            prev[n] = g;
        }
    }
    return on;
}
void rytmTests()
{
    expect (synthParam (P::TuneSteps).id == "tuneSteps" && synthParam (P::GlideFinger).id == "glideFinger" && synthParam (P::LegNode).id == "legNode"
            && synthParam (P::RytmDepth).id == "rytmDepth" && synthParam (P::SpreadDn).id == "spreadDn", "the new controls sit where their names say");
    auto p = fresh();
    p->loadPreset (0);
    p->setValue (P::Att, 0.f); p->setValue (P::Rel, 0.1f);
    p->setValue (P::RytmOn, 1.f); p->setValue (P::RytmDiv, 2.f); p->setValue (P::RytmTuning, 0.f); p->setValue (P::RytmLen, 0.3f);
    // a major chord: 4 : 5 : 6 against the root, on quarter notes: 4, 5 and 6 pulses every 4 beats
    auto on = pulses (*p, { 48, 52, 55 }, 4.1);
    quiet (*p);
    const auto c = on[48].size(), e = on[52].size(), g = on[55].size();
    expect (c >= 7 && c <= 9 && std::abs ((double) e / (double) c - 1.25) < 0.15 && std::abs ((double) g / (double) c - 1.5) < 0.15,
            "a major chord pulses 4 : 5 : 6 (" + juce::String ((int) c) + ", " + juce::String ((int) e) + ", " + juce::String ((int) g) + " pulses in 8 beats)");
    // pure: they meet again on the beat (every 4 beats all three start together)
    bool meet = false;
    for (double t : on[48]) if (t > 3.5 && std::abs (t - std::round (t)) < 0.06)
        for (double u : on[52]) if (std::abs (u - t) < 0.06) for (double v : on[55]) if (std::abs (v - t) < 0.06) meet = true;
    expect (meet, "pure ratios: the three pulses start together again on the beat");
    // the gate: between pulses the note is quiet
    float lo = 9.f, hi = 0.f;
    play (*p, 1.0, { 60 }, [&] (int k) { if (k > 20) { float l = 0.f; for (int i = 0; i < kMaxVoices; ++i) if (p->engine.synth.voiceNote (i) == 60) l = p->engine.synth.voicePulse (i); lo = std::min (lo, l); hi = std::max (hi, l); } });
    quiet (*p);
    expect (lo < 0.01f && hi > 0.8f, "each note pulses from silence to full");
    // the pulse as a source: on, with rytmikon off, while something listens
    p->setValue (P::RytmOn, 0.f);
    p->addLink (Src::Pulse, P::Cutoff);
    p->linksChanged();
    float hi2 = 0.f;
    play (*p, 1.0, { 60 }, [&] (int) { for (int i = 0; i < kMaxVoices; ++i) if (p->engine.synth.voiceNote (i) == 60) hi2 = std::max (hi2, p->engine.synth.voicePulse (i)); });
    quiet (*p);
    expect (hi2 > 0.8f && canLink (Src::Pulse, Scope::Node) && canLink (Src::Pulse, Scope::Global), "the pulse is a source: it runs while linked (rytmikon off), and reaches nodes and effects");
}
// ---------------------------------------------------------------- 7: the table library
// a Serum-style table: frames of 2048 (float), its "clm " chunk saying so
void writeTable (const juce::File& f, int frames, std::function<float (int frame, double ph)> wave, float dc = 0.f)
{
    f.getParentDirectory().createDirectory();
    juce::MemoryOutputStream o;
    const int n = frames * 2048;
    const char clm[] = "<!>2048 20000000 wavetable (www.xferrecords.com)";
    const int clmLen = (int) sizeof (clm) - 1 + ((sizeof (clm) - 1) & 1);
    o.write ("RIFF", 4); o.writeInt (4 + (8 + 16) + (8 + clmLen) + (8 + n * 4)); o.write ("WAVE", 4);
    o.write ("fmt ", 4); o.writeInt (16); o.writeShort (3); o.writeShort (1); o.writeInt (44100); o.writeInt (44100 * 4); o.writeShort (4); o.writeShort (32);
    o.write ("clm ", 4); o.writeInt ((int) sizeof (clm) - 1); o.write (clm, sizeof (clm) - 1); if ((sizeof (clm) - 1) & 1) o.writeByte (0);
    o.write ("data", 4); o.writeInt (n * 4);
    for (int k = 0; k < frames; ++k)
        for (int i = 0; i < 2048; ++i) o.writeFloat (wave (k, (double) i / 2048.0) + dc);
    f.replaceWithData (o.getData(), o.getDataSize());
}
void libraryTests()
{
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("out").getChildFile ("test tables");
    dir.deleteRecursively();
    auto saw = [] (int, double ph) { return (float) (2.0 * ph - 1.0) * 0.8f; };
    auto sq = [] (int, double ph) { return ph < 0.5 ? 0.7f : -0.7f; };
    // single cycles (the vintage morph is made of these), a 2-frame table, a 256-frame one, one with an offset, one not known
    writeTable (dir.getChildFile ("Analog/ESW Analog - Moog Saw 01.wav"), 1, saw);
    writeTable (dir.getChildFile ("Analog/ESW Analog - Prophet Saw.wav"), 1, [] (int, double ph) { return (float) (std::sin (2.0 * juce::MathConstants<double>::pi * ph) * 0.3 + (2.0 * ph - 1.0) * 0.5); });
    writeTable (dir.getChildFile ("Analog/ESW Analog - SH101 Saw.wav"), 1, saw);
    writeTable (dir.getChildFile ("Chill/ESW Chill - Cloudy.wav"), 2, [] (int k, double ph) { return k == 0 ? (float) std::sin (2.0 * juce::MathConstants<double>::pi * ph) * 0.8f : (ph < 0.5 ? 0.7f : -0.7f); });
    writeTable (dir.getChildFile ("Instruments/ESW Real - Cello.wav"), 256, [] (int k, double ph) {
        double v = 0.0; for (int h = 1; h <= 12; ++h) v += std::sin (2.0 * juce::MathConstants<double>::pi * h * ph + k * 0.01 * h) / (h + k * 0.05); return (float) (v * 0.4); });
    writeTable (dir.getChildFile ("Digital/ESW Digital - Acid.wav"), 64, sq, 0.3f);
    writeTable (dir.getChildFile ("mine/odd one.wav"), 8, saw);

    TableLibrary lib;
    lib.scan (dir);
    auto entry = [&] (const juce::String& name) -> const LibEntry* { for (const auto& e : lib.entries()) if (e.name == name) return &e; return nullptr; };
    const auto cats = lib.categoriesInUse();
    expect (lib.filesFound == 7 && lib.knownFound == 6, "the library finds 7 tables, 6 of them known (" + juce::String (lib.filesFound) + ", " + juce::String (lib.knownFound) + ")");
    expect (cats[0] == "majonez" && cats.contains ("vintage synths") && cats.contains ("soft & evolving") && cats.contains ("bowed strings") && cats.contains ("mine"),
            "categories by sound, majonez's own first, an unknown folder by its name: " + cats.joinIntoString (", "));
    const auto* cello = entry ("cello"); const auto* cloudy = entry ("cloudy"); const auto* saws = entry ("vintage saws"); const auto* acid = entry ("acid");
    expect (cello != nullptr && cello->category == "bowed strings" && cloudy != nullptr && cloudy->category == "soft & evolving" && saws != nullptr && saws->members.size() == 3,
            "the cello is with the bowed strings, cloudy soft and evolving, and the vintage saws are made of the 3 saw cycles");
    juce::String err;
    auto tc = cello != nullptr ? TableLibrary::build (*cello, err) : nullptr;
    expect (tc != nullptr && tc->frames() == 256, "a 256-frame table keeps all its frames (" + juce::String (tc != nullptr ? tc->frames() : 0) + ")");
    auto tw = cloudy != nullptr ? TableLibrary::build (*cloudy, err) : nullptr;
    bool smooth = tw != nullptr && tw->frames() == 64;
    if (smooth)
    {
        // half way from the sine to the square: a morph keeps its level (a crossfade of two waves dips)
        float pkMid = 0.f, pkA = 0.f;
        for (int i = 0; i < WaveTable::kSize; ++i) { pkMid = std::max (pkMid, std::abs (tw->frame (32, 0)[i])); pkA = std::max (pkA, std::abs (tw->frame (0, 0)[i])); }
        smooth = pkMid > 0.5f * pkA;
    }
    expect (smooth, "2 key frames become 64, morphed from one to the other");
    auto ta = acid != nullptr ? TableLibrary::build (*acid, err) : nullptr;
    double mean = 1.0;
    if (ta != nullptr) { mean = 0.0; for (int i = 0; i < WaveTable::kSize; ++i) mean += ta->frame (0, 0)[i]; mean /= WaveTable::kSize; }
    expect (ta != nullptr && std::abs (mean) < 1e-3, "an offset in a table is gone (mean " + juce::String (mean, 5) + ")");
    auto tv = saws != nullptr ? TableLibrary::build (*saws, err) : nullptr;
    expect (tv != nullptr && tv->frames() >= 60 && tv->frameNames.size() == tv->frames() && tv->frameNames[0] == "prophet" && tv->frameNames[tv->frames() - 1] == "sh101",
            "the vintage saws: " + juce::String (tv != nullptr ? tv->frames() : 0) + " frames, each named by its synth (" + (tv != nullptr ? tv->frameNames[0] : juce::String()) + "...)");
    const auto pic = cello != nullptr ? TableLibrary::picture (*cello, 6, 48) : std::vector<std::vector<float>> {};
    expect (pic.size() == 6 && pic[0].size() == 48, "a picture of a table: 6 frames of 48 points");
    // catalogue: every known file's category exists; picks in most categories
    int bad = 0, picks = 0;
    int shown = 0;
    for (const auto& k : lib::known()) { if (k.cat >= (int) lib::categories().size()) ++bad; picks += k.pick ? 1 : 0; shown += k.cat >= 0 ? 1 : 0; }
    expect (bad == 0 && shown == 440 && lib::known().size() == 444 && picks == 55, "the catalogue: 440 tables (and 4 copies left out), 55 picks, every one in a category");

    // the processor: a library table chosen goes in (on its own thread, then swapped in), saved with the sound (packed)
    auto p = fresh();
    p->library.scan (dir);
    const auto* c2 = p->library.find ("f:" + dir.getChildFile ("Instruments/ESW Real - Cello.wav").getFullPathName());
    const bool done = c2 != nullptr && p->useLibraryTableNow (*c2, err);
    expect (done && (int) p->value (P::Table) == Wavetables::userIndex() && p->tableNow().frames() == 256, "choosing a library table puts it in use");
    auto t = p->captureSound (true);
    const auto w = t.getChildWithName ("wavetable");
    const auto* mb = w["data"].getBinaryData();
    expect ((bool) w.getProperty ("gz", false) && mb != nullptr && mb->getSize() < 256 * 2048 * 2, "a big table is kept with the sound, packed (" + juce::String ((int) (mb != nullptr ? mb->getSize() / 1024 : 0)) + " kB)");
    p->setUserTable (nullptr);
    p->clearTableCacheForTests();
    p->applySound (t);
    expect (p->userTables[0] != nullptr && p->userTables[0]->frames() == 256, "... and comes back from it");
    dir.deleteRecursively();
}
} // namespace

bool batch3Tests()
{
    bad = 0;
    spreadTests();
    initTests();
    stepsTests();
    legatoTests();
    salaTests();
    rytmTests();
    libraryTests();
    std::printf ("%s\n", bad == 0 ? "batch 3: all ok" : "batch 3: FAILED");
    return bad == 0;
}
