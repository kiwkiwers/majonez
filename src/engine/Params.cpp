#include "Params.h"
#include <map>

namespace mz
{
juce::String timeText (float s)
{
    if (s < 1.f) return juce::String (juce::roundToInt (s * 1000.f)) + " ms";
    return juce::String (s, s < 10.f ? 2 : 1) + " s";
}
juce::String hzText (float f)
{
    if (f >= 1000.f) return juce::String (f / 1000.f, f >= 10000.f ? 0 : 1) + " kHz";
    return juce::String (juce::roundToInt (f)) + " Hz";
}
juce::String pctText (float v) { return juce::String (juce::roundToInt (v * 100.f)) + "%"; }

const juce::StringArray& waveNames()
{
    static juce::StringArray n { "sine", "triangle", "soft saw", "saw", "square", "pulse", "thin pulse", "sync 2", "sync 3",
                                 "formant a", "formant o", "organ", "reed", "hollow", "bell", "glass", "digital", "fracture" };
    return n;
}

uint16_t scaleMask (int type) noexcept
{
    static const uint16_t m[] = {
        0b010110101101,   // minor 0 2 3 5 7 8 10
        0b101010110101,   // major 0 2 4 5 7 9 11
        0b011010101101,   // dorian 0 2 3 5 7 9 10
        0b010110101011,   // phrygian 0 1 3 5 7 8 10
        0b101011010101,   // lydian 0 2 4 6 7 9 11
        0b011010110101,   // mixolydian 0 2 4 5 7 9 10
        0b100110101101,   // harmonic minor 0 2 3 5 7 8 11
        0b001010010101,   // pentatonic 0 2 4 7 9
        0b010010101001,   // minor pentatonic 0 3 5 7 10
        0b010101010101,   // whole tone
        0b111111111111 }; // chromatic
    return m[juce::jlimit (0, 10, type)];
}

namespace
{
struct B
{
    std::vector<ParamInfo> v;
    ParamInfo& f (const char* id, const char* name, const char* group, float mn, float mx, float def, Scope sc,
                  std::function<juce::String (float)> text, const char* help)
    {
        ParamInfo p; p.id = id; p.name = name; p.group = group; p.min = mn; p.max = mx; p.def = def; p.scope = sc;
        p.text = std::move (text); p.help = juce::String (juce::CharPointer_UTF8 (help));
        v.push_back (p);
        return v.back();
    }
    ParamInfo& i (const char* id, const char* name, const char* group, int mn, int mx, int def, std::function<juce::String (float)> text, const char* help)
    {
        auto& p = f (id, name, group, (float) mn, (float) mx, (float) def, Scope::None, std::move (text), help);
        p.kind = PKind::Int;
        return p;
    }
    ParamInfo& c (const char* id, const char* name, const char* group, juce::StringArray ch, int def, const char* help)
    {
        auto& p = f (id, name, group, 0.f, (float) (ch.size() - 1), (float) def, Scope::None, nullptr, help);
        p.kind = PKind::Choice; p.choices = ch;
        p.text = [ch] (float x) { return ch[juce::jlimit (0, ch.size() - 1, (int) std::lround (x))]; };
        return p;
    }
    ParamInfo& b (const char* id, const char* name, const char* group, bool def, const char* help)
    {
        auto& p = f (id, name, group, 0.f, 1.f, def ? 1.f : 0.f, Scope::None, [] (float x) { return juce::String (x > 0.5f ? "on" : "off"); }, help);
        p.kind = PKind::Bool;
        return p;
    }
};

std::vector<ParamInfo> build()
{
    B b;
    auto pct = [] (float v) { return pctText (v); };
    auto bip = [] (float v) { return (v > 0.005f ? "+" : "") + juce::String (juce::roundToInt (v * 100.f)) + "%"; };
    juce::StringArray sync { "free" }; sync.addArray (syncNames());
    const juce::StringArray shapes { "circle", "triangle", "square", "star" };

    b.f ("shape", "shape", "boundary", 0.f, 3.f, 0.55f, Scope::Voice, [shapes] (float v) {
            const int a = juce::jlimit (0, 2, (int) v); const float t = v - (float) a;
            if (t < 0.12f) return shapes[a];
            if (t > 0.88f) return shapes[a + 1];
            return shapes[a] + " / " + shapes[a + 1]; },
         "shape: the Boundary the swarm moves inside, from circle through triangle and square to star");
    b.f ("scale", "scale", "boundary", 0.2f, 1.f, 0.86f, Scope::Voice, pct, "scale: how big the Boundary is");
    b.f ("spin", "spin", "boundary", -1.f, 1.f, 0.12f, Scope::Voice, bip, "spin: turns the Boundary, left or right").bipolar = true;
    b.f ("warp", "warp", "boundary", 0.f, 1.f, 0.24f, Scope::Voice, pct, "warp: bends the Boundary\xe2\x80\x99s edges as they move");
    b.f ("speed", "speed", "motion", 0.f, 1.f, 0.34f, Scope::Node, pct, "speed: how fast the nodes travel");
    b.f ("chaos", "chaos", "motion", 0.f, 1.f, 0.26f, Scope::Node, pct, "chaos: from tidy geometric orbits to scattered wandering");
    b.i ("nodes", "nodes", "motion", 1, kMaxNodes, 32, [] (float v) { return juce::String (juce::roundToInt (v)); },
         "nodes: how many nodes make up each voice. fewer is lighter on your computer").automatable = false;
    b.f ("impact", "impact", "motion", 0.f, 1.f, 0.3f, Scope::Voice, pct,
         "impact: playing a note kicks the nodes outwards, harder the harder you play");
    b.c ("speedSync", "speed sync", "motion", sync, 0,
         "speed sync: the nodes\xe2\x80\x99 orbit takes this long, following the song\xe2\x80\x99s tempo (free: the speed knob)");
    b.c ("spinSync", "spin sync", "motion", sync, 0,
         "spin sync: the Boundary turns once in this long, following the song\xe2\x80\x99s tempo (free: the spin knob)");
    b.f ("obsX", "observer x", "observer", 0.f, 1.f, 0.64f, Scope::Voice, pct, "observer x: where the Observer stands, left to right");
    b.f ("obsY", "observer y", "observer", 0.f, 1.f, 0.4f, Scope::Voice, pct, "observer y: where the Observer stands, top to bottom");
    b.f ("reach", "reach", "observer", 0.05f, 1.f, 0.42f, Scope::Voice, pct,
         "reach: how far the Observer reaches. nodes inside its glow get more of every control linked to the field");
    b.f ("focus", "focus", "observer", 0.f, 1.f, 0.3f, Scope::Voice, pct,
         "focus: how much louder the nodes near the Observer are. all the way up, only the nodes in its glow sound");
    b.b ("trig", "trigger", "trigger", false,
         "trigger: nodes sound only as they cross the ring, each with its own short envelope (attack and decay from the amp)");
    b.f ("ring", "ring", "trigger", 0.1f, 0.95f, 0.56f, Scope::Voice, pct, "ring: where the trigger ring sits. a node sounds as it crosses it");

    b.f ("position", "position", "timbre", 0.f, 17.f, 3.4f, Scope::Node, [] (float v) { return waveNames()[juce::jlimit (0, 17, juce::roundToInt (v))]; },
         "position: where in the 18-shape wavetable each node reads");
    b.c ("snap", "snap", "pitch", { "free", "harmonic", "scale" }, 1,
         "snap: free lets the nodes drift anywhere; harmonic keeps them on octaves and fifths; scale keeps them on the scale");
    b.f ("spread", "spread", "pitch", 0.f, 1.f, 0.32f, Scope::Node, pct,
         "spread: how far nodes near the Observer drift from the note. the snap buttons keep them on harmonics or a scale");
    b.i ("octave", "octave", "pitch", -3, 3, 0, [] (float v) { const int o = juce::roundToInt (v); return (o > 0 ? "+" : "") + juce::String (o); }, "octave").bipolar = true;
    b.f ("fine", "fine", "pitch", -100.f, 100.f, 0.f, Scope::Node,
         [] (float v) { const int c = juce::roundToInt (v); return (c > 0 ? "+" : "") + juce::String (c) + " ct"; }, "fine: tune in cents").bipolar = true;
    b.c ("root", "root", "pitch", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0, "root: the key of the scale that snap = scale keeps the nodes on");
    b.c ("scaleType", "scale", "pitch", scaleNames(), 0, "scale: which scale snap = scale keeps the nodes on");

    b.f ("fm", "fm amount", "fm", 0.f, 1.f, 0.16f, Scope::Node, pct, "fm amount: adds metallic overtones");
    b.f ("ratio", "ratio", "fm", 0.5f, 8.f, 2.f, Scope::Node, [] (float v) { return juce::String (v, 2) + juce::String (juce::CharPointer_UTF8 ("\xc3\x97")); },
         "ratio: the fm modulator\xe2\x80\x99s pitch, as a multiple of the note");
    b.f ("net", "network", "network", 0.f, 1.f, 0.22f, Scope::Node, pct, "network amount: how hard each node reaches into its nearest neighbour");
    b.c ("netMode", "network mode", "network", { "fm", "ring", "drive" }, 0,
         "network mode: fm bends the neighbour\xe2\x80\x99s pitch, ring multiplies the two, drive pushes them into each other");
    b.f ("fold", "fold", "fold", 0.f, 1.f, 0.12f, Scope::Node, pct, "fold amount: folds the wave back on itself for new harmonics, even from a sine");
    b.f ("anchor", "anchor", "fold", 0.f, 1.f, 0.f, Scope::Voice, pct,
         "anchor: a steady oscillator right on the note, under the swarm, that the field never moves");

    b.c ("fmode", "filter mode", "filter", { "lp", "bp", "hp", "notch" }, 0, "filter mode: low pass, band pass, high pass or notch");
    b.c ("fmodel", "character", "filter", { "svf", "ladder", "ob-xd", "diode" }, 0,
         "character: svf is clean, ladder is round, ob-xd is bright and pushy, diode is squelchy");
    b.f ("cutoff", "cutoff", "filter", 0.f, 1.f, 0.64f, Scope::Node, [] (float v) { return hzText (cutoffHz (v)); },
         "cutoff: where the filter starts working, on every node");
    b.f ("res", "resonance", "filter", 0.f, 1.f, 0.24f, Scope::Node, pct, "resonance: a peak at the cutoff");

    b.f ("att", "attack", "amp", 0.f, 1.f, 0.22f, Scope::Voice, [] (float v) { return timeText (tAtt (v)); }, "attack: how quickly a note fades in");
    b.f ("dec", "decay", "amp", 0.f, 1.f, 0.42f, Scope::Voice, [] (float v) { return timeText (tDec (v)); }, "decay: how quickly it falls to the sustain level");
    b.f ("sus", "sustain", "amp", 0.f, 1.f, 0.68f, Scope::Voice, pct, "sustain: the level while you hold the key");
    b.f ("rel", "release", "amp", 0.f, 1.f, 0.48f, Scope::Voice, [] (float v) { return timeText (tRel (v)); }, "release: how long it rings after you let go");
    b.f ("velsens", "velocity", "amp", 0.f, 1.f, 0.7f, Scope::None, pct, "velocity: how much louder playing harder makes it");
    const char* envName[] = { "env 2", "env 3" };
    const char* eid[2][4] = { { "e2a", "e2d", "e2s", "e2r" }, { "e3a", "e3d", "e3s", "e3r" } };
    const float edef[2][4] = { { 0.3f, 0.5f, 0.2f, 0.45f }, { 0.1f, 0.35f, 0.f, 0.3f } };
    for (int e = 0; e < 2; ++e)
    {
        const juce::String g = envName[e];
        b.f (eid[e][0], "attack", envName[e], 0.f, 1.f, edef[e][0], Scope::Voice, [] (float v) { return timeText (tAtt (v)); }, "attack").help = g + " attack";
        b.f (eid[e][1], "decay", envName[e], 0.f, 1.f, edef[e][1], Scope::Voice, [] (float v) { return timeText (tDec (v)); }, "decay").help = g + " decay";
        b.f (eid[e][2], "sustain", envName[e], 0.f, 1.f, edef[e][2], Scope::Voice, pct, "sustain").help = g + " sustain";
        b.f (eid[e][3], "release", envName[e], 0.f, 1.f, edef[e][3], Scope::Voice, [] (float v) { return timeText (tRel (v)); }, "release").help = g + " release";
    }
    const juce::StringArray lshapes { "sine", "triangle", "saw", "square", "random", "smooth" };
    const float lrate[] = { 0.38f, 0.16f, 0.55f };
    const int lshape[] = { 0, 1, 5 }, ldiv[] = { 7, 3, 10 };
    for (int l = 0; l < kNumLFOs; ++l)
    {
        const juce::String n = "lfo " + juce::String (l + 1), pre = "l" + juce::String (l + 1);
        auto& r = b.f ((pre + "rate").toRawUTF8(), "rate", "lfo", 0.f, 1.f, lrate[l], Scope::Global, [] (float v) { return juce::String (lfoHz (v), 2) + " Hz"; }, "rate");
        r.id = pre + "rate"; r.group = n; r.help = n + " rate: how fast it moves";
        auto& s = b.c ("x", "shape", "lfo", lshapes, lshape[l], "shape"); s.id = pre + "shape"; s.group = n; s.help = n + " shape";
        auto& y = b.b ("x", "sync", "lfo", false, "sync"); y.id = pre + "sync"; y.group = n; y.help = n + " sync: the rate follows the song\xe2\x80\x99s tempo";
        auto& d = b.c ("x", "division", "lfo", syncNames(), ldiv[l], "div"); d.id = pre + "div"; d.group = n; d.help = n + " division: how long one cycle takes (sync on)";
        auto& t = b.b ("x", "retrigger", "lfo", false, "retrig"); t.id = pre + "retrig"; t.group = n;
        t.help = n + " retrigger: starts over with every note (off: one wave for everything, locked to the song while it plays)";
    }
    for (int m = 0; m < kNumMacros; ++m)
    {
        auto& p = b.f ("x", "macro", "macros", 0.f, 1.f, 0.f, Scope::None, pct, "macro");
        p.id = "m" + juce::String (m + 1); p.name = "macro " + juce::String (m + 1);
        p.help = "macro " + juce::String (m + 1) + ": a knob of your own. link it to anything, and automate it from your DAW";
    }
    b.i ("voices", "voices", "play", 1, kMaxVoices, 8, [] (float v) { return juce::String (juce::roundToInt (v)); }, "voices: how many notes can sound at once").automatable = false;
    b.c ("mode", "mode", "play", { "poly", "mono", "legato" }, 0,
         "mode: poly plays chords; mono one note at a time; legato one note that slides without starting over").automatable = false;
    b.f ("glide", "glide", "play", 0.f, 1.f, 0.f, Scope::None, [] (float v) { return v < 0.01f ? juce::String ("off") : timeText (glideSec (v)); },
         "glide: notes slide into each other");
    b.i ("bendRange", "bend range", "play", 0, 24, 2, [] (float v) { return juce::String (juce::roundToInt (v)) + " st"; }, "bend range: how far the pitch wheel bends").automatable = false;
    b.b ("mpe", "mpe", "play", false, "mpe: every note on its own channel, with its own bend, pressure and slide (MPE controllers)").automatable = false;
    b.b ("seedLock", "seed lock", "play", false, "seed lock: every note starts its swarm the same way, so a part plays back alike every time");

    b.f ("sendA", "send A", "out", 0.f, 1.f, 0.32f, Scope::Global, pct, "send A: how much of the main chain goes to send A");
    b.f ("retA", "return A", "out", 0.f, 1.f, 0.8f, Scope::Global, pct, "return: how loud send A comes back");
    b.f ("sendB", "send B", "out", 0.f, 1.f, 0.2f, Scope::Global, pct, "send B: how much of the main chain goes to send B");
    b.f ("retB", "return B", "out", 0.f, 1.f, 0.8f, Scope::Global, pct, "return: how loud send B comes back");
    b.f ("master", "volume", "out", -48.f, 6.f, -3.f, Scope::Global,
         [] (float v) { return v <= -47.9f ? juce::String ("-inf") : (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB"; }, "volume: the level of everything");
    b.b ("limiter", "limiter", "out", true, "limiter: catches peaks at the very end, so nothing clips");
    jassert ((int) b.v.size() == P::NumSynth);
    return b.v;
}
} // namespace

const std::vector<ParamInfo>& synthParams()
{
    static const auto v = build();
    return v;
}
const ParamInfo& synthParam (int p) { return synthParams()[(size_t) juce::jlimit (0, P::NumSynth - 1, p)]; }

juce::String slotPrefix (int slot)
{
    const int c = chainOfSlot (slot);
    return juce::String (c == 0 ? "m" : (c == 1 ? "a" : "b")) + juce::String (slot - chainFirstSlot (c) + 1);
}

juce::String paramId (int p)
{
    if (p < P::NumSynth) return synthParam (p).id;
    const int s = slotOfParam (p), f = fieldOfParam (p);
    return slotPrefix (s) + (f == 0 ? juce::String ("_type") : f == 1 ? juce::String ("_on") : "_p" + juce::String (f - 2));
}

int paramIndex (const juce::String& id)
{
    static const std::map<juce::String, int> m = [] {
        std::map<juce::String, int> r;
        for (int p = 0; p < kNumParams; ++p) r[paramId (p)] = p;
        return r;
    }();
    auto it = m.find (id);
    return it == m.end() ? -1 : it->second;
}

Scope targetScope (int p) noexcept
{
    if (p < 0 || p >= kNumParams) return Scope::None;
    if (p < P::NumSynth) return synthParam (p).scope;
    return fieldOfParam (p) >= 2 ? Scope::Global : Scope::None;
}

// ---------------------------------------------------------------- sources
namespace
{
const char* kSrcIds[] = { "field", "nodex", "nodey", "noderand", "hit", "env2", "env3", "lfo1", "lfo2", "lfo3",
                          "vel", "lift", "key", "press", "slide", "bend", "noterand",
                          "wheel", "at", "expr", "mac1", "mac2", "mac3", "mac4" };
const char* kSrcLabels[] = { "field", "node x", "node y", "node random", "hit", "env 2", "env 3", "lfo 1", "lfo 2", "lfo 3",
                             "velocity", "lift", "key", "pressure", "slide", "bend", "note random",
                             "mod wheel", "aftertouch", "expression", "macro 1", "macro 2", "macro 3", "macro 4" };
static_assert (sizeof (kSrcIds) / sizeof (kSrcIds[0]) == Src::Count, "one id per source");
}
const char* srcId (int s) { return kSrcIds[juce::jlimit (0, Src::Count - 1, s)]; }
const char* srcLabel (int s) { return kSrcLabels[juce::jlimit (0, Src::Count - 1, s)]; }
int srcFromId (const juce::String& id)
{
    for (int s = 0; s < Src::Count; ++s) if (id == kSrcIds[s]) return s;
    return -1;
}
bool canLink (int src, Scope t) noexcept
{
    if (t == Scope::None || src < 0 || src >= Src::Count) return false;
    switch (srcKind (src))
    {
        case SrcKind::Node:   return t == Scope::Node;
        case SrcKind::Voice:  return t == Scope::Node || t == Scope::Voice;
        case SrcKind::Lfo:
        case SrcKind::Global: return true;
    }
    return false;
}
} // namespace mz
